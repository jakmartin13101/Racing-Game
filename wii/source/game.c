#include <stdio.h>
#include <string.h>
#include "game.h"
#include "render.h"
#include "font.h"
#include "truck.h"

static Race race;
static Settings S = {0, 5, 2, DIFF_NORMAL, 0, STEER_DPAD, 0, CAM_CHASE};
static int state = ST_TITLE;
static int menu_sel, pause_sel;
static float clock_, acc;
static Camera cam;
static float cam_yaw;
static int cam_ok;
static int last_ctrl = CTRL_SIDEWAYS;
static float fps = 60, fps_t;
static int fps_n;
int game_show_stats;
const Camera *game_cam_override;

Race *game_race(void) { return &race; }
Settings *game_settings(void) { return &S; }
void game_set_state(int st) { state = st; }

static void preview_track(void) {
  race_start(&race, S.track, S.opponents, S.laps, S.diff, S.paint, "YOU");
  render_set_track(race.t);
  cam_ok = 0;
}

int game_init(void) {
  if (!world_load() || !tracks_load()) return 0;
  render_init();
  preview_track();
  return 1;
}

void game_start_race(void) {
  preview_track();
  state = ST_RACE;
}

// ------------------------------------------------------------------ cameras
static void update_camera(float dt) {
  if (game_cam_override) { cam = *game_cam_override; return; }
  const Car *c = race.player >= 0 ? &race.cars[race.player] : &race.cars[0];
  if (state == ST_TITLE || state == ST_MENU) {
    // slow orbit round the grid behind the menus
    float a = clock_ * 0.08f;
    const Row *r = trk_row(race.t, race.t->line - 20);
    float d = 38;
    cam.eye = v3(r->x + sinf(a) * d, r->yc + 12, r->z + cosf(a) * d);
    float gy = world_height(cam.eye.x, cam.eye.z) + 4;
    if (cam.eye.y < gy) cam.eye.y = gy;
    cam.target = v3(r->x, r->yc + 1.5f, r->z);
    cam.fov = 50;
    cam_ok = 0;
    return;
  }
  float fx, fz;
  float spd = car_speed(c);
  // follow the direction of travel when moving, the nose when slow
  float head = c->yaw;
  if (spd > 4 && c->ground) {
    float vh = atan2f(c->v.x, c->v.z);
    head = c->yaw + clampf(wrap_angle(vh - c->yaw), -0.5f, 0.5f) * 0.6f;
  }
  if (!cam_ok) { cam_yaw = head; cam_ok = 1; }
  cam_yaw += wrap_angle(head - cam_yaw) * clampf(dt * 4.5f, 0, 1);
  fx = sinf(cam_yaw); fz = cosf(cam_yaw);
  float back = 8.5f, up = 3.1f, fov = 58;
  if (S.camera == CAM_FAR) { back = 13; up = 4.6f; fov = 54; }
  fov += clampf((spd - 30) * 0.25f, 0, 8);
  if (S.camera == CAM_HOOD) {
    float cf = sinf(c->yaw), cz = cosf(c->yaw);
    cam.eye = v3(c->p.x + cf * 0.3f, c->p.y + 2.2f, c->p.z + cz * 0.3f);
    cam.target = v3(c->p.x + cf * 20, c->p.y + 2.2f + sinf(c->pitch) * 20 - 1.2f, c->p.z + cz * 20);
    cam.fov = 62;
    return;
  }
  Vec3 want = v3(c->p.x - fx * back, c->p.y + up, c->p.z - fz * back);
  float gy = world_height(want.x, want.z) + 1.4f;
  if (want.y < gy) want.y = gy;
  if (!cam_ok || state == ST_RESULTS) cam.eye = want;
  cam.eye.x = want.x;
  cam.eye.z = want.z;
  cam.eye.y += (want.y - cam.eye.y) * clampf(dt * 6, 0, 1);
  cam.target = v3(c->p.x + fx * 4, c->p.y + 1.3f, c->p.z + fz * 4);
  cam.fov = fov;
}

