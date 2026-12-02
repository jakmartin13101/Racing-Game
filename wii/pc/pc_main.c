// PC harness for the Wii game code (not part of the Wii build):
//   ./preview shots OUTDIR     render screenshots of the menus, races and trucks through pc_gfx.c
//   ./preview sim              race every track headless with the AI in every seat and report the results
// It uses exactly the same game, physics, AI and renderer code as the Wii build; only the platform layer
// (drawing, controllers, sound, data loading) is swapped.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../source/gr.h"
#include "../source/game.h"
#include "../source/render.h"
#include "../source/truck.h"

extern int pc_width, pc_height;
void pc_save_ppm(const char *path);

static u8 *load(const char *path, size_t *n) {
  FILE *f = fopen(path, "rb");
  if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(1); }
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  u8 *b = malloc(*n);
  if (fread(b, 1, *n, f) != *n) exit(1);
  fclose(f);
  return b;
}
static const char *DATA = "data";
const u8 *plat_world_data(size_t *size) { char p[512]; snprintf(p, sizeof p, "%s/world.bin", DATA); return load(p, size); }
const u8 *plat_tracks_data(size_t *size) { char p[512]; snprintf(p, sizeof p, "%s/tracks.bin", DATA); return load(p, size); }
double plat_time(void) { return clock() / (double)CLOCKS_PER_SEC; }
void audio_engine(int on, float rpm01, float load) { (void)on; (void)rpm01; (void)load; }
void audio_event(int kind) { (void)kind; }
void input_poll(Pad *p, int a, int b) { (void)a; (void)b; memset(p, 0, sizeof *p); }

static Pad idle = {1, CTRL_SIDEWAYS};

static void shot(const char *dir, const char *name) {
  char p[512];
  snprintf(p, sizeof p, "%s/%s.ppm", dir, name);
  pc_save_ppm(p);
  printf("  %s\n", p);
}

static void run(float secs) {
  int n = (int)(secs * 60);
  for (int i = 0; i < n; i++) game_frame(&idle, 1.0f / 60);
}

static int sim(void) {
  if (!world_load() || !tracks_load()) return 1;
  int fails = 0;
  for (int t = 0; t < NTRACKS; t++) {
    static Race r;
    r.autopilot = 1;
    race_start(&r, t, 7, TRACKS[t].closed ? 2 : 1, DIFF_NORMAL, 0, "AUTO");
    int respawns[MAX_CARS] = {0};
    float top[MAX_CARS] = {0}, air = 0;
    float limit = 60 * 14;
    int steps = 0;
    while (steps < limit * 60) {
      Vec3 before[MAX_CARS];
      for (int k = 0; k < r.ncars; k++) before[k] = r.cars[k].p;
      race_step(&r, 1.0f / 60);
      steps++;
      for (int k = 0; k < r.ncars; k++) {
        float dx = r.cars[k].p.x - before[k].x, dz = r.cars[k].p.z - before[k].z;
        if (dx * dx + dz * dz > 25) respawns[k]++;  // jumped more than 5 m in a step: put back on the road
        if (car_speed(&r.cars[k]) > top[k]) top[k] = car_speed(&r.cars[k]);
        if (!r.cars[k].ground) air += 1.0f / 60;
      }
      if (r.state == RS_DONE || r.nfinished == r.ncars) break;
    }
    printf("%-16s %s, %.0f m, %d lap%s\n", TRACKS[t].name, TRACKS[t].closed ? "circuit" : "sprint", TRACKS[t].length,
           r.laps, r.laps > 1 ? "s" : "");
    for (int i = 0; i < r.ncars; i++) {
      const Car *c = &r.cars[r.order[i]];
      int k = r.order[i];
      printf("   %d. #%-2d %-13s %s  %6.1f s  top %3.0f km/h  put back %d\n", i + 1, c->number, c->name,
             c->finished ? "finished" : "RUNNING ", c->finished ? c->time : r.time, top[k] * 3.6f, respawns[k]);
      if (!c->finished) fails++;
    }
    printf("   truck-seconds in the air: %.0f\n", air);
  }
  return fails ? 2 : 0;
}

