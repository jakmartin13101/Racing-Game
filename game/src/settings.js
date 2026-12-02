// Player settings with per-platform defaults, persisted in localStorage when available.
const KEY = 'gravel-riot-settings-v1';

export const platform = (() => {
  const ua = navigator.userAgent;
  const params = new URLSearchParams(location.search);
  const desktopApp = /Electron/i.test(ua) || params.has('desktop');
  const phone = /Android|iPhone|iPod|Mobile/i.test(ua) || params.has('mobile');
  const tablet = /iPad|Tablet/i.test(ua) || (/Macintosh/.test(ua) && navigator.maxTouchPoints > 1);
  const touch = phone || tablet || matchMedia('(pointer: coarse)').matches || params.has('touch');
  return { desktopApp, phone, tablet, touch, mobile: phone || tablet };
})();

// Graphics presets. Browser and phone builds run lighter and capped at 30 fps; the desktop app goes full quality.
export const PRESETS = {
  // for old and weak hardware, with budgets sized as if for a Wii (88 MB of memory, a 729 MHz CPU, a 480p picture;
  // see src/lite.js): drawn at 480 lines and scaled up, no screen effects, no shadow maps (a soft blob under each
  // truck instead), every truck on the light model, textures cut to 256 px (512 on the trucks), a 900 m draw distance
  // hidden in fog, flat stand-in textures past 90 m, and scenery out of range dropped from graphics memory
  lite: { terrainStep: 5, fieldRocks: 70, shadow: 0, ao: false, pixelRatio: 1, maxLines: 480, aiLod: true, lodOnly: true, bloom: false,
    post: false, damageDetail: 0.25, blurSamples: 0, skids: 250, lite: true, drawDistance: 900, texMax: 256, carTexMax: 512, farTexture: 90 },
  low: { terrainStep: 4, fieldRocks: 220, shadow: 1024, ao: false, pixelRatio: 1.25, aiLod: true, bloom: true, damageDetail: 0.4, blurSamples: 6, skids: 600 },
  medium: { terrainStep: 3, fieldRocks: 450, shadow: 2048, ao: false, pixelRatio: 1.5, aiLod: true, bloom: true, damageDetail: 0.7, blurSamples: 8, skids: 1200 },
  high: { terrainStep: 2, fieldRocks: 700, shadow: 4096, ao: true, pixelRatio: 2, aiLod: false, bloom: true, damageDetail: 1, blurSamples: 12, skids: 2000 },
  // for a strong graphics card: finer terrain, supersampling, long sharp shadows, full-resolution AO, height fog,
  // sun shafts, depth of field, heat haze and physics stepped at 120 Hz
  ultra: { terrainStep: 1.25, fieldRocks: 1500, shadow: 8192, shadowRange: 110, ao: true, aoUltra: true, pixelRatio: 2, minPixelRatio: 1.5,
    aiLod: false, bloom: true, damageDetail: 1, blurSamples: 16, skids: 4000, ultra: true, substeps: 2 },
};

function defaults() {
  return {
    quality: platform.desktopApp ? 'high' : platform.mobile ? 'low' : 'medium',
    fps: platform.desktopApp ? 0 : 30, // 0 = uncapped (vsync)
    camera: 'chase',
    touchSteer: 'buttons', // buttons | tilt
    autoGas: platform.touch,
    steerAssist: platform.touch,
    showFps: false,
    driver: 'YOU',
    paint: 0,
    lensDrops: true, // rain on the camera lens
  };
}

let current = null;
export function settings() {
  if (current) return current;
  current = defaults();
  try {
    const s = JSON.parse(localStorage.getItem(KEY) || '{}');
    Object.assign(current, s);
  } catch { /* storage unavailable */ }
  const params = new URLSearchParams(location.search);
  if (params.has('lowq')) current.quality = 'low';
  if (params.has('q')) current.quality = params.get('q');
  if (params.has('fps')) current.fps = +params.get('fps');
  if (!PRESETS[current.quality]) current.quality = 'medium';
  return current;
}

export function saveSettings(patch) {
  Object.assign(settings(), patch);
  try { localStorage.setItem(KEY, JSON.stringify(current)); } catch { /* ignore */ }
}

export function quality() {
  const s = settings();
  const q = { ...PRESETS[s.quality], name: s.quality };
  const params = new URLSearchParams(location.search);
  if (params.has('ao')) q.ao = params.get('ao') === '1';
  if (params.has('sub')) q.substeps = +params.get('sub');
  // Ultra renders at least 1.5x the screen resolution and scales down, for clean edges and fine detail
  q.pixelRatio = Math.max(Math.min(devicePixelRatio, q.pixelRatio), q.minPixelRatio || 0);
  // Lite draws a fixed number of lines (480) whatever the window, and the browser scales the picture up
  if (q.maxLines) q.pixelRatio = Math.min(q.pixelRatio, q.maxLines / Math.max(1, innerHeight));
  return q;
}
