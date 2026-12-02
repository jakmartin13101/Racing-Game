#include <stdlib.h>
#include <string.h>
#include "truck.h"

// Model space: origin on the ground under the middle of the truck, +y up, +z forward. The truck's left side is
// +x (its right-hand side is -x, see car.c). Every triangle carries its own outward normal, so the drawing
// code shades it against the sun and skips the ones facing away from the camera before they reach the GPU.
typedef struct { Vec3 v[3]; Vec3 n; u32 col; u8 emis; } Tri;
typedef struct { Tri *t; int n, cap; } Mesh;
typedef struct { Mesh lod[3]; } Model;

#define C_WHITE 0xEEEEEAFFu
#define C_DARK 0x1E1F21FFu
#define C_TYRE 0x141414FFu
#define C_TREAD 0x2A2A2AFFu
#define C_GREY 0x5A5D62FFu
#define C_GLASS 0x1B2532FFu
#define C_LAMP 0xFFF4DCFFu
#define C_TAIL 0xFF2A14FFu
#define C_RIM 0x9A9DA2FFu
#define C_RIMD 0x3A3C40FFu
#define C_BED 0x2B2A28FFu

static const float WX = 1.02f, WZF = 1.62f, WZR = -1.55f, WR = 0.5f, WW = 0.42f;

static void push(Mesh *m, Vec3 a, Vec3 b, Vec3 c, Vec3 n, u32 col, int emis) {
  if (m->n == m->cap) {
    m->cap = m->cap ? m->cap * 2 : 128;
    m->t = realloc(m->t, sizeof(Tri) * m->cap);
  }
  Tri *t = &m->t[m->n++];
  t->v[0] = a; t->v[1] = b; t->v[2] = c; t->n = n; t->col = col; t->emis = (u8)emis;
}

// a quad with a given outward normal
static void quad_n(Mesh *m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 n, u32 col, int emis) {
  push(m, a, b, c, n, col, emis);
  push(m, a, c, d, n, col, emis);
}

// a quad whose normal is worked out and turned to face away from `inside`
static void quad_c(Mesh *m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 inside, u32 col, int emis) {
  Vec3 n = v3norm(v3cross(v3sub(c, a), v3sub(d, b)));
  Vec3 mid = v3scale(v3add(v3add(a, b), v3add(c, d)), 0.25f);
  if (v3dot(n, v3sub(mid, inside)) < 0) n = v3scale(n, -1);
  quad_n(m, a, b, c, d, n, col, emis);
}

// eight corners: bottom (x-,z-) (x+,z-) (x+,z+) (x-,z+), then the top in the same order.
// faces: 0 bottom, 1 top, 2 front (+z), 3 back (-z), 4 left (+x), 5 right (-x); a colour of 0 leaves it out
static void hex(Mesh *m, const Vec3 p[8], const u32 col[6], int emis) {
  Vec3 c = v3(0, 0, 0);
  for (int i = 0; i < 8; i++) c = v3add(c, p[i]);
  c = v3scale(c, 1.0f / 8);
  static const int F[6][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {3, 2, 6, 7}, {0, 1, 5, 4}, {1, 2, 6, 5}, {0, 3, 7, 4}};
  for (int f = 0; f < 6; f++)
    if (col[f]) quad_c(m, p[F[f][0]], p[F[f][1]], p[F[f][2]], p[F[f][3]], c, col[f], emis);
}

static void box(Mesh *m, float x0, float x1, float y0, float y1, float z0, float z1, u32 col, int emis) {
  Vec3 p[8] = {v3(x0, y0, z0), v3(x1, y0, z0), v3(x1, y0, z1), v3(x0, y0, z1),
               v3(x0, y1, z0), v3(x1, y1, z0), v3(x1, y1, z1), v3(x0, y1, z1)};
  u32 c[6] = {0, col, col, col, col, col};
  hex(m, p, c, emis);
}