// follow one truck through a stretch of track, every few steps
static int trace(int track, int car, int row0, int row1) {
  if (!world_load() || !tracks_load()) return 1;
  static Race r;
  r.autopilot = 1;
  race_start(&r, track, 7, 2, DIFF_NORMAL, 0, "AUTO");
  extern const Car *car_debug;
  for (int s = 0; s < 60 * 900 && r.state != RS_DONE; s++) {
    const Car *c = &r.cars[car];
    car_debug = (c->row >= row0 && c->row <= row1) ? c : 0;
    race_step(&r, 1.0f / 60);
    if (c->row >= row0 && c->row <= row1 && s % 4 == 0) {
      float lat;
      int row = trk_nearest(r.t, c->p.x, c->p.z, c->row, &lat, 0);
      printf("t %6.2f row %4d lat %6.1f y %7.2f gnd %7.2f road %7.2f v %5.1f vy %6.1f yaw %6.1f head %6.1f g %d st %5.2f thr %.0f brk %.1f\n",
             r.time, c->row, lat, c->p.y, ground_height(r.t, row, lat, c->p.x, c->p.z, 0), trk_road_y(r.t, row, 0), car_speed(c), c->v.y,
             c->yaw * 57.3f, trk_heading(r.t, row) * 57.3f, c->ground, c->steer, c->in_throttle, c->in_brake);
    }
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc > 2 && !strcmp(argv[1], "data")) { DATA = argv[2]; argc -= 2; argv += 2; }
  if (argc > 5 && !strcmp(argv[1], "trace")) return trace(atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]));
  if (argc > 1 && !strcmp(argv[1], "sim")) return sim();
  const char *dir = argc > 2 ? argv[2] : ".";
  gfx_init();
  if (!game_init()) return 1;
  game_show_stats = 1;
  Settings *S = game_settings();
  Race *r = game_race();

  // title and menu, over the slow orbit of the first track's grid
  run(1.0f);
  shot(dir, "01-title");
  game_set_state(ST_MENU);
  run(0.5f);
  shot(dir, "02-menu");

  // a race on each track with the AI driving the player's truck too
  static const struct { int track; float at[3]; } plan[4] = {
    {0, {3.0f, 30.0f, 52.0f}}, {2, {3.0f, 25.0f, 50.0f}}, {1, {3.0f, 45.0f, 80.0f}}, {3, {3.0f, 40.0f, 95.0f}},
  };
  int n = 3;
  for (int p = 0; p < 4; p++) {
    if (plan[p].track >= NTRACKS) continue;
    S->track = plan[p].track;
    S->opponents = 7;
    S->camera = CAM_CHASE;
    r->autopilot = 1;
    game_start_race();
    float t = 0;
    for (int k = 0; k < 3; k++) {
      run(plan[p].at[k] - t);
      t = plan[p].at[k];
      char name[64];
      snprintf(name, sizeof name, "%02d-%s-%d", n++, TRACKS[plan[p].track].id, k + 1);
      shot(dir, name);
    }
  }
  // the trucks up close, parked on the Caldera Loop grid
  S->track = 0;
  S->opponents = 7;
  r->autopilot = 1;
  game_start_race();
  run(0.2f);
  {
    const Car *c = &r->cars[r->player], *o = &r->cars[r->player - 1];
    float fx = sinf(c->yaw), fz = cosf(c->yaw), rx = -fz, rz = fx;
    Camera cm;
    cm.eye = v3(c->p.x + fx * 7.5f + rx * 4.5f, c->p.y + 2.2f, c->p.z + fz * 7.5f + rz * 4.5f);
    cm.target = v3((c->p.x + o->p.x) / 2, c->p.y + 1.0f, (c->p.z + o->p.z) / 2);
    cm.fov = 50;
    game_cam_override = &cm;
    game_show_stats = 0;
    run(0.05f);
    shot(dir, "20-trucks-front");
    cm.eye = v3(c->p.x - rx * 6.5f - fx * 1.0f, c->p.y + 1.6f, c->p.z - rz * 6.5f - fz * 1.0f);
    cm.target = v3(c->p.x, c->p.y + 1.1f, c->p.z);
    run(0.05f);
    shot(dir, "21-truck-side");
    cm.eye = v3(c->p.x - fx * 6.0f - rx * 3.0f, c->p.y + 2.6f, c->p.z - fz * 6.0f - rz * 3.0f);
    run(0.05f);
    shot(dir, "22-truck-rear");
    game_cam_override = 0;
  }
  return 0;
}
