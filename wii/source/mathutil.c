#include "gr.h"

void mtx_identity(Mtx34 *o) {
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 4; j++) o->m[i][j] = i == j ? 1.0f : 0.0f;
}

void mtx_concat(const Mtx34 *a, const Mtx34 *b, Mtx34 *o) {
  Mtx34 r;
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) r.m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j];
    r.m[i][3] = a->m[i][0] * b->m[0][3] + a->m[i][1] * b->m[1][3] + a->m[i][2] * b->m[2][3] + a->m[i][3];
  }
  *o = r;
}

void mtx_lookat(Mtx34 *o, Vec3 eye, Vec3 target, Vec3 up) {
  Vec3 f = v3norm(v3sub(target, eye));
  Vec3 s = v3norm(v3cross(f, up));
  Vec3 u = v3cross(s, f);
  o->m[0][0] = s.x; o->m[0][1] = s.y; o->m[0][2] = s.z; o->m[0][3] = -v3dot(s, eye);
  o->m[1][0] = u.x; o->m[1][1] = u.y; o->m[1][2] = u.z; o->m[1][3] = -v3dot(u, eye);
  o->m[2][0] = -f.x; o->m[2][1] = -f.y; o->m[2][2] = -f.z; o->m[2][3] = v3dot(f, eye);
}

void mtx_pose(Mtx34 *o, Vec3 pos, float yaw, float pitch, float roll) {
  float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch), cr = cosf(roll), sr = sinf(roll);
  // R = Ry(yaw) * Rx(-pitch) * Rz(roll)
  Mtx34 Ry = {{{cy, 0, sy, 0}, {0, 1, 0, 0}, {-sy, 0, cy, 0}}};
  Mtx34 Rx = {{{1, 0, 0, 0}, {0, cp, sp, 0}, {0, -sp, cp, 0}}};
  Mtx34 Rz = {{{cr, -sr, 0, 0}, {sr, cr, 0, 0}, {0, 0, 1, 0}}};
  Mtx34 t;
  mtx_concat(&Ry, &Rx, &t);
  mtx_concat(&t, &Rz, o);
  o->m[0][3] = pos.x; o->m[1][3] = pos.y; o->m[2][3] = pos.z;
}

Vec3 mtx_apply(const Mtx34 *m, Vec3 v) {
  return v3(m->m[0][0] * v.x + m->m[0][1] * v.y + m->m[0][2] * v.z + m->m[0][3],
            m->m[1][0] * v.x + m->m[1][1] * v.y + m->m[1][2] * v.z + m->m[1][3],
            m->m[2][0] * v.x + m->m[2][1] * v.y + m->m[2][2] * v.z + m->m[2][3]);
}

Vec3 mtx_rotate(const Mtx34 *m, Vec3 v) {
  return v3(m->m[0][0] * v.x + m->m[0][1] * v.y + m->m[0][2] * v.z,
            m->m[1][0] * v.x + m->m[1][1] * v.y + m->m[1][2] * v.z,
            m->m[2][0] * v.x + m->m[2][1] * v.y + m->m[2][2] * v.z);
}

u32 rgb_scale(u32 c, float s) {
  int r = (int)(((c >> 24) & 255) * s), g = (int)(((c >> 16) & 255) * s), b = (int)(((c >> 8) & 255) * s);
  if (r > 255) r = 255;
  if (g > 255) g = 255;
  if (b > 255) b = 255;
  if (r < 0) r = 0;
  if (g < 0) g = 0;
  if (b < 0) b = 0;
  return RGBA(r, g, b, c & 255);
}

u32 rgb_mix(u32 a, u32 b, float t) {
  u32 o = 0;
  for (int sh = 0; sh < 32; sh += 8) {
    float x = (float)((a >> sh) & 255), y = (float)((b >> sh) & 255);
    o |= (u32)(x + (y - x) * t + 0.5f) << sh;
  }
  return o;
}
