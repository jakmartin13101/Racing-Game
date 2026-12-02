#include "car.h"

#define G 9.81f
#define WHEELBASE 3.17f
#define TOP 55.0f        // m/s flat out on the road (about 200 km/h), as the browser game's tune
#define TOP_BOOST 63.0f
static const float GEARS[6] = {3.2f, 2.1f, 1.5f, 1.15f, 0.92f, 0.76f};

#ifndef GEKKO
#include <stdio.h>
const Car *car_debug;
#endif

float car_speed(const Car *c) { return sqrtf(c->v.x * c->v.x + c->v.z * c->v.z); }

static float probe(const Car *c, const Track *t, float x, float z, float *surface) {
  const Row *r = trk_row(t, c->row);
  int i = trk_wrap(t, c->row);
  float lat = (x - r->x) * -t->tz[i] + (z - r->z) * t->tx[i];
  return ground_height(t, c->row, lat, x, z, surface);
}

void car_reset(Car *c, const Track *t, int row, float lat, float yaw, float speed) {
  row = trk_wrap(t, row);
  const Row *r = &t->r[row];
  c->p.x = r->x - t->tz[row] * lat;
  c->p.z = r->z + t->tx[row] * lat;
  c->row = row;
  c->lat = lat;
  c->p.y = ground_height(t, row, lat, c->p.x, c->p.z, &c->surface);
  c->yaw = yaw;
  c->yaw_rate = 0;
  // already moving with the slope of the road, so a truck put down on a steep hill stays on it
  float ahead = ground_height(t, row, lat, c->p.x + sinf(yaw) * 1.5f, c->p.z + cosf(yaw) * 1.5f, 0);
  c->v = v3(sinf(yaw) * speed, (ahead - c->p.y) / 1.5f * speed, cosf(yaw) * speed);
  c->ground = 1;
  c->air = 0;
  c->pitch = c->roll = c->susp = 0;
  c->steer = 0;
  c->lava_t = 0;
  c->leaping = 0;
  c->stuck_t = 0;
  c->last_safe = row;
}