// a square tube from a to b (roll cage bars)
static void beam(Mesh *m, Vec3 a, Vec3 b, float t, u32 col) {
  Vec3 d = v3norm(v3sub(b, a));
  Vec3 u = fabsf(d.y) > 0.9f ? v3(1, 0, 0) : v3norm(v3cross(d, v3(0, 1, 0)));
  Vec3 w = v3norm(v3cross(u, d));
  u = v3scale(u, t); w = v3scale(w, t);
  Vec3 p[8] = {v3sub(v3sub(a, u), w), v3sub(v3add(a, u), w), v3sub(v3add(b, u), w), v3sub(v3sub(b, u), w),
               v3add(v3sub(a, u), w), v3add(v3add(a, u), w), v3add(v3add(b, u), w), v3add(v3sub(b, u), w)};
  u32 c[6] = {col, col, 0, 0, col, col};
  hex(m, p, c, 0);
}

// a flat polygon fan facing n, in the plane spanned by r and up
static void disc(Mesh *m, Vec3 o, Vec3 r, Vec3 up, Vec3 n, float rad, int seg, u32 col) {
  for (int i = 0; i < seg; i++) {
    float a0 = 2 * PI_F * i / seg, a1 = 2 * PI_F * (i + 1) / seg;
    Vec3 p0 = v3add(o, v3add(v3scale(r, cosf(a0) * rad), v3scale(up, sinf(a0) * rad)));
    Vec3 p1 = v3add(o, v3add(v3scale(r, cosf(a1) * rad), v3scale(up, sinf(a1) * rad)));
    push(m, o, p0, p1, n, col, 0);
  }
}

// race number in seven-segment digits on a door: o is the centre, r runs along the text as seen from outside
static void number(Mesh *m, Vec3 o, Vec3 r, Vec3 n, int num) {
  static const u8 SEG[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};  // gfedcba
  Vec3 up = v3(0, 1, 0);
  disc(m, o, r, up, n, 0.29f, 12, C_WHITE);
  int digits[2], nd = 0;
  if (num >= 10) digits[nd++] = (num / 10) % 10;
  digits[nd++] = num % 10;
  const float w = 0.13f, h = 0.24f, th = 0.04f, gap = 0.06f;
  float total = nd * w + (nd - 1) * gap;
  Vec3 base = v3add(o, v3scale(n, 0.006f));
  for (int k = 0; k < nd; k++) {
    float x0 = -total / 2 + k * (w + gap);
    // segment rectangles in (along, up) units
    float S[7][4] = {
      {x0, h / 2 - th, x0 + w, h / 2},             // a
      {x0 + w - th, 0, x0 + w, h / 2},             // b
      {x0 + w - th, -h / 2, x0 + w, 0},            // c
      {x0, -h / 2, x0 + w, -h / 2 + th},           // d
      {x0, -h / 2, x0 + th, 0},                    // e
      {x0, 0, x0 + th, h / 2},                     // f
      {x0, -th / 2, x0 + w, th / 2},               // g
    };
    for (int s = 0; s < 7; s++) {
      if (!(SEG[digits[k]] >> s & 1)) continue;
      Vec3 a = v3add(base, v3add(v3scale(r, S[s][0]), v3scale(up, S[s][1])));
      Vec3 b = v3add(base, v3add(v3scale(r, S[s][2]), v3scale(up, S[s][1])));
      Vec3 c = v3add(base, v3add(v3scale(r, S[s][2]), v3scale(up, S[s][3])));
      Vec3 d = v3add(base, v3add(v3scale(r, S[s][0]), v3scale(up, S[s][3])));
      quad_n(m, a, b, c, d, n, C_DARK, 0);
    }
  }
}

static int is_light(u32 rgb) {
  int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
  return r * 3 + g * 6 + b > 1600;
}

