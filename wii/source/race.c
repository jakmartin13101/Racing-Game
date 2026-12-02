#include <string.h>
#include <stdio.h>
#include "race.h"
#include "truck.h"

// the same difficulty table as game/src/ai.js
const Difficulty DIFFS[3] = {
  {7.5f, 0.86f, 0.10f, 0.5f},
  {9.0f, 0.95f, 0.07f, 0.25f},
  {10.5f, 1.02f, 0.04f, 0.08f},
};
const char *DIFF_NAMES[3] = {"EASY", "NORMAL", "HARD"};

// the browser game's paints (game/src/vehicle.js PAINTS), as plain colours
const Paint PAINTS[NPAINTS] = {
  {"ASHFIRE ORANGE", 0xD9551Cu}, {"COBALT BLUE", 0x1F4FC8u}, {"MOSS GREEN", 0x4C6B22u}, {"SULPHUR YELLOW", 0xF0C21Au},
  {"GHOST WHITE", 0xE8E8E4u}, {"GUNMETAL", 0x3A3D42u}, {"CRIMSON", 0xB3121Bu}, {"VIOLET", 0x6E2AA8u},
};

// the browser game's field (game/src/race.js)
static const struct { const char *name; int number; } DRIVERS[7] = {
  {"R. OKAFOR", 7}, {"M. LINDQVIST", 14}, {"J. NAVARRO", 3}, {"K. TANAKA", 88},
  {"D. WHITLOCK", 21}, {"S. MOREAU", 55}, {"A. PETROV", 9},
};

float race_goal(const Race *r) { return r->t->closed ? (float)(r->laps * r->t->n) : (float)r->t->finishRel; }

void race_start(Race *r, int track, int opponents, int laps, int diff, int paint, const char *player_name) {
  for (int i = 0; i < r->ncars; i++) truck_free(r->cars[i].model);
  int auto_ = r->autopilot;
  memset(r, 0, sizeof *r);
  r->autopilot = auto_;
  r->track_index = track;
  r->t = &TRACKS[track];
  r->laps = r->t->closed ? laps : 1;
  r->diff = diff;
  r->ncars = opponents + 1;
  if (r->ncars > MAX_CARS) r->ncars = MAX_CARS;
  // the player starts at the back of the grid, as in the browser game
  r->player = r->ncars - 1;
  r->state = RS_COUNTDOWN;
  r->countdown = 3.5f;
  for (int k = 0; k < r->ncars; k++) {
    Car *c = &r->cars[k];
    memset(c, 0, sizeof *c);
    float x, z, yaw;
    int row;
    trk_grid_slot(r->t, k, &x, &z, &yaw, &row);
    float lat = (x - r->t->r[row].x) * -r->t->tz[row] + (z - r->t->r[row].z) * r->t->tx[row];
    car_reset(c, r->t, row, lat, yaw, 0);
    c->boost = 1;
    c->power = 1;
    c->gear = 1;
    c->seed = 0x9E3779B9u * (k + 1) + track * 7919u;
    c->is_player = k == r->player;
    if (c->is_player) {
      snprintf(c->name, sizeof c->name, "%s", player_name && *player_name ? player_name : "YOU");
      c->number = 27;
      c->paint = paint;
    } else {
      snprintf(c->name, sizeof c->name, "%s", DRIVERS[k % 7].name);
      c->number = DRIVERS[k % 7].number;
      c->paint = (paint + 1 + k) % NPAINTS;
    }
    c->prev_rel = trk_rel(r->t, c->row);
    ai_init(c, r->t, &DIFFS[diff]);
    c->model = truck_build(PAINTS[c->paint].rgb, c->number);
  }
  for (int k = 0; k < r->ncars; k++) r->order[k] = k;
}

static float dist_of(const Race *r, const Car *c) {
  float rel = trk_rel(r->t, c->row);
  return r->t->closed ? (c->lap - 1) * r->t->n + rel : rel;
}

#ifndef GEKKO
#include <stdlib.h>
static int dbg = -1;
#define DBG(...) do { if (dbg < 0) dbg = getenv("GR_DEBUG") != 0; if (dbg) printf(__VA_ARGS__); } while (0)
#else
#define DBG(...)
#endif

