#include <stdlib.h>
#include <string.h>
#include "world.h"

World W;
Track TRACKS[MAX_TRACKS];
int NTRACKS;

int world_load(void) {
  size_t size;
  const u8 *p = plat_world_data(&size);
  if (!p || size < 20 || memcmp(p, "GRW1", 4)) return 0;
  W.grid = rd16(p + 4);
  W.extent = rdf(p + 8);
  float hmin = rdf(p + 12), hmax = rdf(p + 16);
  W.half = W.extent / 2;
  W.res = W.extent / (W.grid - 1);
  int n = W.grid * W.grid;
  const u8 *q = p + 20;
  W.h = malloc(sizeof(float) * n);
  W.col = malloc(sizeof(u16) * n);
  float k = (hmax - hmin) / 65535.0f;
  for (int i = 0; i < n; i++) W.h[i] = hmin + rd16(q + i * 2) * k;
  q += n * 2;
  for (int i = 0; i < n; i++) W.col[i] = rd16(q + i * 2);
  q += n * 2;
  W.nrivers = rd16(q); q += 2;
  if (W.nrivers > 8) W.nrivers = 8;
  for (int r = 0; r < W.nrivers; r++) {
    River *R = &W.rivers[r];
    R->n = rd16(q); q += 2;
    R->x = malloc(sizeof(float) * R->n * 4);
    R->y = R->x + R->n; R->z = R->y + R->n; R->w = R->z + R->n;
    R->minx = R->minz = 1e9f; R->maxx = R->maxz = -1e9f;
    for (int i = 0; i < R->n; i++, q += 16) {
      R->x[i] = rdf(q); R->y[i] = rdf(q + 4); R->z[i] = rdf(q + 8); R->w[i] = rdf(q + 12);
      float m = R->w[i];
      if (R->x[i] - m < R->minx) R->minx = R->x[i] - m;
      if (R->x[i] + m > R->maxx) R->maxx = R->x[i] + m;
      if (R->z[i] - m < R->minz) R->minz = R->z[i] - m;
      if (R->z[i] + m > R->maxz) R->maxz = R->z[i] + m;
    }
  }
  for (int i = 0; i < 4; i++) W.lake[i] = rdf(q + i * 4);
  q += 16;
  for (int i = 0; i < 4; i++) W.crater[i] = rdf(q + i * 4);
  q += 16;
  W.nbuild = rd16(q); q += 2;
  W.b = malloc(sizeof(Building) * (W.nbuild ? W.nbuild : 1));
  for (int i = 0; i < W.nbuild; i++, q += 28) {
    Building *b = &W.b[i];
    b->x = rdf(q); b->z = rdf(q + 4); b->y = rdf(q + 8); b->yaw = rdf(q + 12); b->w = rdf(q + 16); b->d = rdf(q + 20);
    b->floors = q[24]; b->kind = q[25];
  }
  return 1;
}

float world_height(float x, float z) {
  float fx = (x + W.half) / W.res, fz = (z + W.half) / W.res;
  int ix = (int)floorf(fx), iz = (int)floorf(fz);
  if (ix < 0) ix = 0;
  if (iz < 0) iz = 0;
  if (ix > W.grid - 2) ix = W.grid - 2;
  if (iz > W.grid - 2) iz = W.grid - 2;
  float tx = clampf(fx - ix, 0, 1), tz = clampf(fz - iz, 0, 1);
  const float *h = W.h + iz * W.grid + ix;
  // split each cell into the same two triangles the renderer draws, so trucks sit on what is on screen
  if (tx + tz <= 1) return h[0] + (h[1] - h[0]) * tx + (h[W.grid] - h[0]) * tz;
  return h[W.grid + 1] + (h[W.grid] - h[W.grid + 1]) * (1 - tx) + (h[1] - h[W.grid + 1]) * (1 - tz);
}

u32 world_color(int ix, int iz) {
  if (ix < 0) ix = 0;
  if (iz < 0) iz = 0;
  if (ix >= W.grid) ix = W.grid - 1;
  if (iz >= W.grid) iz = W.grid - 1;
  u16 c = W.col[iz * W.grid + ix];
  u32 r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
  return RGBA((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2), 255);
}