// the cab, bonnet and bed shells shared by the two closer levels of detail
static void shell(Mesh *m, u32 P, u32 S, int lod) {
  // bonnet: slopes down to the nose
  Vec3 hood[8] = {v3(-0.95f, 0.8f, 0.85f), v3(0.95f, 0.8f, 0.85f), v3(0.95f, 0.8f, 2.45f), v3(-0.95f, 0.8f, 2.45f),
                  v3(-0.92f, 1.38f, 0.85f), v3(0.92f, 1.38f, 0.85f), v3(0.9f, 1.2f, 2.45f), v3(-0.9f, 1.2f, 2.45f)};
  u32 hc[6] = {0, P, P, 0, P, P};
  hex(m, hood, hc, 0);
  // cab: doors below, the glasshouse above with a raked windscreen and the roof in paint
  box(m, -0.97f, 0.97f, 0.8f, 1.4f, -0.55f, 0.85f, P, 0);
  Vec3 gh[8] = {v3(-0.92f, 1.4f, -0.5f), v3(0.92f, 1.4f, -0.5f), v3(0.92f, 1.4f, 0.85f), v3(-0.92f, 1.4f, 0.85f),
                v3(-0.8f, 2.0f, -0.45f), v3(0.8f, 2.0f, -0.45f), v3(0.8f, 2.0f, 0.28f), v3(-0.8f, 2.0f, 0.28f)};
  u32 gc[6] = {0, P, C_GLASS, C_GLASS, C_GLASS, C_GLASS};
  hex(m, gh, gc, 0);
  // light bar on the roof: dark housing, six lamps
  box(m, -0.86f, 0.86f, 2.0f, 2.13f, 0.12f, 0.3f, C_DARK, 0);
  int lamps = lod == 0 ? 6 : 1;
  for (int i = 0; i < lamps; i++) {
    float x0 = lod == 0 ? -0.8f + i * 0.27f : -0.8f, x1 = lod == 0 ? x0 + 0.2f : 0.8f;
    quad_n(m, v3(x0, 2.02f, 0.305f), v3(x1, 2.02f, 0.305f), v3(x1, 2.11f, 0.305f), v3(x0, 2.11f, 0.305f), v3(0, 0, 1), C_LAMP, 1);
  }
  // bed: walls and tailgate in paint, a dark floor
  box(m, 0.88f, 0.97f, 0.8f, 1.38f, -2.42f, -0.55f, P, 0);
  box(m, -0.97f, -0.88f, 0.8f, 1.38f, -2.42f, -0.55f, P, 0);
  box(m, -0.88f, 0.88f, 0.8f, 1.38f, -2.45f, -2.33f, P, 0);
  box(m, -0.88f, 0.88f, 0.8f, 1.0f, -2.33f, -0.55f, C_BED, 0);
  // chassis rails and the dark underside
  box(m, -0.8f, 0.8f, 0.55f, 0.8f, -2.3f, 2.3f, C_DARK, 0);
  // fender flares over the wheels
  for (int s = -1; s <= 1; s += 2)
    for (int a = 0; a < 2; a++) {
      float z = a ? WZF : WZR;
      Vec3 fl[8] = {v3(s * 0.94f, 0.95f, z - 0.62f), v3(s * 1.2f, 0.95f, z - 0.62f), v3(s * 1.2f, 0.95f, z + 0.62f), v3(s * 0.94f, 0.95f, z + 0.62f),
                    v3(s * 0.94f, 1.12f, z - 0.5f), v3(s * 1.16f, 1.12f, z - 0.5f), v3(s * 1.16f, 1.12f, z + 0.5f), v3(s * 0.94f, 1.12f, z + 0.5f)};
      u32 fc[6] = {C_DARK, C_DARK, C_DARK, C_DARK, C_DARK, C_DARK};
      hex(m, fl, fc, 0);
    }
  // racing stripes: two over the bonnet and roof, one down each side
  for (int s = -1; s <= 1; s += 2) {
    float xa = s * 0.12f, xb = s * 0.3f;
    // bonnet top runs from (y 1.38, z 0.85) to (y 1.2, z 2.45)
    Vec3 hn = v3norm(v3(0, 1.6f, 0.18f));
    Vec3 o = v3scale(hn, 0.012f);
    quad_n(m, v3add(v3(xa, 1.38f, 0.85f), o), v3add(v3(xb, 1.38f, 0.85f), o), v3add(v3(xb, 1.2f, 2.45f), o), v3add(v3(xa, 1.2f, 2.45f), o), hn, S, 0);
    quad_n(m, v3(xa, 2.012f, -0.45f), v3(xb, 2.012f, -0.45f), v3(xb, 2.012f, 0.12f), v3(xa, 2.012f, 0.12f), v3(0, 1, 0), S, 0);
    float x = s * 0.985f;
    Vec3 n = v3(s, 0, 0);
    quad_n(m, v3(x, 1.06f, -2.42f), v3(x, 1.06f, 2.42f), v3(x, 1.17f, 2.42f), v3(x, 1.17f, -2.42f), n, S, 0);
  }
  // nose: grille, headlamps and nudge bar; tail lamps
  quad_n(m, v3(-0.52f, 0.86f, 2.46f), v3(0.52f, 0.86f, 2.46f), v3(0.52f, 1.12f, 2.46f), v3(-0.52f, 1.12f, 2.46f), v3(0, 0, 1), C_DARK, 0);
  for (int s = -1; s <= 1; s += 2) {
    float x0 = s * 0.6f, x1 = s * 0.86f;
    quad_n(m, v3(x0, 0.95f, 2.465f), v3(x1, 0.95f, 2.465f), v3(x1, 1.1f, 2.465f), v3(x0, 1.1f, 2.465f), v3(0, 0, 1), C_LAMP, 1);
    quad_n(m, v3(x0, 1.05f, -2.46f), v3(x1, 1.05f, -2.46f), v3(x1, 1.26f, -2.46f), v3(x0, 1.26f, -2.46f), v3(0, 0, -1), C_TAIL, 1);
  }
  box(m, -0.92f, 0.92f, 0.58f, 0.76f, 2.45f, 2.62f, C_GREY, 0);
}