void car_step(Car *c, const Track *t, float dt) {
  c->row = trk_nearest(t, c->p.x, c->p.z, c->row, &c->lat, &c->off);
  Vec3 f = v3(sinf(c->yaw), 0, cosf(c->yaw));
  Vec3 rt = v3(-cosf(c->yaw), 0, sinf(c->yaw));  // the truck's right-hand side

  // steering: digital buttons ease in, analog sticks and tilt follow closely
  float rate = c->in_analog ? 12.0f : (c->in_steer == 0 ? 6.0f : 3.5f);
  c->steer += (c->in_steer - c->steer) * clampf(dt * rate, 0, 1);

  if (c->lava_t > 0) {  // sinking: no control
    c->v = v3scale(c->v, 1 - clampf(dt * 3, 0, 1));
    c->p.y -= dt * 0.8f;
    c->lava_t -= dt;
    if (c->lava_t <= 0) c->lava_t = -1;  // the race puts the truck back on the road
    return;
  }

  float vf = c->v.x * f.x + c->v.z * f.z, vr = c->v.x * rt.x + c->v.z * rt.z;
  float slopeF = 0, slopeR = 0, along = 0;
  if (c->ground) {
    float s;
    float gF = probe(c, t, c->p.x + f.x * 1.6f, c->p.z + f.z * 1.6f, &s);
    float gB = probe(c, t, c->p.x - f.x * 1.6f, c->p.z - f.z * 1.6f, &s);
    float gR = probe(c, t, c->p.x + rt.x, c->p.z + rt.z, &s);
    float gL = probe(c, t, c->p.x - rt.x, c->p.z - rt.z, &s);
    probe(c, t, c->p.x, c->p.z, &c->surface);
    slopeF = clampf((gF - gB) / 3.2f, -1, 1);
    slopeR = clampf((gR - gL) / 2.0f, -1, 1);
    float grip = lerpf(0.82f, 1.0f, c->surface);
    float sp = fabsf(vf);

    // six-speed box: only for the rev counter and the engine note
    int gear = c->gear < 1 ? 1 : c->gear;
    float wheel_rpm = sp / (2 * PI_F * 0.5f) * 60;
    float rpm = wheel_rpm * GEARS[gear - 1] * 7.0f;
    if (rpm > 6500 && gear < 6) { gear++; c->shift = 0.16f; }
    else if (rpm < 2900 && gear > 1) gear--;
    c->gear = gear;
    c->rpm = clampf(wheel_rpm * GEARS[gear - 1] * 7.0f, 950, 7000);
    if (c->shift > 0) c->shift -= dt;

    int boosting = c->in_boost && c->boost > 0.02f && c->in_throttle > 0.1f;
    float top = (boosting ? TOP_BOOST : TOP) * c->power;
    float a = 0;
    if (c->in_throttle > 0) {
      if (vf < -0.5f) a += 9.0f * c->in_throttle;
      else {
        float fr = clampf(vf / top, 0, 1.05f);
        float torque = clampf(1 - powf((c->rpm - 4800) / 5200, 2) * 1.4f, 0.55f, 1);
        a += c->in_throttle * 5.2f * (1 - fr * fr) * torque * (c->shift > 0 ? 0.35f : 1) * grip;
      }
    }
    if (boosting) {
      a += 2.8f * (1 - clampf(vf / TOP_BOOST, 0, 1));
      c->boost -= dt * 0.11f;
    } else if (c->boost < 1) c->boost += dt * 0.035f;
    if (c->in_brake > 0) {
      if (vf > 0.8f) a -= 12.0f * c->in_brake * grip;
      else if (vf > -13) a -= 3.4f * c->in_brake;
    }
    vf += a * dt;
    along = a;
    // resistances: air drag, rolling, engine braking off the throttle, loose ground dragging at the tyres
    float res = 0.0003f * vf * vf + 0.18f + (1 - c->surface) * 0.9f;
    if (c->in_throttle == 0 && c->in_brake == 0) res += 0.7f;
    if (c->in_hand && sp > 0.5f) res += 5.0f * grip;
    vf = approach(vf, 0, res * dt);
    // gravity along the slope
    vf -= G * slopeF / sqrtf(1 + slopeF * slopeF) * dt;
    vr -= G * slopeR / sqrtf(1 + slopeR * slopeR) * dt * 0.6f;
    // tyres kill sideways sliding up to their grip; the handbrake lets the tail go
    float lat_max = 12.0f * grip * (c->in_hand ? 0.35f : 1.0f);
    vr = approach(vr, 0, lat_max * dt);
    // yaw: a bicycle model with less lock at speed, limited by the grip
    float ang = c->steer * 0.5f / (1 + fabsf(vf) / 20);
    float target = -vf * tanf(ang) / WHEELBASE;
    float lim = lat_max * 1.1f / (fabsf(vf) > 3 ? fabsf(vf) : 3);
    if (c->in_hand) { target *= 1.4f; lim *= 2; }
    target = clampf(target, -lim, lim);
    c->yaw_rate += (target - c->yaw_rate) * clampf(dt * 9, 0, 1);
    c->wheel_steer = ang;
    float vy = c->v.y;  // vertical speed comes from actually following the ground, below
    c->v = v3add(v3scale(f, vf), v3scale(rt, vr));
    c->v.y = vy;
    c->air = 0;
    // the crater leap (Eruption): the eruption itself flings a fast truck off the kicker
    if (t->lip >= 0 && !c->leaping && vf > 18 && c->row >= t->lip - 2 && c->row <= t->lip + 2) {
      float ang2 = t->leapAngle * PI_F / 180;
      c->v = v3add(v3scale(f, t->leapV * cosf(ang2)), v3(0, t->leapV * sinf(ang2), 0));
      c->ground = 0;
      c->leaping = 1;
    }
  } else {
    c->air += dt;
    c->v.y -= G * dt;
    c->yaw_rate *= 1 - clampf(dt * 1.5f, 0, 1);
    c->yaw_rate += -c->steer * 0.5f * dt;
    if (c->boost < 1) c->boost += dt * 0.035f;
  }
  c->yaw = wrap_angle(c->yaw + c->yaw_rate * dt);

  // move, then settle on (or leave, or hit) the ground
  Vec3 np = v3add(c->p, v3scale(c->v, dt));
  int nrow = trk_nearest(t, np.x, np.z, c->row, 0, 0);
  int keep = c->row;
  c->row = nrow;
  float ng = probe(c, t, np.x, np.z, 0);
  float cur = c->ground ? c->p.y : c->p.y + c->v.y * dt;
  if (ng - cur > 1.0f + car_speed(c) * dt * 1.8f) {
    // a wall of rock or the far side of a gap: stop dead against it
    c->row = keep;
    c->v.x *= -0.2f; c->v.z *= -0.2f;
    c->p.y = c->ground ? c->p.y : cur;
  } else if (c->ground) {
    // stay on the ground unless a free-flying truck would be clear of it by more than a few centimetres:
    // small creases in the coarse terrain don't throw the truck in the air, real crests and lips do
    float ballistic = c->p.y + c->v.y * dt - 0.5f * G * dt * dt;
#ifndef GEKKO
    if (c == car_debug) printf("   step y %.3f vy %.2f ng %.3f ball %.3f slopeF %.3f slopeR %.3f\n", c->p.y, c->v.y, ng, ballistic, slopeF, slopeR);
#endif
    if (ng < ballistic - 0.06f && c->v.y > (ng - c->p.y) / dt) {
      c->ground = 0;
      c->p = np;
      c->p.y = ballistic;
    } else {
      // follow the ground; a sudden step up (a kerb, a crease in the terrain) bumps the truck rather than
      // launching it
      float follow = (ng - c->p.y) / dt;
      c->v.y = follow > c->v.y + 3 ? c->v.y + 3 : follow;
      c->p = np;
      c->p.y = ng;
    }
  } else {
    c->p = np;
    // touch down: on the ground, or skimming just above it while coming down
    if (c->p.y <= ng || (c->p.y < ng + 0.3f && c->v.y <= 0)) {
      float impact = -c->v.y;
      c->p.y = ng;
      c->ground = 1;
      c->leaping = 0;
      c->land_impact = impact;
      // keep the speed along the ground, lose the part into it
      float hs = car_speed(c);
      float slope = 0;
      if (hs > 0.5f) {
        float dx = c->v.x / hs * 1.5f, dz = c->v.z / hs * 1.5f;
        // forward of the wheels only: behind may be the gap just cleared
        slope = (probe(c, t, c->p.x + dx, c->p.z + dz, 0) - ng) / 1.5f;
      }
      float along_vy = hs * clampf(slope, -1.2f, 1.2f);
      impact = along_vy - c->v.y;
      c->land_impact = impact;
      c->susp -= clampf(impact * 0.03f, 0, 0.35f);
      if (impact > 10) { c->v.x *= 0.88f; c->v.z *= 0.88f; }
      if (impact > 5 && c->is_player) audio_event(SND_LAND);
      c->v.y = along_vy;
    }
  }

  // body attitude: follow the ground, lean out of corners, squat and dive with the throttle and brakes
  float tp, tr;
  if (c->ground) {
    tp = atanf(slopeF) - along * 0.006f;
    tr = -atanf(slopeR) + vf * c->yaw_rate * 0.012f;
    tr = clampf(tr, -0.35f, 0.35f);
  } else {
    float hs = car_speed(c);
    tp = atan2f(c->v.y, hs > 1 ? hs : 1) * 0.6f;
    tr = c->roll * 0.98f;
  }
  c->pitch += (tp - c->pitch) * clampf(dt * 8, 0, 1);
  c->roll += (tr - c->roll) * clampf(dt * 6, 0, 1);
  c->susp += (0 - c->susp) * clampf(dt * 5, 0, 1);
  c->spin += vf / 0.5f * dt;
  if (c->spin > 1000) c->spin -= 2 * PI_F * 150;
  if (c->spin < -1000) c->spin += 2 * PI_F * 150;

  if (world_in_lava(c->p.x, c->p.y, c->p.z)) c->lava_t = 1.2f;
  else if (c->ground && c->surface > 0.5f && c->off < t->width * 0.5f && trk_row(t, c->row)->kind == ROW_ROAD) c->last_safe = c->row;
}