void race_respawn(Race *r, Car *c) {
  const Track *t = r->t;
  DBG("%s #%d respawn at row %d (lava %.1f off %.0f y %.1f ground %.1f safe %d)\n", t->id, c->number, c->row, c->lava_t, c->off,
      c->p.y, world_height(c->p.x, c->p.z), c->last_safe);
  int row = c->last_safe;
  // fell into the lava jump: carry on from the far side of the gap
  if (t->jump >= 0 && t->jumpLand >= 0) {
    int d = trk_ahead(t, row, t->jump);
    if (d >= -10 && d < 220 && trk_ahead(t, t->jump, c->row) >= -40 && trk_ahead(t, t->jump, c->row) < 80) row = t->jumpLand;
  }
  // fell short of the crater leap: put down on the far side, as the browser game's guard does
  if (t->lip >= 0 && c->row >= t->lip - 45 && c->row <= t->td + 20) row = t->td + 12;
  row = trk_wrap(t, row);
  car_reset(c, t, row, 0, trk_heading(t, row), 14);
  c->last_safe = row;
}

int race_position(const Race *r, int car) {
  for (int i = 0; i < r->ncars; i++)
    if (r->order[i] == car) return i + 1;
  return r->ncars;
}

void race_step(Race *r, float dt) {
  const Track *t = r->t;
  int racing = r->state != RS_COUNTDOWN;
  if (r->state == RS_COUNTDOWN) {
    int before = (int)ceilf(r->countdown);
    r->countdown -= dt;
    int after = (int)ceilf(r->countdown);
    if (after != before && after > 0 && after <= 3) audio_event(SND_BEEP);
    if (r->countdown <= 0) { r->state = RS_RACING; audio_event(SND_GO); }
  } else {
    r->time += dt;
  }
  float pdist = r->player >= 0 ? r->cars[r->player].dist : 0;

  for (int k = 0; k < r->ncars; k++) {
    Car *c = &r->cars[k];
    int human = k == r->player && !r->autopilot;
    if (!human) {
      ai_update(r, c, dt, c->finished ? 0 : pdist - c->dist);
      if (c->finished) { c->in_throttle = 0; c->in_brake = car_speed(c) > 3 ? 0.5f : 0; c->in_boost = 0; }
    }
    if (!racing) {
      // held on the line: revs only
      c->in_brake = 1;
      c->in_boost = 0;
    }
    if (c->is_player && c->finished && !r->autopilot) { c->in_throttle = 0; c->in_brake = 0.4f; c->in_boost = 0; }
  }
  for (int k = 0; k < r->ncars; k++) car_step(&r->cars[k], t, dt);
  for (int a = 0; a < r->ncars; a++)
    for (int b = a + 1; b < r->ncars; b++) car_collide(&r->cars[a], &r->cars[b]);
  if (W.nbuild)
    for (int k = 0; k < r->ncars; k++) car_collide_buildings(&r->cars[k]);

  for (int k = 0; k < r->ncars; k++) {
    Car *c = &r->cars[k];
    // lava, far off course, or stuck for a long while
    if (c->lava_t < 0) race_respawn(r, c);
    else if (c->off > 120) race_respawn(r, c);
    else if (c->is_player && !r->autopilot) {
      if (car_speed(c) < 1.0f && c->in_throttle > 0.5f && racing) c->stuck_t += dt; else c->stuck_t = 0;
      if (c->stuck_t > 4) race_respawn(r, c);
    }
    // lap counting across the line
    float rel = trk_rel(t, c->row);
    if (t->closed) {
      if (c->prev_rel < 0 && rel >= 0 && c->prev_rel > -60) c->lap++;
      else if (c->prev_rel >= 0 && rel < 0 && rel > -60) c->lap--;
    }
    c->prev_rel = rel;
    c->dist = dist_of(r, c);
    if (!c->finished && racing && c->dist >= race_goal(r)) {
      c->finished = 1;
      c->time = r->time;
      r->nfinished++;
    }
  }
  // standings: finishers by time, the rest by distance covered
  for (int i = 1; i < r->ncars; i++) {
    int v = r->order[i], j = i;
    while (j > 0) {
      const Car *a = &r->cars[r->order[j - 1]], *b = &r->cars[v];
      int b_better = (a->finished && b->finished) ? b->time < a->time : a->finished != b->finished ? b->finished : b->dist > a->dist;
      if (!b_better) break;
      r->order[j] = r->order[j - 1];
      j--;
    }
    r->order[j] = v;
  }
  if (r->state == RS_RACING && r->player >= 0 && r->cars[r->player].finished) {
    r->after_finish += dt;
    if (r->after_finish > 7 || r->nfinished == r->ncars) {
      r->state = RS_DONE;
      // trucks still running get a time from the distance they have left
      for (int k = 0; k < r->ncars; k++) {
        Car *c = &r->cars[k];
        if (!c->finished) { c->time = r->time + (race_goal(r) - c->dist) / 33.0f; c->finished = 2; }
      }
    }
  }
}