// in a lava river (within most of its width and below its surface), the lava lake or the crater pool
int world_in_lava(float x, float y, float z) {
  for (int r = 0; r < W.nrivers; r++) {
    const River *R = &W.rivers[r];
    if (x < R->minx || x > R->maxx || z < R->minz || z > R->maxz) continue;
    for (int i = 0; i + 1 < R->n; i++) {
      float ax = R->x[i], az = R->z[i], bx = R->x[i + 1], bz = R->z[i + 1];
      float dx = bx - ax, dz = bz - az, L = dx * dx + dz * dz;
      float t = L > 0 ? clampf(((x - ax) * dx + (z - az) * dz) / L, 0, 1) : 0;
      float px = ax + dx * t - x, pz = az + dz * t - z;
      float w = lerpf(R->w[i], R->w[i + 1], t) * 0.4f;
      float ly = lerpf(R->y[i], R->y[i + 1], t);
      if (px * px + pz * pz < w * w && y < ly + 1.2f) return 1;
    }
  }
  const float *o[2] = {W.lake, W.crater};
  for (int k = 0; k < 2; k++) {
    float dx = x - o[k][0], dz = z - o[k][1];
    if (dx * dx + dz * dz < o[k][2] * o[k][2] * 0.85f && y < o[k][3] + 1.0f) return 1;
  }
  return 0;
}

// ------------------------------------------------------------------ tracks
int tracks_load(void) {
  size_t size;
  const u8 *p = plat_tracks_data(&size);
  if (!p || size < 6 || memcmp(p, "GRT1", 4)) return 0;
  NTRACKS = rd16(p + 4);
  if (NTRACKS > MAX_TRACKS) NTRACKS = MAX_TRACKS;
  const u8 *q = p + 6;
  for (int k = 0; k < NTRACKS; k++) {
    Track *t = &TRACKS[k];
    memset(t, 0, sizeof *t);
    memcpy(t->name, q, 24); t->name[23] = 0;
    memcpy(t->id, q + 24, 12); t->id[11] = 0;
    q += 36;
    t->closed = q[0]; t->laps = q[1];
    t->n = rd16(q + 2); t->start = rd16(q + 4); t->runout = rd16(q + 6);
    t->jump = (s16)rd16(q + 8); t->lip = (s16)rd16(q + 10); t->land = (s16)rd16(q + 12); t->td = (s16)rd16(q + 14);
    t->bridge0 = (s16)rd16(q + 16); t->bridge1 = (s16)rd16(q + 18);
    t->width = rdf(q + 20); t->leapV = rdf(q + 24); t->leapAngle = rdf(q + 28);
    q += 32;
    t->r = malloc(sizeof(Row) * t->n);
    for (int i = 0; i < t->n; i++, q += 24) {
      Row *r = &t->r[i];
      r->x = rdf(q); r->z = rdf(q + 4); r->yl = rdf(q + 8); r->yc = rdf(q + 12); r->yr = rdf(q + 16); r->kind = q[20];
    }
    // tangents and curvature, as game/src/track.js does
    t->tx = malloc(sizeof(float) * t->n * 3);
    t->tz = t->tx + t->n;
    t->curv = t->tz + t->n;
    for (int i = 0; i < t->n; i++) {
      const Row *a = trk_row(t, i - 2), *b = trk_row(t, i + 2);
      float dx = b->x - a->x, dz = b->z - a->z, L = sqrtf(dx * dx + dz * dz);
      if (L < 1e-4f) L = 1;
      t->tx[i] = dx / L; t->tz[i] = dz / L;
    }
    float *k1 = malloc(sizeof(float) * t->n);
    for (int i = 0; i < t->n; i++) {
      int j = trk_wrap(t, i + 1);
      k1[i] = wrap_angle(atan2f(t->tx[j], t->tz[j]) - atan2f(t->tx[i], t->tz[i]));
    }
    for (int i = 0; i < t->n; i++) {
      float s = 0;
      for (int j = -6; j <= 6; j++) s += k1[trk_wrap(t, i + j)];
      t->curv[i] = s / 13.0f;
    }
    free(k1);
    t->line = t->start + 20;
    t->finishRel = t->closed ? t->n : t->n - t->runout - t->line;
    t->length = t->closed ? (float)t->n : (float)t->finishRel;
    // a truck that drops into the jump's lava comes back just past the far side of the gap
    t->jumpLand = -1;
    if (t->jump >= 0) {
      int land = t->jump;
      for (int s = 0; s < 40 && trk_row(t, land)->kind != ROW_GAP; s++) land = trk_wrap(t, land + 1);
      while (trk_row(t, land)->kind == ROW_GAP) land = trk_wrap(t, land + 1);
      t->jumpLand = trk_wrap(t, land + 20);
    }
  }
  return 1;
}