// two circles per truck (front and rear half), equal masses, a little bounce
void car_collide(Car *a, Car *b) {
  float dx = b->p.x - a->p.x, dz = b->p.z - a->p.z;
  if (dx * dx + dz * dz > 36 || fabsf(b->p.y - a->p.y) > 2.5f) return;
  const float R = 1.2f, O = 1.3f;
  for (int i = -1; i <= 1; i += 2)
    for (int j = -1; j <= 1; j += 2) {
      float ax = a->p.x + sinf(a->yaw) * O * i, az = a->p.z + cosf(a->yaw) * O * i;
      float bx = b->p.x + sinf(b->yaw) * O * j, bz = b->p.z + cosf(b->yaw) * O * j;
      float ex = bx - ax, ez = bz - az, d2 = ex * ex + ez * ez;
      if (d2 >= 4 * R * R || d2 < 1e-6f) continue;
      float d = sqrtf(d2), nx = ex / d, nz = ez / d, pen = 2 * R - d;
      a->p.x -= nx * pen * 0.5f; a->p.z -= nz * pen * 0.5f;
      b->p.x += nx * pen * 0.5f; b->p.z += nz * pen * 0.5f;
      float rel = (b->v.x - a->v.x) * nx + (b->v.z - a->v.z) * nz;
      if (rel < 0) {
        float imp = -rel * 0.65f;
        a->v.x -= nx * imp; a->v.z -= nz * imp;
        b->v.x += nx * imp; b->v.z += nz * imp;
        if (a->is_player || b->is_player) audio_event(SND_HIT);
      }
    }
}