// ------------------------------------------------------------------ HUD
static void fmt_time(char *out, int n, float t) {
  if (t < 0) t = 0;
  int m = (int)(t / 60);
  float s = t - m * 60;
  snprintf(out, n, "%d:%05.2f", m, s);
}

static const char *ordinal(int p) {
  static const char *o[] = {"ST", "ND", "RD", "TH"};
  return o[p >= 1 && p <= 3 ? p - 1 : 3];
}

static void draw_minimap(void) {
  const Track *t = race.t;
  float minx = 1e9f, maxx = -1e9f, minz = 1e9f, maxz = -1e9f;
  for (int i = 0; i < t->n; i += 16) {
    if (t->r[i].x < minx) minx = t->r[i].x;
    if (t->r[i].x > maxx) maxx = t->r[i].x;
    if (t->r[i].z < minz) minz = t->r[i].z;
    if (t->r[i].z > maxz) maxz = t->r[i].z;
  }
  float box = 120, sc = box / ((maxx - minx) > (maxz - minz) ? (maxx - minx) : (maxz - minz));
  float ox = 640 - 28 - box, oy = 26;
  // map x is mirrored so it reads the same way round as the world seen from above, north up
  #define MX(x) (ox + box - ((x) - minx) * sc)
  #define MY(z) (oy + box - ((z) - minz) * sc)
  rect2d(ox - 6, oy - 6, box + 12, box + 12, 0x00000060u);
  int segs = (t->n + 15) / 16 - (t->closed ? 0 : 1);
  gfx_begin(GFX_LINES, segs * 2);
  for (int k = 0; k < segs; k++) {
    int i = k * 16, j = trk_wrap(t, i + 16);
    gfx_vtx(MX(t->r[i].x), MY(t->r[i].z), 0, 0xE8E2D6E0u, 0, 0);
    gfx_vtx(MX(t->r[j].x), MY(t->r[j].z), 0, 0xE8E2D6E0u, 0, 0);
  }
  gfx_end();
  gfx_begin(GFX_QUADS, race.ncars * 4 + 8);
  for (int pass = 0; pass < 2; pass++)
    for (int k = 0; k < race.ncars; k++) {
      const Car *c = &race.cars[k];
      if ((k == race.player) != pass) continue;
      float s = pass ? 4.5f : 3;
      u32 col = PAINTS[c->paint].rgb << 8 | 255;
      if (pass) {
        float x = MX(c->p.x), y = MY(c->p.z);
        gfx_vtx(x - s - 1.5f, y - s - 1.5f, 0, 0xFFFFFFFFu, 0, 0); gfx_vtx(x + s + 1.5f, y - s - 1.5f, 0, 0xFFFFFFFFu, 0, 0);
        gfx_vtx(x + s + 1.5f, y + s + 1.5f, 0, 0xFFFFFFFFu, 0, 0); gfx_vtx(x - s - 1.5f, y + s + 1.5f, 0, 0xFFFFFFFFu, 0, 0);
      }
      float x = MX(c->p.x), y = MY(c->p.z);
      gfx_vtx(x - s, y - s, 0, col, 0, 0); gfx_vtx(x + s, y - s, 0, col, 0, 0);
      gfx_vtx(x + s, y + s, 0, col, 0, 0); gfx_vtx(x - s, y + s, 0, col, 0, 0);
    }
  // pad the vertex count we promised (the player's white backing quad)
  for (int k = 0; k < (race.player >= 0 ? 1 : 2); k++)
    for (int v = 0; v < 4; v++) gfx_vtx(0, 0, 0, 0, 0, 0);
  gfx_end();
  #undef MX
  #undef MY
}