static void build_lod0(Mesh *m, u32 P, u32 S, int num) {
  shell(m, P, S, 0);
  // nudge bar uprights
  for (int s = -1; s <= 1; s += 2) beam(m, v3(s * 0.55f, 0.7f, 2.58f), v3(s * 0.5f, 1.15f, 2.55f), 0.035f, C_GREY);
  beam(m, v3(-0.5f, 1.15f, 2.55f), v3(0.5f, 1.15f, 2.55f), 0.035f, C_GREY);
  // roll cage in the bed: hoop behind the cab and two back stays
  for (int s = -1; s <= 1; s += 2) {
    beam(m, v3(s * 0.78f, 1.0f, -0.62f), v3(s * 0.72f, 1.98f, -0.6f), 0.04f, C_DARK);
    beam(m, v3(s * 0.72f, 1.98f, -0.6f), v3(s * 0.8f, 1.38f, -2.3f), 0.04f, C_DARK);
  }
  beam(m, v3(-0.72f, 1.98f, -0.6f), v3(0.72f, 1.98f, -0.6f), 0.04f, C_DARK);
  // spare tyre lying in the bed
  {
    Vec3 o = v3(0, 1.2f, -1.55f);
    for (int i = 0; i < 8; i++) {
      float a0 = 2 * PI_F * i / 8, a1 = 2 * PI_F * (i + 1) / 8;
      Vec3 p0 = v3(cosf(a0) * 0.42f, 0, sinf(a0) * 0.42f), p1 = v3(cosf(a1) * 0.42f, 0, sinf(a1) * 0.42f);
      Vec3 lo0 = v3add(o, v3add(p0, v3(0, -0.2f, 0))), lo1 = v3add(o, v3add(p1, v3(0, -0.2f, 0)));
      Vec3 hi0 = v3add(o, p0), hi1 = v3add(o, p1);
      quad_c(m, lo0, lo1, hi1, hi0, v3add(o, v3(0, -0.1f, 0)), C_TYRE, 0);
      push(m, o, hi1, hi0, v3(0, 1, 0), i & 1 ? C_TYRE : C_RIMD, 0);
    }
  }
  // race number on both doors, readable from outside
  number(m, v3(0.982f, 1.12f, 0.15f), v3(0, 0, -1), v3(1, 0, 0), num);
  number(m, v3(-0.982f, 1.12f, 0.15f), v3(0, 0, 1), v3(-1, 0, 0), num);
}