int trk_wrap(const Track *t, int i) {
  if (t->closed) return ((i % t->n) + t->n) % t->n;
  return i < 0 ? 0 : i >= t->n ? t->n - 1 : i;
}

float trk_heading(const Track *t, int i) {
  i = trk_wrap(t, i);
  return atan2f(t->tx[i], t->tz[i]);
}

float trk_road_y(const Track *t, int i, float lat) {
  const Row *r = trk_row(t, i);
  float u = clampf(lat / (t->width * 0.5f), -1, 1);
  // lat < 0 runs towards the left edge sample, lat > 0 towards the right
  return u < 0 ? lerpf(r->yc, r->yl, -u) : lerpf(r->yc, r->yr, u);
}

int trk_nearest(const Track *t, float x, float z, int hint, float *lat, float *dist) {
  int best = hint < 0 ? 0 : hint;
  float bd = 1e30f;
  int full = hint < 0;
  int from = full ? 0 : -60, to = full ? t->n - 1 : 60;
  for (int k = from; k <= to; k++) {
    int i = full ? k : trk_wrap(t, hint + k);
    float dx = t->r[i].x - x, dz = t->r[i].z - z;
    float d = dx * dx + dz * dz;
    if (d < bd) { bd = d; best = i; }
  }
  if (lat) *lat = (x - t->r[best].x) * -t->tz[best] + (z - t->r[best].z) * t->tx[best];
  if (dist) *dist = sqrtf(bd);
  return best;
}

float trk_rel(const Track *t, int i) {
  if (!t->closed) return (float)(i - t->line);
  int r = i - t->line;
  if (r < -t->n / 2) r += t->n;
  if (r > t->n / 2) r -= t->n;
  return (float)r;
}

int trk_ahead(const Track *t, int a, int b) { return t->closed ? trk_wrap(t, b - a) : b - a; }

void trk_grid_slot(const Track *t, int k, float *x, float *z, float *yaw, int *row) {
  int r = k / 2, col = k % 2;
  int i = trk_wrap(t, t->line - 10 - r * 9);
  float lat = (col ? 1 : -1) * t->width * 0.22f + (r % 2 ? 0.6f : -0.6f);
  *x = t->r[i].x - t->tz[i] * lat;
  *z = t->r[i].z + t->tx[i] * lat;
  *yaw = trk_heading(t, i);
  *row = i;
}

float trk_turn_ahead(const Track *t, int i, int from, int to) {
  float acc = 0;
  for (int j = from; j < to; j += 2) acc += t->curv[trk_wrap(t, i + j)] * 2;
  return fabsf(acc);
}

float ground_height(const Track *t, int row, float lat, float x, float z, float *surface) {
  float terrain = world_height(x, z);
  // rows are about a metre apart: step to the pair of rows the point lies between and blend them
  int i = trk_wrap(t, row);
  float along = (x - t->r[i].x) * t->tx[i] + (z - t->r[i].z) * t->tz[i];
  int k = (int)floorf(along);
  if (k < -4) k = -4;
  if (k > 4) k = 4;
  int i0 = trk_wrap(t, i + k), i1 = trk_wrap(t, i + k + 1);
  float f = clampf(along - k, 0, 1);
  const Row *r0 = &t->r[i0], *r1 = &t->r[i1];
  const Row *r = f < 0.5f ? r0 : r1;
  float half = t->width * 0.5f;
  float a = fabsf(lat);
  if (r->kind == ROW_GAP || a > half + 2.5f) { if (surface) *surface = 0; return terrain; }
  if (r->kind == ROW_BRIDGE) {
    if (a > half + 0.4f) { if (surface) *surface = 0; return terrain; }
    if (surface) *surface = 1;
    return lerpf(r0->yc, r1->yc, f);
  }
  float road = lerpf(trk_road_y(t, i0, lat), trk_road_y(t, i1, lat), f);
  if (a <= half) { if (surface) *surface = 1; return road; }
  // the verge: blend from the road edge down (or up) to the ground over 2.5 m
  float u = (a - half) / 2.5f;
  if (surface) *surface = 1 - u;
  float y = lerpf(road, terrain, u);
  return y > terrain ? y : terrain;
}