static void draw_hud(const Pad *pad) {
  char b[64];
  const Car *c = &race.cars[race.player];
  int pos = race_position(&race, race.player);
  // position and lap
  snprintf(b, sizeof b, "%d", pos);
  font_text(30, 22, 7, 0xFFFFFFFFu, b, ALIGN_LEFT);
  snprintf(b, sizeof b, "%s/%d", ordinal(pos), race.ncars);
  font_text(30 + font_width("0", 7) * (pos >= 10 ? 2 : 1) + 6, 22, 3, 0xFFFFFFFFu, b, ALIGN_LEFT);
  if (race.t->closed) {
    int lap = c->lap < 1 ? 1 : c->lap > race.laps ? race.laps : c->lap;
    snprintf(b, sizeof b, "LAP %d/%d", lap, race.laps);
  } else {
    snprintf(b, sizeof b, "%d%%", (int)clampf(c->dist / race_goal(&race) * 100, 0, 100));
  }
  font_text(30, 76, 3, 0xF2C230FFu, b, ALIGN_LEFT);
  fmt_time(b, sizeof b, c->finished ? c->time : race.time);
  font_text(320, 22, 3, 0xFFFFFFFFu, b, ALIGN_CENTER);
  // speed, gear and revs
  int kmh = (int)(car_speed(c) * 3.6f + 0.5f);
  snprintf(b, sizeof b, "%d", kmh);
  font_text(600, 392, 7, 0xFFFFFFFFu, b, ALIGN_RIGHT);
  font_text(600, 445, 2.5f, 0xE0E0E0FFu, "KM/H", ALIGN_RIGHT);
  snprintf(b, sizeof b, "G%d", c->gear);
  font_text(600 - font_width("KM/H", 2.5f) - 14, 445, 2.5f, 0xF2C230FFu, b, ALIGN_RIGHT);
  float rpm = clampf((c->rpm - 950) / 6050, 0, 1);
  rect2d(452, 380, 148, 6, 0x00000080u);
  rect2d(452, 380, 148 * rpm, 6, rpm > 0.88f ? 0xFF3A20FFu : 0xFFFFFFE0u);
  // boost tank
  font_text(40, 418, 2.5f, 0xFFFFFFFFu, "BOOST", ALIGN_LEFT);
  rect2d(40, 440, 150, 12, 0x00000090u);
  rect2d(42, 442, 146 * clampf(c->boost, 0, 1), 8, c->boost < 0.15f ? 0xFF3A20FFu : 0xFF8A1CFFu);
  // which controls are live
  const char *mode = pad->kind == CTRL_NUNCHUK ? "NUNCHUK STICK" : pad->kind == CTRL_GAMECUBE ? "GAMECUBE PAD" : S.steer_mode == STEER_TILT ? "TILT STEERING" : "D-PAD STEERING";
  font_text(40, 400, 2, 0xD0D0D0FFu, mode, ALIGN_LEFT);
  draw_minimap();
  // countdown and messages
  if (race.state == RS_COUNTDOWN && race.countdown <= 3) {
    snprintf(b, sizeof b, "%d", (int)ceilf(race.countdown));
    font_text(320, 190, 14, 0xF2C230FFu, b, ALIGN_CENTER);
  } else if (race.state == RS_RACING && race.time < 1.2f) {
    font_text(320, 190, 14, 0x6BE05AFFu, "GO!", ALIGN_CENTER);
  }
  if (c->finished && !race.autopilot) {
    snprintf(b, sizeof b, "FINISHED %d%s", pos, ordinal(pos));
    font_text(320, 150, 6, 0xFFFFFFFFu, b, ALIGN_CENTER);
  } else if (race.state == RS_RACING && car_speed(c) > 6) {
    float th = trk_heading(race.t, c->row);
    float vh = atan2f(c->v.x, c->v.z);
    if (fabsf(wrap_angle(vh - th)) > 2.1f) font_text(320, 150, 5, 0xFF3A20FFu, "WRONG WAY", ALIGN_CENTER);
  }
  if (c->lava_t > 0) font_text(320, 150, 5, 0xFF7A20FFu, "LAVA!", ALIGN_CENTER);
}

static void draw_stats(void) {
  int res, bytes, drawn, tris;
  render_stats(&res, &bytes, &drawn, &tris);
  char b[96];
  snprintf(b, sizeof b, "FPS %d  TILES %d/%d  %dK  TRIS %dK", (int)(fps + 0.5f), drawn, res, bytes / 1024, tris / 1000);
  font_text(320, 466, 1.5f, 0xFFFFFFFFu, b, ALIGN_CENTER);
}