static void build_lod2(Mesh *m, u32 P, u32 S) {
  box(m, -0.97f, 0.97f, 0.6f, 1.38f, -2.45f, 2.45f, P, 0);
  Vec3 gh[8] = {v3(-0.9f, 1.38f, -0.5f), v3(0.9f, 1.38f, -0.5f), v3(0.9f, 1.38f, 0.85f), v3(-0.9f, 1.38f, 0.85f),
                v3(-0.8f, 2.0f, -0.45f), v3(0.8f, 2.0f, -0.45f), v3(0.8f, 2.0f, 0.28f), v3(-0.8f, 2.0f, 0.28f)};
  u32 gc[6] = {0, P, C_GLASS, C_GLASS, C_GLASS, C_GLASS};
  hex(m, gh, gc, 0);
  box(m, -0.86f, 0.86f, 2.0f, 2.13f, 0.12f, 0.3f, C_LAMP, 1);
  quad_n(m, v3(-0.3f, 1.39f, 0.85f), v3(0.3f, 1.39f, 0.85f), v3(0.3f, 1.39f, 2.45f), v3(-0.3f, 1.39f, 2.45f), v3(0, 1, 0), S, 0);
  for (int s = -1; s <= 1; s += 2) {
    float x = s * 0.985f;
    quad_n(m, v3(x, 1.0f, -2.42f), v3(x, 1.0f, 2.42f), v3(x, 1.15f, 2.42f), v3(x, 1.15f, -2.42f), v3(s, 0, 0), S, 0);
  }
}

void *truck_build(u32 paint_rgb, int num) {
  Model *md = calloc(1, sizeof(Model));
  u32 P = paint_rgb << 8 | 255;
  u32 S = is_light(paint_rgb) ? 0x202022FFu : C_WHITE;
  build_lod0(&md->lod[0], P, S, num);
  shell(&md->lod[1], P, S, 1);
  build_lod2(&md->lod[2], P, S);
  return md;
}

void truck_free(void *model) {
  Model *md = model;
  if (!md) return;
  for (int i = 0; i < 3; i++) free(md->lod[i].t);
  free(md);
}

int truck_triangles(const void *model, int lod) { return ((const Model *)model)->lod[lod].n; }

// unit wheels, axle along x, outer face at +x
static Mesh WHEEL[3];
static void build_wheels(void) {
  const int SEG[3] = {12, 8, 4};
  for (int l = 0; l < 3; l++) {
    Mesh *m = &WHEEL[l];
    int seg = SEG[l];
    float x0 = -WW / 2, x1 = WW / 2;
    for (int i = 0; i < seg; i++) {
      float a0 = 2 * PI_F * i / seg, a1 = 2 * PI_F * (i + 1) / seg;
      float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
      Vec3 n = v3(0, (s0 + s1) * 0.5f, (c0 + c1) * 0.5f);
      // knobbly tread: alternating shades so the wheels are seen to turn
      quad_n(m, v3(x0, s0 * WR, c0 * WR), v3(x1, s0 * WR, c0 * WR), v3(x1, s1 * WR, c1 * WR), v3(x0, s1 * WR, c1 * WR), v3norm(n),
             i & 1 ? C_TREAD : C_TYRE, 0);
      if (l < 2) {
        // outer face: black sidewall ring round a five-spoke rim
        float ri = 0.3f;
        quad_n(m, v3(x1, s0 * WR, c0 * WR), v3(x1, s1 * WR, c1 * WR), v3(x1, s1 * ri, c1 * ri), v3(x1, s0 * ri, c0 * ri), v3(1, 0, 0), C_TYRE, 0);
        push(m, v3(x1 + 0.01f, 0, 0), v3(x1, s0 * ri, c0 * ri), v3(x1, s1 * ri, c1 * ri), v3(1, 0, 0), (i * 5 / seg) & 1 ? C_RIMD : C_RIM, 0);
      } else {
        push(m, v3(x1, 0, 0), v3(x1, s0 * WR, c0 * WR), v3(x1, s1 * WR, c1 * WR), v3(1, 0, 0), C_RIMD, 0);
      }
      push(m, v3(x0, 0, 0), v3(x0, s0 * WR, c0 * WR), v3(x0, s1 * WR, c1 * WR), v3(-1, 0, 0), C_TYRE, 0);
    }
  }
}