// village buildings are solid boxes
void car_collide_buildings(Car *c) {
  for (int i = 0; i < W.nbuild; i++) {
    const Building *b = &W.b[i];
    float dx = c->p.x - b->x, dz = c->p.z - b->z;
    if (dx * dx + dz * dz > 400) continue;
    float cs = cosf(b->yaw), sn = sinf(b->yaw);
    // into the building's frame (x across its width, z along its depth)
    float lx = dx * cs - dz * sn, lz = dx * sn + dz * cs;
    float hx = b->w * 0.5f + 1.1f, hz = b->d * 0.5f + 1.1f;
    if (fabsf(lx) >= hx || fabsf(lz) >= hz) continue;
    float px = hx - fabsf(lx), pz = hz - fabsf(lz);
    float nlx = 0, nlz = 0;
    if (px < pz) { nlx = lx > 0 ? 1 : -1; lx += nlx * px; }
    else { nlz = lz > 0 ? 1 : -1; lz += nlz * pz; }
    // back to the world
    c->p.x = b->x + lx * cs + lz * sn;
    c->p.z = b->z - lx * sn + lz * cs;
    float nx = nlx * cs + nlz * sn, nz = -nlx * sn + nlz * cs;
    float vn = c->v.x * nx + c->v.z * nz;
    if (vn < 0) {
      c->v.x -= nx * vn * 1.3f; c->v.z -= nz * vn * 1.3f;
      if (c->is_player && vn < -4) audio_event(SND_HIT);
    }
  }
}