// ------------------------------------------------------------------ menus
static void panel(float x, float y, float w, float h) { rect2d(x, y, w, h, 0x0B0C10B8u); rect2d(x, y, w, 3, 0xF2C230FFu); }

static void menu_row(int i, int sel, float y, const char *label, const char *value) {
  u32 col = i == sel ? 0xF2C230FFu : 0xE8E8E8FFu;
  if (i == sel) rect2d(96, y - 6, 448, 26, 0xFFFFFF18u);
  font_text(110, y, 2.5f, col, label, ALIGN_LEFT);
  if (value) {
    char b[64];
    snprintf(b, sizeof b, i == sel ? "< %s >" : "%s", value);
    font_text(530, y, 2.5f, col, b, ALIGN_RIGHT);
  }
}

#define NMENU 8
static void menu_input(const Pad *p) {
  if (p->up) { menu_sel = (menu_sel + NMENU - 1) % NMENU; audio_event(SND_MENU); }
  if (p->down) { menu_sel = (menu_sel + 1) % NMENU; audio_event(SND_MENU); }
  int d = p->right - p->left;
  if (p->ok && menu_sel != 7) d = 1;
  if (d) {
    audio_event(SND_MENU);
    switch (menu_sel) {
      case 0: S.track = (S.track + d + NTRACKS) % NTRACKS; preview_track(); break;
      case 1: S.opponents = (S.opponents + d + 8) % 8; preview_track(); break;
      case 2: S.laps = S.laps + d < 1 ? 5 : S.laps + d > 5 ? 1 : S.laps + d; break;
      case 3: S.diff = (S.diff + d + 3) % 3; break;
      case 4: S.paint = (S.paint + d + NPAINTS) % NPAINTS; preview_track(); break;
      case 5: S.steer_mode = !S.steer_mode; break;
      case 6: S.invert_tilt = !S.invert_tilt; break;
    }
  }
  if (p->ok && menu_sel == 7) { audio_event(SND_GO); game_start_race(); }
  if (p->back) state = ST_TITLE;
}

static void draw_menu(const Pad *pad) {
  char b[48];
  panel(80, 58, 480, 348);
  font_text(320, 74, 4, 0xFFFFFFFFu, "QUICK RACE", ALIGN_CENTER);
  float y = 118, dy = 32;
  menu_row(0, menu_sel, y, "TRACK", TRACKS[S.track].name); y += dy;
  snprintf(b, sizeof b, "%d", S.opponents); menu_row(1, menu_sel, y, "OPPONENTS", b); y += dy;
  if (TRACKS[S.track].closed) snprintf(b, sizeof b, "%d", S.laps); else snprintf(b, sizeof b, "SPRINT");
  menu_row(2, menu_sel, y, "LAPS", b); y += dy;
  menu_row(3, menu_sel, y, "DIFFICULTY", DIFF_NAMES[S.diff]); y += dy;
  menu_row(4, menu_sel, y, "PAINT", PAINTS[S.paint].name);
  rect2d(540, y - 2, 12, 12, PAINTS[S.paint].rgb << 8 | 255); y += dy;
  menu_row(5, menu_sel, y, "REMOTE STEERING", S.steer_mode == STEER_TILT ? "TILT" : "D-PAD"); y += dy;
  menu_row(6, menu_sel, y, "INVERT TILT", S.invert_tilt ? "ON" : "OFF"); y += dy;
  menu_row(7, menu_sel, y + 6, "START RACE", 0);
  const char *hint = pad->kind == CTRL_NUNCHUK ? "NUNCHUK: STICK STEER  A GAS  B BRAKE  Z BOOST  C HANDBRAKE"
                     : pad->kind == CTRL_GAMECUBE ? "GAMECUBE: STICK STEER  A GAS  B BRAKE  X BOOST  R HANDBRAKE"
                     : "REMOTE SIDEWAYS: D-PAD OR TILT STEER   2 GAS   1 BRAKE";
  const char *hint2 = pad->kind == CTRL_SIDEWAYS ? "B BOOST   A HANDBRAKE   MINUS SWAPS D-PAD / TILT   PLUS PAUSES"
                                                 : "PLUS / START PAUSES";
  font_text(320, 420, 1.5f, 0xFFFFFFFFu, hint, ALIGN_CENTER);
  font_text(320, 436, 1.5f, 0xC8C8C8FFu, hint2, ALIGN_CENTER);
}

