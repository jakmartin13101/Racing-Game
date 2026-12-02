import * as THREE from 'three';

// The Lite graphics preset: budgets for old and weak hardware, sized as if for a Wii (88 MB of memory shared by
// the game and its graphics, a 729 MHz CPU, a 640x480 or 854x480 picture, no programmable shaders to spare).
// The browser build won't run on a Wii, but it is held to the same kind of limits, so it runs on old laptops and
// cheap phones and shows what a Wii version has to cut. settings.js has the numbers; this file has:
//   shrinkTextures  cuts every image texture down to texMax (the trucks' own to carTexMax) before it reaches the GPU
//   Streamer        keeps graphics memory to what is near: scenery out past the draw distance has its geometry and
//                   textures dropped from the GPU (three uploads them again when they come back into range), and
//                   scenery past farTexture metres is drawn with a flat stand-in texture (a 4x4 average of the real
//                   one) and no normal or roughness maps, so only what is close needs the real textures at all
//   blobShadow      the soft dark patch under each truck that stands in for shadow maps

const TEX_SLOTS = ['map', 'normalMap', 'roughnessMap', 'metalnessMap', 'aoMap', 'emissiveMap', 'alphaMap', 'bumpMap',
  'displacementMap', 'clearcoatMap', 'clearcoatNormalMap', 'clearcoatRoughnessMap', 'specularMap', 'lightMap', 'sheenColorMap'];

// every texture a material samples, its own slots and any texture uniforms of a shader material
export function texturesOf(m, out = new Set()) {
  for (const k of TEX_SLOTS) if (m[k]?.isTexture) out.add(m[k]);
  if (m.uniforms) for (const u of Object.values(m.uniforms)) if (u?.value?.isTexture) out.add(u.value);
  return out;
}

function materialsOf(o) { return !o.material ? [] : Array.isArray(o.material) ? o.material : [o.material]; }