#define MAXV 4096
static struct { Vec3 p; u32 c; } VB[MAXV];
static int nv;

static const float SUN[3] = {-0.4537f, 0.7864f, 0.4335f};

static void emit(const Tri *t, const Mtx34 *M, Vec3 eye) {
  if (nv + 3 > MAXV) return;
  Vec3 a = mtx_apply(M, t->v[0]);
  Vec3 n = mtx_rotate(M, t->n);
  if (v3dot(n, v3sub(eye, a)) <= 0) return;  // facing away
  u32 col = t->col;
  if (!t->emis) {
    float d = n.x * SUN[0] + n.y * SUN[1] + n.z * SUN[2];
    col = rgb_scale(col, 0.42f + 0.68f * (d > 0 ? d : 0) + 0.08f * n.y);
  }
  VB[nv].p = a; VB[nv++].c = col;
  VB[nv].p = mtx_apply(M, t->v[1]); VB[nv++].c = col;
  VB[nv].p = mtx_apply(M, t->v[2]); VB[nv++].c = col;
}

void truck_draw(const void *model, const Car *c, const Mtx34 *view, Vec3 eye) {
  const Model *md = model;
  if (!WHEEL[0].n) build_wheels();
  float dx = c->p.x - eye.x, dy = c->p.y - eye.y, dz = c->p.z - eye.z;
  float dist = sqrtf(dx * dx + dy * dy + dz * dz);
  int lod = dist < 55 ? 0 : dist < 180 ? 1 : 2;
  Mtx34 M;
  mtx_pose(&M, v3(c->p.x, c->p.y + c->susp * 0.6f, c->p.z), c->yaw, c->pitch, c->roll);
  nv = 0;
  const Mesh *m = &md->lod[lod];
  for (int i = 0; i < m->n; i++) emit(&m->t[i], &M, eye);
  // wheels: roll, steer (front), and sit at the corners
  const Mesh *wm = &WHEEL[lod];
  for (int w = 0; w < 4; w++) {
    int left = w & 1, front = w < 2;
    float sx = left ? 1.0f : -1.0f;
    float sp = c->spin, cs = cosf(sp), sn = sinf(sp);
    float st = front ? -c->wheel_steer : 0, cst = cosf(st), snt = sinf(st);
    // wheel -> truck: mirror for the right side, spin about x, steer about y, move to the corner
    Mtx34 W;
    float X[3][3] = {{sx, 0, 0}, {0, cs, -sn}, {0, sn, cs}};
    float Y[3][3] = {{cst, 0, snt}, {0, 1, 0}, {-snt, 0, cst}};
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++) W.m[i][j] = Y[i][0] * X[0][j] + Y[i][1] * X[1][j] + Y[i][2] * X[2][j];
    W.m[0][3] = sx * WX; W.m[1][3] = WR - c->susp * 0.6f; W.m[2][3] = front ? WZF : WZR;
    Mtx34 T;
    mtx_concat(&M, &W, &T);
    for (int i = 0; i < wm->n; i++) {
      // the mirror for the right side is in W, so normals come out facing the right way too
      emit(&wm->t[i], &T, eye);
    }
  }
  gfx_modelview(view);
  gfx_texture(TEX_NONE);
  gfx_begin(GFX_TRIS, nv);
  for (int i = 0; i < nv; i++) gfx_vtx(VB[i].p.x, VB[i].p.y, VB[i].p.z, VB[i].c, 0, 0);
  gfx_end();
}