static void draw_title(void) {
  font_text(322, 112, 8, 0x00000080u, "GRAVEL RIOT", ALIGN_CENTER);
  font_text(320, 108, 8, 0xFFFFFFFFu, "GRAVEL RIOT", ALIGN_CENTER);
  rect2d(150, 196, 340, 4, 0xF2C230FFu);
  font_text(320, 212, 3.5f, 0xF2C230FFu, "WII EDITION", ALIGN_CENTER);
  if ((int)(clock_ * 2) & 1) font_text(320, 330, 3, 0xFFFFFFFFu, "PRESS 2 OR A", ALIGN_CENTER);
  font_text(320, 400, 1.6f, 0xF0F0F0FFu, "HOLD THE WII REMOTE SIDEWAYS, OR PLUG IN A NUNCHUK", ALIGN_CENTER);
  font_text(320, 418, 1.6f, 0xD0D0D0FFu, "HOME: EXIT TO THE HOMEBREW CHANNEL", ALIGN_CENTER);
}

#define NPAUSE 6
static int pause_input(const Pad *p) {
  if (p->up) { pause_sel = (pause_sel + NPAUSE - 1) % NPAUSE; audio_event(SND_MENU); }
  if (p->down) { pause_sel = (pause_sel + 1) % NPAUSE; audio_event(SND_MENU); }
  if (p->pause || p->back) { state = ST_RACE; return 1; }
  int d = p->right - p->left;
  if (d && pause_sel == 3) S.steer_mode = !S.steer_mode;
  if (d && pause_sel == 4) S.camera = (S.camera + d + CAM_COUNT) % CAM_COUNT;
  if (!p->ok) return 1;
  audio_event(SND_MENU);
  switch (pause_sel) {
    case 0: state = ST_RACE; break;
    case 1: game_start_race(); break;
    case 2: race_respawn(&race, &race.cars[race.player]); state = ST_RACE; break;
    case 3: S.steer_mode = !S.steer_mode; break;
    case 4: S.camera = (S.camera + 1) % CAM_COUNT; break;
    case 5: state = ST_MENU; preview_track(); break;
  }
  return 1;
}

static void draw_pause(void) {
  static const char *CAMS[] = {"CHASE", "FAR CHASE", "HOOD"};
  panel(140, 110, 360, 250);
  font_text(320, 126, 4, 0xFFFFFFFFu, "PAUSED", ALIGN_CENTER);
  float y = 172, dy = 30;
  const char *rows[NPAUSE] = {"RESUME", "RESTART RACE", "RESET TRUCK", "REMOTE STEERING", "CAMERA", "QUIT TO MENU"};
  for (int i = 0; i < NPAUSE; i++, y += dy) {
    u32 col = i == pause_sel ? 0xF2C230FFu : 0xE8E8E8FFu;
    if (i == pause_sel) rect2d(156, y - 6, 328, 24, 0xFFFFFF18u);
    font_text(170, y, 2.2f, col, rows[i], ALIGN_LEFT);
    if (i == 3) font_text(470, y, 2.2f, col, S.steer_mode == STEER_TILT ? "TILT" : "D-PAD", ALIGN_RIGHT);
    if (i == 4) font_text(470, y, 2.2f, col, CAMS[S.camera], ALIGN_RIGHT);
  }
}