// an image texture's picture, if it is one that can be redrawn smaller (not data, float, compressed or a cube, and
// not one of a region's baked maps in world/: masks and biomes are read as data, texel by texel)
function picture(t) {
  if (!t || t.isDataTexture || t.isCompressedTexture || t.isCubeTexture || t.isData3DTexture || t.isDataArrayTexture
    || t.isRenderTargetTexture || t.isVideoTexture || t.isDepthTexture) return null;
  if (t.type !== THREE.UnsignedByteType) return null;
  const img = t.image;
  if (!img || !(img.width > 0) || !(img.height > 0) || img.data) return null;
  if (typeof HTMLImageElement !== 'undefined' && img instanceof HTMLImageElement && (!img.complete || /\/world\//.test(img.src))) return null;
  return img;
}

function redraw(img, w, h) {
  const cv = document.createElement('canvas');
  cv.width = w; cv.height = h;
  const g = cv.getContext('2d');
  g.imageSmoothingEnabled = true; g.imageSmoothingQuality = 'high';
  // halve in steps, so the small picture averages the big one instead of skipping texels
  let src = img, sw = img.width, sh = img.height;
  while (sw / 2 >= w * 1.5 && sh / 2 >= h * 1.5) {
    const half = document.createElement('canvas');
    half.width = Math.max(w, Math.round(sw / 2)); half.height = Math.max(h, Math.round(sh / 2));
    const hg = half.getContext('2d');
    hg.imageSmoothingEnabled = true; hg.imageSmoothingQuality = 'high';
    hg.drawImage(src, 0, 0, half.width, half.height);
    src = half; sw = half.width; sh = half.height;
  }
  g.drawImage(src, 0, 0, w, h);
  return cv;
}

const done = new WeakSet();
// Cut every image texture under root down to max px on its longer side.
// Returns the number of bytes of texture memory saved (at 4 bytes a texel, mipmaps included).
export function shrinkTextures(root, max) {
  let saved = 0;
  const seen = new Set();
  const visit = (m) => {
    if (!m || seen.has(m)) return;
    seen.add(m);
    for (const t of texturesOf(m)) {
      if (done.has(t)) continue;
      const img = picture(t);
      if (!img) continue;
      done.add(t);
      // (a texture can ask for more with userData.liteMax, e.g. a sky that fills the screen)
      const k = Math.max(max, t.userData.liteMax || 0) / Math.max(img.width, img.height);
      if (k >= 1) continue;
      const w = Math.max(1, Math.round(img.width * k)), h = Math.max(1, Math.round(img.height * k));
      try {
        t.image = redraw(img, w, h);
        if (typeof ImageBitmap !== 'undefined' && img instanceof ImageBitmap) img.close();
        t.needsUpdate = true;
        saved += (img.width * img.height - w * h) * 4 * 4 / 3;
      } catch (e) { console.warn('lite: texture not shrunk', e); }
    }
  };
  if (root.isMaterial) visit(root);
  else root.traverse((o) => { for (const m of materialsOf(o)) visit(m); });
  return saved;
}

// a 4x4 average of a texture (the stand-in for far away), and its mean colour as [r, g, b] 0..1
function average(t) {
  const img = picture(t);
  if (!img) return null;
  const cv = redraw(img, 4, 4);
  const px = cv.getContext('2d').getImageData(0, 0, 4, 4).data;
  const mean = [0, 0, 0];
  for (let i = 0; i < px.length; i += 4) for (let c = 0; c < 3; c++) mean[c] += px[i + c] / 255 / 16;
  const tex = new THREE.CanvasTexture(cv);
  tex.colorSpace = t.colorSpace;
  tex.flipY = t.flipY;
  tex.wrapS = t.wrapS; tex.wrapT = t.wrapT;
  tex.magFilter = THREE.LinearFilter;
  tex.generateMipmaps = false;
  tex.minFilter = THREE.LinearFilter;
  return { tex, mean };
}

// Can this material be swapped for a flat stand-in far away? Only plain opaque PBR materials: one with its own
// shader code (wind, triplanar ground, lava, damage) or with cut-out or see-through texels keeps its look.
const plainCompile = THREE.Material.prototype.onBeforeCompile;
function swappable(m) {
  return m && m.isMeshStandardMaterial && m.map && !m.transparent && !(m.alphaTest > 0) && !m.alphaMap && !m.displacementMap
    && m.onBeforeCompile === plainCompile && !m.userData.wxKind && m.visible !== false && !m.userData.noLite;
}

const _s = new THREE.Sphere();

export class Streamer {
  // range: the draw distance (m); far: where the stand-in textures take over (m)
  constructor(scene, { range = 900, far = 90, margin = 120, linger = 4 } = {}) {
    Object.assign(this, { scene, range, far, margin, linger });
    this.items = [];
    this.known = new Set();
    this.geos = new Map(); // geometry -> { near: last time something using it was in range, out: dropped from the GPU }
    this.texs = new Map(); // texture -> the same
    this.farOf = new Map(); // material -> its far stand-in
    this.t = 0; this.tick = 0;
    this.stats = { meshes: 0, stand: 0, geoOut: 0, texOut: 0 };
  }

  // Take in the scenery built so far (call before the weather adopts the scene: the stand-ins are made from the
  // plain materials, then handed to the weather with farRoot()). Trucks and anything made per race stay out.
  collect(root = this.scene) {
    root.traverse((o) => {
      if (!o.isMesh || o.isSkinnedMesh || !o.frustumCulled || o.userData.noStream) return;
      if (Array.isArray(o.material)) return;
      const g = o.geometry;
      if (!g?.attributes?.position) return;
      if (!g.boundingSphere) g.computeBoundingSphere();
      if (o.isInstancedMesh && !o.boundingSphere) o.computeBoundingSphere();
      const near = o.material;
      let far = null;
      if (swappable(near)) {
        if (!this.farOf.has(near)) this.farOf.set(near, this.standIn(near));
        far = this.farOf.get(near);
      }
      this.items.push({ o, near, far, isFar: false });
      this.known.add(o);
      if (!this.geos.has(g)) this.geos.set(g, { near: 0, out: false });
      for (const t of texturesOf(near)) if (!this.texs.has(t)) this.texs.set(t, { near: 0, out: false });
    });
    this.stats.meshes = this.items.length;
  }

  standIn(m) {
    const avg = average(m.map);
    if (!avg) return null;
    const f = m.clone();
    f.name = `${m.name || 'mat'}_far`;
    f.map = avg.tex;
    // the detail maps go; their average goes into the plain numbers instead
    const mean = (t, c) => { const a = t && average(t); a?.tex.dispose(); return a ? a.mean[c] : 1; };
    if (m.roughnessMap) { f.roughness = m.roughness * mean(m.roughnessMap, 1); f.roughnessMap = null; }
    if (m.metalnessMap) { f.metalness = m.metalness * mean(m.metalnessMap, 2); f.metalnessMap = null; }
    if (m.aoMap) { const ao = mean(m.aoMap, 0); f.color.multiplyScalar(1 - (1 - ao) * m.aoMapIntensity * 0.5); f.aoMap = null; }
    f.normalMap = null; f.bumpMap = null;
    f.userData = { ...m.userData, liteFar: true };
    return f;
  }

  // A group holding one stand-in of each material and kind (instanced or not), so the weather can adopt them like the
  // rest of the scene and they can be compiled ahead of time. Never added to the scene.
  farRoot() {
    const g = new THREE.Group(), seen = new Set();
    for (const it of this.items) {
      if (!it.far) continue;
      const key = `${it.far.uuid}|${it.o.isInstancedMesh ? 1 : 0}`;
      if (seen.has(key)) continue;
      seen.add(key);
      const o = it.o.isInstancedMesh ? new THREE.InstancedMesh(it.o.geometry, it.far, 1) : new THREE.Mesh(it.o.geometry, it.far);
      o.frustumCulled = false;
      g.add(o);
    }
    return g;
  }

  update(dt, camera) {
    this.t += dt;
    if ((this.tick += dt) < 0.2) return;
    this.tick = 0;
    const cam = camera.position, now = this.t;
    const R = this.range + this.margin;
    let stand = 0;
    for (const it of this.items) {
      const o = it.o;
      _s.copy(o.isInstancedMesh && o.boundingSphere ? o.boundingSphere : o.geometry.boundingSphere).applyMatrix4(o.matrixWorld);
      const d = Math.max(0, cam.distanceTo(_s.center) - _s.radius);
      if (d < R) {
        this.geos.get(o.geometry).near = now;
        // the stand-in past `far`, the real thing again once 10 m inside it (so it doesn't flicker on the line)
        if (it.far) {
          const wantFar = it.isFar ? d > this.far - 10 : d > this.far;
          if (wantFar !== it.isFar && o.material === (it.isFar ? it.far : it.near)) { o.material = wantFar ? it.far : it.near; it.isFar = wantFar; }
        }
        for (const t of texturesOf(o.material)) { const s = this.texs.get(t); if (s) s.near = now; }
      }
      if (it.isFar) stand++;
    }
    // anything else on show (trucks, hazards, debris) may share a geometry or texture with the scenery: keep those
    this.scene.traverseVisible((o) => {
      if (!o.isMesh || this.known.has(o)) return;
      const gs = this.geos.get(o.geometry);
      if (gs) gs.near = now;
      for (const m of materialsOf(o)) for (const t of texturesOf(m)) { const s = this.texs.get(t); if (s) s.near = now; }
    });
    this.stats.stand = stand;
    // drop from graphics memory what nothing in range has used for a few seconds; three uploads it again when drawn
    let geoOut = 0, texOut = 0;
    for (const [g, s] of this.geos) {
      if (now - s.near > this.linger) { if (!s.out) { g.dispose(); s.out = true; } } else s.out = false;
      if (s.out) geoOut++;
    }
    for (const [t, s] of this.texs) {
      if (now - s.near > this.linger) { if (!s.out) { t.dispose(); s.out = true; } } else s.out = false;
      if (s.out) texOut++;
    }
    this.stats.geoOut = geoOut; this.stats.texOut = texOut;
  }
}

// The soft patch under a truck, for when there are no shadow maps.
let blobTex = null;
export function blobShadow(w, l) {
  if (!blobTex) {
    const cv = document.createElement('canvas');
    cv.width = cv.height = 64;
    const g = cv.getContext('2d');
    const gr = g.createRadialGradient(32, 32, 4, 32, 32, 32);
    gr.addColorStop(0, 'rgba(0,0,0,0.75)'); gr.addColorStop(0.55, 'rgba(0,0,0,0.5)'); gr.addColorStop(1, 'rgba(0,0,0,0)');
    g.fillStyle = gr; g.fillRect(0, 0, 64, 64);
    blobTex = new THREE.CanvasTexture(cv);
  }
  const m = new THREE.Mesh(new THREE.PlaneGeometry(w, l).rotateX(-Math.PI / 2), new THREE.MeshBasicMaterial({
    map: blobTex, color: 0xffffff, transparent: true, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -4, polygonOffsetUnits: -4,
  }));
  m.renderOrder = 1;
  m.userData.noWeather = true;
  m.matrixAutoUpdate = true;
  return m;
}

// Cut a big geometry into squares of `cell` metres (by each triangle's middle, in its own coordinates), so the
// pieces out of view or past the draw distance aren't drawn and can be streamed out. Every attribute is carried
// over; each piece gets only the vertices it uses. A geometry that fits in one square comes back as it is.
export function splitGeometry(geo, cell = 300) {
  const pos = geo.attributes.position;
  const idx = geo.index ? geo.index.array : null;
  const nt = (idx ? idx.length : pos.count) / 3;
  const vi = (t, k) => (idx ? idx[t * 3 + k] : t * 3 + k);
  const cells = new Map();
  for (let t = 0; t < nt; t++) {
    let x = 0, z = 0;
    for (let k = 0; k < 3; k++) { const v = vi(t, k); x += pos.getX(v); z += pos.getZ(v); }
    const key = `${Math.floor(x / 3 / cell)},${Math.floor(z / 3 / cell)}`;
    if (!cells.has(key)) cells.set(key, []);
    cells.get(key).push(t);
  }
  if (cells.size < 2) return [geo];
  const out = [];
  for (const tris of cells.values()) {
    const remap = new Map(), order = [];
    const index = new Uint32Array(tris.length * 3);
    tris.forEach((t, i) => {
      for (let k = 0; k < 3; k++) {
        const v = vi(t, k);
        if (!remap.has(v)) { remap.set(v, order.length); order.push(v); }
        index[i * 3 + k] = remap.get(v);
      }
    });
    const g = new THREE.BufferGeometry();
    for (const [name, a] of Object.entries(geo.attributes)) {
      const s = a.itemSize, arr = new a.array.constructor(order.length * s);
      order.forEach((v, i) => { for (let c = 0; c < s; c++) arr[i * s + c] = a.array[v * s + c]; });
      g.setAttribute(name, new THREE.BufferAttribute(arr, s, a.normalized));
    }
    g.setIndex(new THREE.BufferAttribute(order.length > 65535 ? index : new Uint16Array(index), 1));
    g.computeBoundingSphere();
    out.push(g);
  }
  geo.dispose();
  return out;
}
