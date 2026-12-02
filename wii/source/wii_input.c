// Controllers on the Wii: the Wii Remote held sideways (D-pad or tilt steering), the Wii Remote with a Nunchuk
// (stick steering), and a GameCube pad as a fallback (handy in Dolphin).
//
// Sideways means the remote is held horizontally like a NES pad, D-pad under the left thumb and 1 / 2 under the
// right, so the D-pad's Up button points left and Down points right. Tilt steering reads the accelerometer:
// rolling the remote like a steering wheel lifts one end, and the angle of the remote's long axis against the
// horizon is the steering angle (works the same whether it is held flat or upright, facing you).
#include <gccore.h>
#include <wiiuse/wpad.h>
#include "gr.h"

#define TILT_FULL 0.55f  // radians of tilt for full lock (about 32 degrees)
#define DEADZONE 0.12f

static int inited;

static float stick_axis(float v) {
  if (fabsf(v) < DEADZONE) return 0;
  return clampf((v - (v > 0 ? DEADZONE : -DEADZONE)) / (1 - DEADZONE), -1, 1);
}

void input_poll(Pad *p, int steer_mode, int invert_tilt) {
  if (!inited) {
    WPAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC);
    PAD_Init();
    inited = 1;
  }
  WPAD_ScanPads();
  PAD_ScanPads();
  Pad o = {0};
  u32 type;
  int wii = WPAD_Probe(WPAD_CHAN_0, &type) == WPAD_ERR_NONE;
  u32 held = wii ? WPAD_ButtonsHeld(WPAD_CHAN_0) : 0, down = wii ? WPAD_ButtonsDown(WPAD_CHAN_0) : 0;
  WPADData *d = wii ? WPAD_Data(WPAD_CHAN_0) : 0;
  u16 gh = PAD_ButtonsHeld(0), gd = PAD_ButtonsDown(0);
  s8 gx = PAD_StickX(0);
  int gc = !wii && (gh || gx || PAD_StickY(0));
  static int gc_mode;
  if (!wii && (gh || gd || gx < -30 || gx > 30)) gc_mode = 1;
  if (wii) gc_mode = 0;

  if (wii && d && d->exp.type == WPAD_EXP_NUNCHUK) {
    // ---- Wii Remote + Nunchuk: the remote is held upright, the stick steers
    o.kind = CTRL_NUNCHUK;
    joystick_t *js = &d->exp.nunchuk.js;
    float mag = js->mag > 1 ? 1 : js->mag;
    float sx = mag * sinf(js->ang * PI_F / 180), sy = mag * cosf(js->ang * PI_F / 180);
    o.steer = stick_axis(sx);
    o.analog = 1;
    o.throttle = held & WPAD_BUTTON_A ? 1 : 0;
    o.brake = held & WPAD_BUTTON_B ? 1 : 0;
    o.boost = !!(held & WPAD_NUNCHUK_BUTTON_Z);
    o.hand = !!(held & WPAD_NUNCHUK_BUTTON_C);
    // menus: the D-pad the normal way up, or flicks of the stick
    static int flick;
    int fy = sy > 0.6f ? 1 : sy < -0.6f ? -1 : 0, fx = sx > 0.6f ? 1 : sx < -0.6f ? -1 : 0;
    int f = fy * 3 + fx;
    o.up = !!(down & WPAD_BUTTON_UP) || (f != flick && fy > 0);
    o.down = !!(down & WPAD_BUTTON_DOWN) || (f != flick && fy < 0);
    o.left = !!(down & WPAD_BUTTON_LEFT) || (f != flick && fx < 0);
    o.right = !!(down & WPAD_BUTTON_RIGHT) || (f != flick && fx > 0);
    flick = f;
    o.ok = !!(down & (WPAD_BUTTON_A | WPAD_BUTTON_2));
    o.back = !!(down & (WPAD_BUTTON_B | WPAD_BUTTON_1));
    o.camera = !!(down & WPAD_BUTTON_UP);
  } else if (wii) {
    // ---- Wii Remote held sideways
    o.kind = CTRL_SIDEWAYS;
    int dl = !!(held & WPAD_BUTTON_UP), dr = !!(held & WPAD_BUTTON_DOWN);
    float tilt = 0;
    if (d) {
      float gyv = d->gforce.y, gxv = d->gforce.x, gzv = d->gforce.z;
      tilt = atan2f(gyv, sqrtf(gxv * gxv + gzv * gzv));
      if (invert_tilt) tilt = -tilt;
    }
    o.tilt = tilt;
    if (dl || dr || steer_mode == STEER_DPAD) {
      o.steer = (float)(dr - dl);
    } else {
      o.steer = clampf(tilt / TILT_FULL, -1, 1);
      if (fabsf(o.steer) < 0.06f) o.steer = 0;
      o.analog = 1;
    }
    o.throttle = held & WPAD_BUTTON_2 ? 1 : 0;
    o.brake = held & WPAD_BUTTON_1 ? 1 : 0;
    o.boost = !!(held & WPAD_BUTTON_B);
    o.hand = !!(held & WPAD_BUTTON_A);
    // menus in screen directions: held sideways, Right points up the screen
    o.up = !!(down & WPAD_BUTTON_RIGHT);
    o.down = !!(down & WPAD_BUTTON_LEFT);
    o.left = !!(down & WPAD_BUTTON_UP);
    o.right = !!(down & WPAD_BUTTON_DOWN);
    o.ok = !!(down & (WPAD_BUTTON_2 | WPAD_BUTTON_A));
    o.back = !!(down & WPAD_BUTTON_1);
    o.camera = !!(down & WPAD_BUTTON_RIGHT);
    o.toggle_steer = !!(down & WPAD_BUTTON_MINUS);
  } else if (gc_mode || gc) {
    // ---- GameCube controller
    o.kind = CTRL_GAMECUBE;
    o.steer = stick_axis(gx / 80.0f);
    o.analog = 1;
    o.throttle = gh & PAD_BUTTON_A ? 1 : 0;
    o.brake = gh & PAD_BUTTON_B ? 1 : 0;
    o.boost = !!(gh & PAD_BUTTON_X);
    o.hand = !!(gh & PAD_TRIGGER_R);
    o.up = !!(gd & PAD_BUTTON_UP);
    o.down = !!(gd & PAD_BUTTON_DOWN);
    o.left = !!(gd & PAD_BUTTON_LEFT);
    o.right = !!(gd & PAD_BUTTON_RIGHT);
    static int gflick;
    int sy = PAD_StickY(0), f = sy > 50 ? 1 : sy < -50 ? -1 : 0;
    if (f != gflick) { if (f > 0) o.up = 1; if (f < 0) o.down = 1; }
    gflick = f;
    o.ok = !!(gd & PAD_BUTTON_A);
    o.back = !!(gd & PAD_BUTTON_B);
    o.camera = !!(gd & PAD_BUTTON_Y);
    o.pause = !!(gd & PAD_BUTTON_START);
  }
  if (wii) {
    o.pause = !!(down & WPAD_BUTTON_PLUS);
    o.quit = !!(down & WPAD_BUTTON_HOME);
  }
  o.connected = wii || gc_mode;
  *p = o;
}
