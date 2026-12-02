// Opponent drivers: a port of game/src/ai.js. Pure pursuit for steering, a braking-distance speed plan for
// throttle and brake, lane offsets for overtaking, flat out for the lava jump, and stuck recovery.
#include "race.h"

static float rnd(Car *c) {
  c->seed = c->seed * 1664525u + 1013904223u;
  return (c->seed >> 8) / 16777216.0f;
}

void ai_init(Car *c, const Track *t, const Difficulty *d) {
  c->skill = d->pace * (0.96f + rnd(c) * 0.08f);
  c->lane_pref = (rnd(c) - 0.5f) * t->width * 0.35f;
  c->lane = c->lane_pref;
  c->phase = rnd(c) * 10;
}

void ai_update(Race *r, Car *c, float dt, float leader_gap) {
  const Track *t = r->t;
  const Difficulty *d = &DIFFS[r->diff];
  float spd = car_speed(c);
  int i = c->row;
  float fx = sinf(c->yaw), fz = cosf(c->yaw);

  // drift the preferred lane a little so the pack doesn't run single file
  c->phase += dt * 0.15f;
  float goal = c->lane_pref + sinf(c->phase) * t->width * 0.12f;
  for (int k = 0; k < r->ncars; k++) {
    const Car *o = &r->cars[k];
    if (o == c) continue;
    float dx = o->p.x - c->p.x, dz = o->p.z - c->p.z;
    float ahead = dx * fx + dz * fz;
    if (ahead < 0 || ahead > 16) continue;
    float side = dx * -fz + dz * fx;  // + means the other truck is on our right
    if (fabsf(side) < 2.6f) goal += (side > 0 ? -1 : 1) * t->width * 0.3f;
  }
  goal *= 1 - clampf(trk_turn_ahead(t, i, 0, 40) / 0.9f, 0, 1) * 0.7f;
  float lim = t->width * 0.36f;
  goal = clampf(goal, -lim, lim);
  int jumping = 0;
  if (t->jump >= 0) {
    int dj = trk_ahead(t, i, t->jump);
    if (dj >= 0 && dj < 200) goal = 0;
  }
  if (t->lip >= 0 && i < t->lip && t->lip - i < 150) goal = 0;
  c->lane += (goal - c->lane) * clampf(dt * 1.2f, 0, 1);

  // steering: pure pursuit on a point ahead along the line
  int look = (int)(7 + spd * 0.5f);
  int j = trk_wrap(t, i + look);
  float tx = t->r[j].x - t->tz[j] * c->lane - c->p.x;
  float tz = t->r[j].z + t->tx[j] * c->lane - c->p.z;
  float diff = wrap_angle(atan2f(tx, tz) - c->yaw);
  float steer = clampf(-diff * 2.4f, -1, 1);

  // speed plan: the slowest speed any corner ahead allows given our braking
  float grip = d->grip * c->skill;
  float grade = (trk_row(t, i + 40)->yc - trk_row(t, i)->yc) / 40;
  float decel = clampf(6 + 9.81f * grade, 2.5f, 8);
  float horizon = 30 + spd * spd / (2 * decel);
  if (horizon > 220) horizon = 220;
  float target = 60;
  for (int k = 6; k < horizon; k += 3) {
    float kk = fabsf(t->curv[trk_wrap(t, i + k)]);
    float vmax = sqrtf(grip / (kk > 1e-4f ? kk : 1e-4f));
    float v = sqrtf(vmax * vmax + 2 * decel * k);
    if (v < target) target = v;
  }
  target *= c->skill;
  // keep off the brakes on the lava jump approach so it clears the gap
  if (t->jump >= 0) {
    int dj = trk_ahead(t, i, t->jump);
    if (dj > 0 && dj < 160) { float m = dj < 120 ? 44 : 36; if (m > target) target = m; jumping = dj < 120; }
  }
  // the crater leap needs speed on the run-in
  if (t->lip >= 0 && i < t->lip && t->lip - i < 150 && target < 40) target = 40;
  // occasional small mistakes on easier settings
  if (rnd(c) < d->mistakes * dt * 0.2f) c->ai_lift = 0.6f + rnd(c) * 0.8f;
  if (c->ai_lift > 0) { c->ai_lift -= dt; target *= 0.75f; }

  float throttle = spd < target ? 1.0f : 0.0f;
  float brake = spd > target + 1 ? clampf((spd - target) / 4, 0.25f, 1) : 0;
  int boost = ((target > spd + 8 && c->boost > 0.5f && fabsf(steer) < 0.25f) || jumping) && c->boost > 0.07f;

  // rubber band: a few percent of power, towards the player
  c->power = 1 + clampf(leader_gap / 350, -1, 1) * d->band;

  // stuck recovery: back up, then try again; respawn after three goes
  if (c->ai_reverse > 0) {
    c->ai_reverse -= dt;
    throttle = 0; brake = 1; steer = -steer;
  } else if (spd < 1.5f && r->state == RS_RACING && !c->finished) {
    c->ai_stuck_t += dt;
    if (c->ai_stuck_t > 2.2f) { c->ai_reverse = 1.4f; c->ai_stuck_t = 0; c->stuck_t += 1; }
  } else {
    c->ai_stuck_t = 0;
    if (spd > 6) c->stuck_t = 0;
  }
  if (c->stuck_t >= 3 && !c->finished) { c->stuck_t = 0; race_respawn(r, c); }

  c->in_throttle = throttle;
  c->in_brake = brake;
  c->in_boost = boost;
  c->in_hand = 0;
  c->in_analog = 1;
  c->in_steer += (steer - c->in_steer) * clampf(dt * 10, 0, 1);
}