static void draw_results(void) {
  char b[64];
  panel(90, 60, 460, 60 + race.ncars * 30 + 40);
  font_text(320, 74, 4, 0xFFFFFFFFu, "RESULTS", ALIGN_CENTER);
  font_text(320, 104, 2, 0xF2C230FFu, race.t->name, ALIGN_CENTER);
  for (int i = 0; i < race.ncars; i++) {
    const Car *c = &race.cars[race.order[i]];
    float y = 134 + i * 30;
    u32 col = c->is_player ? 0xF2C230FFu : 0xE8E8E8FFu;
    snprintf(b, sizeof b, "%d", i + 1);
    font_text(120, y, 2.5f, col, b, ALIGN_LEFT);
    rect2d(150, y + 1, 14, 14, PAINTS[c->paint].rgb << 8 | 255);
    snprintf(b, sizeof b, "#%d %s", c->number, c->name);
    font_text(176, y, 2.5f, col, b, ALIGN_LEFT);
    fmt_time(b, sizeof b, c->time);
    if (c->finished == 2) { size_t n = strlen(b); snprintf(b + n, sizeof b - n, "*"); }
    font_text(520, y, 2.5f, col, b, ALIGN_RIGHT);
  }
  font_text(320, 134 + race.ncars * 30 + 12, 2, 0xD0D0D0FFu, "2 OR A: RACE AGAIN    1 OR B: MENU", ALIGN_CENTER);
}

// ------------------------------------------------------------------ frame
static void drive_player(const Pad *p) {
  if (race.player < 0 || race.autopilot) return;
  Car *c = &race.cars[race.player];
  c->in_steer = p->steer;
  c->in_throttle = p->throttle;
  c->in_brake = p->brake;
  c->in_boost = p->boost;
  c->in_hand = p->hand;
  c->in_analog = p->analog;
}

int game_frame(const Pad *pad, float dt) {
  if (dt > 0.1f) dt = 0.1f;
  clock_ += dt;
  fps_t += dt; fps_n++;
  if (fps_t >= 0.5f) { fps = fps_n / fps_t; fps_t = 0; fps_n = 0; }
  if (pad->connected) last_ctrl = pad->kind;

  switch (state) {
    case ST_TITLE:
      if (pad->ok) { state = ST_MENU; audio_event(SND_MENU); }
      if (pad->quit) return 0;
      break;
    case ST_MENU: menu_input(pad); if (pad->quit) return 0; break;
    case ST_RACE:
      if (pad->pause || pad->quit) { state = ST_PAUSE; pause_sel = 0; break; }
      if (pad->camera) S.camera = (S.camera + 1) % CAM_COUNT;
      if (pad->toggle_steer) S.steer_mode = !S.steer_mode;
      drive_player(pad);
      acc += dt;
      while (acc >= 1.0f / 60) {
        race_step(&race, 1.0f / 60);
        acc -= 1.0f / 60;
      }
      if (race.state == RS_DONE && !race.autopilot) state = ST_RESULTS;
      break;
    case ST_PAUSE: pause_input(pad); break;
    case ST_RESULTS:
      if (pad->ok) game_start_race();
      else if (pad->back) { state = ST_MENU; preview_track(); }
      break;
  }
  // engine note for the player's truck
  if ((state == ST_RACE || state == ST_RESULTS) && race.player >= 0) {
    const Car *c = &race.cars[race.player];
    audio_engine(1, clampf((c->rpm - 950) / 6050, 0, 1), c->in_throttle);
  } else audio_engine(0, 0, 0);

  update_camera(dt);
  gfx_frame_begin(0x000000FFu);
  render_scene(&race, &cam, clock_);
  gfx_ortho(640, 480);
  gfx_depth(0, 0);
  gfx_blend(1);
  Pad shown = *pad;
  shown.kind = last_ctrl;
  if (state == ST_TITLE) draw_title();
  else if (state == ST_MENU) draw_menu(&shown);
  else {
    if (race.player >= 0) draw_hud(&shown);
    if (state == ST_PAUSE) draw_pause();
    if (state == ST_RESULTS) draw_results();
  }
  if (game_show_stats) draw_stats();
  gfx_blend(0);
  gfx_depth(1, 1);
  gfx_frame_end();
  return 1;
}
