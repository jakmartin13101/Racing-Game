#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "render.h"
#include "truck.h"
#include "font.h"

#define TILE 16          // ground tile: 16 x 16 cells of 6 m
#define FAR_STEP 8       // coarse whole-map mesh: one vertex every 8 samples (48 m)
#define FAR_CH 8         // far mesh chunks per side
#define ROAD_CH 64       // racing-line rows per road display list
#define ROAD_STEP 4      // rows per road segment

static const u32 HAZE = 0xC4CED4FFu;
static const u32 SKY_TOP = 0x4F86C6FFu;
static const float SUN[3] = {-0.4537f, 0.7864f, 0.4335f};

typedef struct { GfxList *l[3]; int last[3]; } TileSlot;
static TileSlot *tiles;
static int NT;
static int frame_no, tiles_drawn, tris_drawn;

typedef struct { GfxList *l; float cx, cz, r; } Chunk;
static Chunk *chunks;
static int nchunks;
static const Track *cur;
static GfxList *far_mesh[FAR_CH][FAR_CH];
static float far_cx[FAR_CH][FAR_CH], far_cz[FAR_CH][FAR_CH];

// ------------------------------------------------------------------ procedural textures (8-bit intensity)
static u32 rs = 12345;
static int rnd255(void) { rs = rs * 1103515245u + 12345u; return (rs >> 16) & 255; }

static void value_noise(u8 *out, int n, int cells, int lo, int hi, int speck) {
  u8 grid[32 * 32];
  for (int i = 0; i < cells * cells; i++) grid[i] = (u8)rnd255();
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++) {
      float fx = (float)x * cells / n, fy = (float)y * cells / n;
      int ix = (int)fx, iy = (int)fy;
      float tx = fx - ix, ty = fy - iy;
      tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
      int x1 = (ix + 1) % cells, y1 = (iy + 1) % cells;
      float a = grid[iy * cells + ix] + (grid[iy * cells + x1] - grid[iy * cells + ix]) * tx;
      float b = grid[y1 * cells + ix] + (grid[y1 * cells + x1] - grid[y1 * cells + ix]) * tx;
      float v = (a + (b - a) * ty) / 255.0f;
      int s = speck ? (rnd255() - 128) * speck / 128 : 0;
      int o = lo + (int)(v * (hi - lo)) + s;
      out[y * n + x] = (u8)(o < 0 ? 0 : o > 255 ? 255 : o);
    }
}

static void make_textures(void) {
  static u8 t[64 * 64];
  // ground: soft blotches and grit, centred about 87% grey so the baked colours stay right
  value_noise(t, 64, 8, 190, 250, 22);
  gfx_make_texture(TEX_GROUND, 64, 64, t);
  // road: gravel speckle on a fairly even base
  value_noise(t, 64, 16, 200, 245, 30);
  gfx_make_texture(TEX_ROAD, 64, 64, t);
  // lava: big bright cells with darker crust between
  value_noise(t, 64, 4, 70, 255, 10);
  for (int i = 0; i < 64 * 64; i++) { int v = t[i]; v = v * v / 255; t[i] = (u8)(80 + v * 175 / 255); }
  gfx_make_texture(TEX_LAVA, 64, 64, t);
}

// ------------------------------------------------------------------ ground tiles
static void ground_vertex(int ix, int iz, float boost, float drop) {
  if (ix >= W.grid) ix = W.grid - 1;
  if (iz >= W.grid) iz = W.grid - 1;
  float x = -W.half + ix * W.res, z = -W.half + iz * W.res;
  u32 c = world_color(ix, iz);
  if (boost != 1) c = rgb_scale(c, boost);
  gfx_vtx(x, W.h[iz * W.grid + ix] - drop, z, c, x * 0.125f, z * 0.125f);
}

static GfxList *build_tile(int tx, int tz, int lod) {
  int step = 1 << lod, cells = TILE / step, x0 = tx * TILE, z0 = tz * TILE;
  int nv = cells * (cells + 1) * 2 + 4 * (cells + 1) * 2;
  float boost = lod == 0 ? 1.15f : 1.0f;
  gfx_list_begin(nv);
  for (int r = 0; r < cells; r++) {
    gfx_begin(GFX_STRIP, (cells + 1) * 2);
    for (int c = 0; c <= cells; c++) {
      ground_vertex(x0 + c * step, z0 + r * step, boost, 0);
      ground_vertex(x0 + c * step, z0 + (r + 1) * step, boost, 0);
    }
    gfx_end();
  }
  // skirts hanging down from the edges hide the cracks between tiles of different detail
  for (int e = 0; e < 4; e++) {
    gfx_begin(GFX_STRIP, (cells + 1) * 2);
    for (int c = 0; c <= cells; c++) {
      int ix = e < 2 ? x0 + c * step : x0 + (e == 2 ? 0 : TILE);
      int iz = e < 2 ? z0 + (e == 0 ? 0 : TILE) : z0 + c * step;
      ground_vertex(ix, iz, boost, 0);
      ground_vertex(ix, iz, boost, 10);
    }
    gfx_end();
  }
  return gfx_list_end();
}

// the whole map at 48 m: each vertex takes the lowest ground around it, so it always lies under the near tiles
static void build_far(void) {
  int G = W.grid, n = (G - 1) / FAR_STEP, per = n / FAR_CH;
  for (int cz = 0; cz < FAR_CH; cz++)
    for (int cx = 0; cx < FAR_CH; cx++) {
      gfx_list_begin(per * (per + 1) * 2);
      for (int r = 0; r < per; r++) {
        gfx_begin(GFX_STRIP, (per + 1) * 2);
        for (int c = 0; c <= per; c++)
          for (int k = 0; k < 2; k++) {
            int ix = (cx * per + c) * FAR_STEP, iz = (cz * per + r + k) * FAR_STEP;
            float lo = 1e9f;
            for (int dz = -FAR_STEP / 2; dz <= FAR_STEP / 2; dz += 2)
              for (int dx = -FAR_STEP / 2; dx <= FAR_STEP / 2; dx += 2) {
                int sx = ix + dx, sz = iz + dz;
                if (sx < 0 || sz < 0 || sx >= G || sz >= G) continue;
                float h = W.h[sz * G + sx];
                if (h < lo) lo = h;
              }
            float x = -W.half + ix * W.res, z = -W.half + iz * W.res;
            gfx_vtx(x, lo - 1.5f, z, world_color(ix, iz), 0, 0);
          }
        gfx_end();
      }
      far_mesh[cz][cx] = gfx_list_end();
      far_cx[cz][cx] = -W.half + (cx + 0.5f) * per * FAR_STEP * W.res;
      far_cz[cz][cx] = -W.half + (cz + 0.5f) * per * FAR_STEP * W.res;
    }
}

void render_init(void) {
  make_textures();
  NT = (W.grid - 1) / TILE;
  tiles = calloc(NT * NT, sizeof(TileSlot));
  build_far();
}

// ------------------------------------------------------------------ road
static float road_lat[10];
static const int road_lane_col[9] = {0, 1, 2, 3, 2, 3, 2, 1, 0};  // shoulder, edge, road, rut, road, rut, road, edge, shoulder

static int road_segment(const Track *t, int i, int j, int emit) {
  const Row *a = trk_row(t, i), *b = trk_row(t, j);
  if (a->kind == ROW_GAP || b->kind == ROW_GAP) return 0;
  int bridge = a->kind == ROW_BRIDGE || b->kind == ROW_BRIDGE;
  int lanes0 = bridge ? 1 : 0, lanes1 = bridge ? 8 : 9;
  int n = (lanes1 - lanes0) * 4 + (bridge ? 3 * 4 * 2 : 0);
  if (!emit) return n;
  float h = t->width * 0.5f;
  int curvy = fabsf(t->curv[trk_wrap(t, i)]) > 0.011f;
  int ia = trk_wrap(t, i), ib = trk_wrap(t, j);
  float var = 0.94f + 0.06f * ((ia * 2654435761u >> 24) & 255) / 255.0f;
  u32 col[4] = {0x6B5D4DFFu, curvy ? ((ia / 4) & 1 ? 0xB52C1EFFu : 0xE2DED6FFu) : 0xD8D3C9FFu, rgb_scale(0x837568FFu, var), rgb_scale(0x6C6056FFu, var)};
  for (int l = lanes0; l < lanes1; l++) {
    float la = road_lat[l], lb = road_lat[l + 1];
    float P[4][3];
    const Row *rr[2] = {a, b};
    int idx[2] = {ia, ib};
    for (int k = 0; k < 2; k++) {
      for (int s = 0; s < 2; s++) {
        float lat = s ? lb : la;
        float x = rr[k]->x - t->tz[idx[k]] * lat, z = rr[k]->z + t->tx[idx[k]] * lat;
        float y;
        if (bridge) y = rr[k]->yc + 0.02f;
        else if (fabsf(lat) <= h + 0.01f) y = trk_road_y(t, idx[k], lat);
        else y = world_height(x, z) + 0.08f;
        int o = k * 2 + (k ? 1 - s : s);
        P[o][0] = x; P[o][1] = y; P[o][2] = z;
      }
    }
    u32 c = col[road_lane_col[l]];
    for (int v = 0; v < 4; v++) {
      int k = v < 2 ? 0 : 1;
      float lat = (v == 0 || v == 3) ? la : lb;
      gfx_vtx(P[v][0], P[v][1], P[v][2], c, lat * 0.25f, (k ? j : i) * 0.25f);
    }
  }
  if (bridge) {
    // concrete parapets on both edges, and the deck's edge face
    for (int s = -1; s <= 1; s += 2) {
      float lat = s * (h + 0.1f);
      float ax = a->x - t->tz[ia] * lat, az = a->z + t->tx[ia] * lat;
      float bx = b->x - t->tz[ib] * lat, bz = b->z + t->tx[ib] * lat;
      float ya = a->yc, yb = b->yc;
      u32 c1 = 0x9C9890FFu, c2 = 0x7E7A73FFu, c3 = 0x5F5C57FFu;
      gfx_vtx(ax, ya, az, c1, 0, 0); gfx_vtx(bx, yb, bz, c1, 0, 0); gfx_vtx(bx, yb + 0.9f, bz, c1, 0, 0); gfx_vtx(ax, ya + 0.9f, az, c1, 0, 0);
      float ox = -t->tz[ia] * s * 0.35f, oz = t->tx[ia] * s * 0.35f;
      gfx_vtx(ax, ya + 0.9f, az, c2, 0, 0); gfx_vtx(bx, yb + 0.9f, bz, c2, 0, 0); gfx_vtx(bx + ox, yb + 0.9f, bz + oz, c2, 0, 0); gfx_vtx(ax + ox, ya + 0.9f, az + oz, c2, 0, 0);
      gfx_vtx(ax + ox, ya + 0.9f, az + oz, c3, 0, 0); gfx_vtx(bx + ox, yb + 0.9f, bz + oz, c3, 0, 0); gfx_vtx(bx + ox, yb - 1.2f, bz + oz, c3, 0, 0); gfx_vtx(ax + ox, ya - 1.2f, az + oz, c3, 0, 0);
    }
  }
  return n;
}

void render_set_track(const Track *t) {
  for (int i = 0; i < nchunks; i++) gfx_list_free(chunks[i].l);
  free(chunks);
  cur = t;
  float h = t->width * 0.5f;
  float L[10] = {-h - 1.8f, -h, -h + 0.35f, -0.55f * h, -0.25f * h, 0.25f * h, 0.55f * h, h - 0.35f, h, h + 1.8f};
  memcpy(road_lat, L, sizeof L);
  int last = t->closed ? t->n : t->n - 1;
  nchunks = (last + ROAD_CH - 1) / ROAD_CH;
  chunks = calloc(nchunks, sizeof(Chunk));
  for (int c = 0; c < nchunks; c++) {
    int i0 = c * ROAD_CH, i1 = i0 + ROAD_CH;
    if (i1 > last) i1 = last;
    int nv = 0;
    for (int i = i0; i < i1; i += ROAD_STEP) nv += road_segment(t, i, i + ROAD_STEP > i1 ? i1 : i + ROAD_STEP, 0);
    float minx = 1e9f, maxx = -1e9f, minz = 1e9f, maxz = -1e9f;
    for (int i = i0; i <= i1; i++) {
      const Row *r = trk_row(t, i);
      if (r->x < minx) minx = r->x;
      if (r->x > maxx) maxx = r->x;
      if (r->z < minz) minz = r->z;
      if (r->z > maxz) maxz = r->z;
    }
    chunks[c].cx = (minx + maxx) / 2;
    chunks[c].cz = (minz + maxz) / 2;
    chunks[c].r = sqrtf((maxx - minx) * (maxx - minx) + (maxz - minz) * (maxz - minz)) / 2 + h + 2;
    if (!nv) continue;
    gfx_list_begin(nv);
    gfx_begin(GFX_QUADS, nv);
    for (int i = i0; i < i1; i += ROAD_STEP) road_segment(t, i, i + ROAD_STEP > i1 ? i1 : i + ROAD_STEP, 1);
    gfx_end();
    chunks[c].l = gfx_list_end();
  }
}

// ------------------------------------------------------------------ visibility
static Vec3 ceye;
static float cfx, cfz, ctan;
static int visible(float x, float z, float r) {
  float dx = x - ceye.x, dz = z - ceye.z;
  float along = dx * cfx + dz * cfz;
  if (along < -r) return 0;
  float side = fabsf(dx * -cfz + dz * cfx);
  return side <= (along > 0 ? along : 0) * ctan + r * 1.42f;
}

// ------------------------------------------------------------------ set pieces drawn each frame
static void draw_lava(float time) {
  gfx_texture(TEX_LAVA);
  float flow = time * 0.07f;
  for (int r = 0; r < W.nrivers; r++) {
    const River *R = &W.rivers[r];
    int nq = 0;
    for (int i = 0; i + 1 < R->n; i++)
      if (visible(R->x[i], R->z[i], R->w[i] + 12)) nq += 2;
    if (!nq) continue;
    gfx_begin(GFX_QUADS, nq * 4);
    float along = 0;
    for (int i = 0; i + 1 < R->n; i++) {
      float dx = R->x[i + 1] - R->x[i], dz = R->z[i + 1] - R->z[i], L = sqrtf(dx * dx + dz * dz);
      float seg = L;
      if (!visible(R->x[i], R->z[i], R->w[i] + 12)) { along += seg; continue; }
      if (L < 1e-3f) L = 1;
      int p = i > 0 ? i - 1 : i, q = i + 2 < R->n ? i + 2 : i + 1;
      float n0x = -(R->z[i + 1] - R->z[p]), n0z = R->x[i + 1] - R->x[p], n1x = -(R->z[q] - R->z[i]), n1z = R->x[q] - R->x[i];
      float l0 = sqrtf(n0x * n0x + n0z * n0z), l1 = sqrtf(n1x * n1x + n1z * n1z);
      n0x /= l0; n0z /= l0; n1x /= l1; n1z /= l1;
      float w0 = R->w[i] * 0.5f, w1 = R->w[i + 1] * 0.5f;
      float t0 = along / 9 - flow, t1 = (along + seg) / 9 - flow;
      u32 edge = 0xC0300AFFu, mid = 0xFFB040FFu;
      for (int s = -1; s <= 1; s += 2) {
        gfx_vtx(R->x[i], R->y[i] + 0.15f, R->z[i], mid, 0, t0);
        gfx_vtx(R->x[i] + n0x * w0 * s, R->y[i], R->z[i] + n0z * w0 * s, edge, 0.5f * s * w0 / 6, t0);
        gfx_vtx(R->x[i + 1] + n1x * w1 * s, R->y[i + 1], R->z[i + 1] + n1z * w1 * s, edge, 0.5f * s * w1 / 6, t1);
        gfx_vtx(R->x[i + 1], R->y[i + 1] + 0.15f, R->z[i + 1], mid, 0, t1);
      }
      along += seg;
    }
    gfx_end();
  }
  // the lava lake and the crater pool: slow swirl and a pulse
  const float *o[2] = {W.lake, W.crater};
  for (int k = 0; k < 2; k++) {
    if (o[k][2] <= 0 || !visible(o[k][0], o[k][1], o[k][2])) continue;
    float pulse = 0.88f + 0.12f * sinf(time * 1.7f + k * 2);
    u32 mid = rgb_scale(0xFFB848FFu, pulse), edge = 0xB8300CFFu;
    const int seg = 24;
    gfx_begin(GFX_TRIS, seg * 3);
    for (int i = 0; i < seg; i++) {
      float a0 = 2 * PI_F * i / seg, a1 = 2 * PI_F * (i + 1) / seg, r = o[k][2];
      float sw = time * 0.02f;
      gfx_vtx(o[k][0], o[k][3], o[k][1], mid, sw, sw);
      gfx_vtx(o[k][0] + cosf(a0) * r, o[k][3], o[k][1] + sinf(a0) * r, edge, cosf(a0) * r / 12 + sw, sinf(a0) * r / 12);
      gfx_vtx(o[k][0] + cosf(a1) * r, o[k][3], o[k][1] + sinf(a1) * r, edge, cosf(a1) * r / 12 + sw, sinf(a1) * r / 12);
    }
    gfx_end();
  }
}

static const u32 WALLS[6] = {0xCFC6B4FFu, 0xBF9A5EFFu, 0x93A7B0FFu, 0xAD5E40FFu, 0x8E8E8AFFu, 0x83936EFFu};
static const u32 ROOFS[3] = {0x7A3324FFu, 0x4A4D52FFu, 0x5E4632FFu};

static float face_light(float nx, float ny, float nz) {
  float d = nx * SUN[0] + ny * SUN[1] + nz * SUN[2];
  return 0.5f + 0.6f * (d > 0 ? d : 0);
}

static void draw_buildings(void) {
  int n = 0;
  static int vis[512];
  for (int i = 0; i < W.nbuild && n < 512; i++) {
    const Building *b = &W.b[i];
    float dx = b->x - ceye.x, dz = b->z - ceye.z;
    if (dx * dx + dz * dz > 480.0f * 480.0f || !visible(b->x, b->z, 12)) continue;
    vis[n++] = i;
  }
  if (!n) return;
  gfx_texture(TEX_NONE);
  // walls (4 quads), gable ends (2 tris drawn as degenerate quads), roof (2 quads), windows (up to 8 quads)
  int nq = 0;
  for (int k = 0; k < n; k++) {
    const Building *b = &W.b[vis[k]];
    float dx = b->x - ceye.x, dz = b->z - ceye.z;
    nq += 8 + ((dx * dx + dz * dz) < 160.0f * 160.0f ? b->floors * 4 : 0);
  }
  gfx_begin(GFX_QUADS, nq * 4);
  for (int k = 0; k < n; k++) {
    const Building *b = &W.b[vis[k]];
    float cs = cosf(b->yaw), sn = sinf(b->yaw);
    // local x (width) -> world (cs, -sn), local z (depth) -> world (sn, cs)
    float hw = b->w * 0.5f, hd = b->d * 0.5f, top = b->y + b->floors * 3.0f + 0.4f, ridge = top + hw * 0.55f, base = b->y - 1.5f;
    float lx[4] = {-hw, hw, hw, -hw}, lz[4] = {-hd, -hd, hd, hd};
    float X[4], Z[4];
    for (int c = 0; c < 4; c++) { X[c] = b->x + lx[c] * cs + lz[c] * sn; Z[c] = b->z - lx[c] * sn + lz[c] * cs; }
    u32 wall = WALLS[b->kind % 6], roof = ROOFS[b->kind % 3];
    for (int e = 0; e < 4; e++) {
      int f = (e + 1) & 3;
      float ex = X[f] - X[e], ez = Z[f] - Z[e], L = sqrtf(ex * ex + ez * ez);
      float nx = ez / L, nz = -ex / L;
      // the outward normal: away from the middle
      if (((X[e] + X[f]) * 0.5f - b->x) * nx + ((Z[e] + Z[f]) * 0.5f - b->z) * nz < 0) { nx = -nx; nz = -nz; }
      u32 c = rgb_scale(wall, face_light(nx, 0, nz));
      float yt = top;
      gfx_vtx(X[e], base, Z[e], c, 0, 0);
      gfx_vtx(X[f], base, Z[f], c, 0, 0);
      gfx_vtx(X[f], yt, Z[f], c, 0, 0);
      gfx_vtx(X[e], yt, Z[e], c, 0, 0);
    }
    // gables over the two width-wise ends (edges 0 and 2) and the two roof slopes
    float mx0 = b->x + 0 * cs + (-hd) * sn, mz0 = b->z - 0 * sn + (-hd) * cs;
    float mx1 = b->x + 0 * cs + (hd) * sn, mz1 = b->z - 0 * sn + (hd) * cs;
    u32 g0 = rgb_scale(wall, face_light(-sn, 0, -cs)), g1 = rgb_scale(wall, face_light(sn, 0, cs));
    gfx_vtx(X[0], top, Z[0], g0, 0, 0); gfx_vtx(X[1], top, Z[1], g0, 0, 0); gfx_vtx(mx0, ridge, mz0, g0, 0, 0); gfx_vtx(mx0, ridge, mz0, g0, 0, 0);
    gfx_vtx(X[3], top, Z[3], g1, 0, 0); gfx_vtx(X[2], top, Z[2], g1, 0, 0); gfx_vtx(mx1, ridge, mz1, g1, 0, 0); gfx_vtx(mx1, ridge, mz1, g1, 0, 0);
    float o = 0.4f;  // eaves
    float ox = cs * o, oz = -sn * o;
    u32 r0 = rgb_scale(roof, face_light(-cs * 0.6f, 0.8f, sn * 0.6f)), r1 = rgb_scale(roof, face_light(cs * 0.6f, 0.8f, -sn * 0.6f));
    gfx_vtx(X[0] - ox, top - 0.25f, Z[0] - oz, r0, 0, 0); gfx_vtx(mx0, ridge, mz0, r0, 0, 0); gfx_vtx(mx1, ridge, mz1, r0, 0, 0); gfx_vtx(X[3] - ox, top - 0.25f, Z[3] - oz, r0, 0, 0);
    gfx_vtx(X[1] + ox, top - 0.25f, Z[1] + oz, r1, 0, 0); gfx_vtx(mx0, ridge, mz0, r1, 0, 0); gfx_vtx(mx1, ridge, mz1, r1, 0, 0); gfx_vtx(X[2] + ox, top - 0.25f, Z[2] + oz, r1, 0, 0);
    float dx = b->x - ceye.x, dz = b->z - ceye.z;
    if ((dx * dx + dz * dz) < 160.0f * 160.0f) {
      // a dark window on each face per floor
      for (int fl = 0; fl < b->floors; fl++) {
        float y0 = b->y + fl * 3.0f + 1.0f, y1 = y0 + 1.3f;
        for (int e = 0; e < 4; e++) {
          int f = (e + 1) & 3;
          float mx = (X[e] + X[f]) * 0.5f, mz = (Z[e] + Z[f]) * 0.5f;
          float ex = (X[f] - X[e]), ez = (Z[f] - Z[e]), L = sqrtf(ex * ex + ez * ez);
          ex /= L; ez /= L;
          float px = mx - b->x, pz = mz - b->z, pl = sqrtf(px * px + pz * pz);
          px = px / pl * 0.05f; pz = pz / pl * 0.05f;
          float half = L * 0.22f;
          u32 wc = 0x2A3038FFu;
          gfx_vtx(mx - ex * half + px, y0, mz - ez * half + pz, wc, 0, 0);
          gfx_vtx(mx + ex * half + px, y0, mz + ez * half + pz, wc, 0, 0);
          gfx_vtx(mx + ex * half + px, y1, mz + ez * half + pz, wc, 0, 0);
          gfx_vtx(mx - ex * half + px, y1, mz - ez * half + pz, wc, 0, 0);
        }
      }
    }
  }
  gfx_end();
}

// start/finish: chequered line across the road, and the gantry with the game's banner on it
static void draw_start(const Track *t) {
  int i = trk_wrap(t, t->line);
  const Row *r = &t->r[i];
  float dx = r->x - ceye.x, dz = r->z - ceye.z;
  if (dx * dx + dz * dz > 500.0f * 500.0f || !visible(r->x, r->z, 25)) return;
  float tx = t->tx[i], tz = t->tz[i], nx = -tz, nz = tx;
  float h = t->width * 0.5f;
  gfx_texture(TEX_NONE);
  int cols = 16, rows = 2;
  gfx_begin(GFX_QUADS, cols * rows * 4 + 2 * 4 * 4 + 2 * 8 + 4);
  for (int a = 0; a < rows; a++)
    for (int b = 0; b < cols; b++) {
      float l0 = -h + 2 * h * b / cols, l1 = -h + 2 * h * (b + 1) / cols, f0 = a * 1.0f - 1, f1 = f0 + 1;
      u32 c = (a + b) & 1 ? 0x18181AFFu : 0xEDEDEAFFu;
      float pts[4][2] = {{l0, f0}, {l1, f0}, {l1, f1}, {l0, f1}};
      for (int k = 0; k < 4; k++) {
        float x = r->x + nx * pts[k][0] + tx * pts[k][1], z = r->z + nz * pts[k][0] + tz * pts[k][1];
        gfx_vtx(x, trk_road_y(t, i, pts[k][0]) + 0.04f, z, c, 0, 0);
      }
    }
  // two posts and the beam
  float yb = r->yc + 6.4f, yt = yb + 1.8f;
  for (int s = -1; s <= 1; s += 2) {
    float px = r->x + nx * s * (h + 1.4f), pz = r->z + nz * s * (h + 1.4f);
    float gy = world_height(px, pz) - 0.5f;
    float q = 0.35f;
    float cx[4] = {px - q * tx - q * nx, px + q * tx - q * nx, px + q * tx + q * nx, px - q * tx + q * nx};
    float cz[4] = {pz - q * tz - q * nz, pz + q * tz - q * nz, pz + q * tz + q * nz, pz - q * tz + q * nz};
    for (int e = 0; e < 4; e++) {
      int f = (e + 1) & 3;
      u32 c = e & 1 ? 0x2A2A2CFFu : 0x3C3C40FFu;
      gfx_vtx(cx[e], gy, cz[e], c, 0, 0); gfx_vtx(cx[f], gy, cz[f], c, 0, 0); gfx_vtx(cx[f], yt, cz[f], c, 0, 0); gfx_vtx(cx[e], yt, cz[e], c, 0, 0);
    }
  }
  {
    float L = h + 1.8f, d = 0.3f;
    float ax = r->x - nx * L, az = r->z - nz * L, bx = r->x + nx * L, bz = r->z + nz * L;
    u32 black = 0x1A1A1CFFu, yellow = 0xF2C230FFu;
    for (int s = -1; s <= 1; s += 2) {
      float ox = tx * d * s, oz = tz * d * s;
      gfx_vtx(ax + ox, yb + 0.25f, az + oz, black, 0, 0); gfx_vtx(bx + ox, yb + 0.25f, bz + oz, black, 0, 0);
      gfx_vtx(bx + ox, yt, bz + oz, black, 0, 0); gfx_vtx(ax + ox, yt, az + oz, black, 0, 0);
      gfx_vtx(ax + ox * 1.05f, yb, az + oz * 1.05f, yellow, 0, 0); gfx_vtx(bx + ox * 1.05f, yb, bz + oz * 1.05f, yellow, 0, 0);
      gfx_vtx(bx + ox * 1.05f, yb + 0.25f, bz + oz * 1.05f, yellow, 0, 0); gfx_vtx(ax + ox * 1.05f, yb + 0.25f, az + oz * 1.05f, yellow, 0, 0);
    }
    gfx_vtx(ax - tx * d, yt, az - tz * d, black, 0, 0); gfx_vtx(bx - tx * d, yt, bz - tz * d, black, 0, 0);
    gfx_vtx(bx + tx * d, yt, bz + tz * d, black, 0, 0); gfx_vtx(ax + tx * d, yt, az + tz * d, black, 0, 0);
  }
  gfx_end();
  // the banner, on both faces of the beam
  char text[48];
  snprintf(text, sizeof text, "GRAVEL RIOT - %s", t->name);
  for (char *p = text; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
  float px = (2 * h + 2.6f) * 0.9f / (strlen(text) * 6.0f);
  if (px > 0.2f) px = 0.2f;
  float ym = (yb + 0.25f + yt) * 0.5f;
  font_text3d(v3(r->x - tx * 0.32f, ym, r->z - tz * 0.32f), v3(nx, 0, nz), v3(0, 1, 0), px, 0xEEEEEAFFu, text);
  font_text3d(v3(r->x + tx * 0.32f, ym, r->z + tz * 0.32f), v3(-nx, 0, -nz), v3(0, 1, 0), px, 0xEEEEEAFFu, text);
}

// soft dark patch under each truck: shows where it will land off a jump
static void draw_shadows(const Race *r) {
  gfx_texture(TEX_NONE);
  gfx_blend(1);
  gfx_depth(1, 0);
  int n = 0;
  for (int k = 0; k < r->ncars; k++) {
    const Car *c = &r->cars[k];
    float dx = c->p.x - ceye.x, dz = c->p.z - ceye.z;
    if (dx * dx + dz * dz < 150.0f * 150.0f) n++;
  }
  if (n) {
    gfx_begin(GFX_QUADS, n * 4);
    for (int k = 0; k < r->ncars; k++) {
      const Car *c = &r->cars[k];
      float dx = c->p.x - ceye.x, dz = c->p.z - ceye.z;
      if (dx * dx + dz * dz >= 150.0f * 150.0f) continue;
      float lat;
      int row = trk_nearest(r->t, c->p.x, c->p.z, c->row, &lat, 0);
      float gy = ground_height(r->t, row, lat, c->p.x, c->p.z, 0) + 0.12f;
      float hgt = c->p.y - gy;
      float a = clampf(0.5f - hgt * 0.02f, 0.15f, 0.5f);
      u32 col = RGBA(0, 0, 0, (int)(a * 255));
      float fx = sinf(c->yaw), fz = cosf(c->yaw), rx = -fz, rz = fx;
      float L = 2.7f, Wd = 1.35f;
      gfx_vtx(c->p.x + fx * L + rx * Wd, gy, c->p.z + fz * L + rz * Wd, col, 0, 0);
      gfx_vtx(c->p.x + fx * L - rx * Wd, gy, c->p.z + fz * L - rz * Wd, col, 0, 0);
      gfx_vtx(c->p.x - fx * L - rx * Wd, gy, c->p.z - fz * L - rz * Wd, col, 0, 0);
      gfx_vtx(c->p.x - fx * L + rx * Wd, gy, c->p.z - fz * L + rz * Wd, col, 0, 0);
    }
    gfx_end();
  }
  gfx_depth(1, 1);
  gfx_blend(0);
}

static void draw_sky(void) {
  gfx_ortho(640, 480);
  gfx_depth(0, 0);
  gfx_texture(TEX_NONE);
  gfx_begin(GFX_QUADS, 8);
  u32 mid = 0x8FB3D6FFu;
  gfx_vtx(0, 0, 0, SKY_TOP, 0, 0); gfx_vtx(640, 0, 0, SKY_TOP, 0, 0); gfx_vtx(640, 220, 0, mid, 0, 0); gfx_vtx(0, 220, 0, mid, 0, 0);
  gfx_vtx(0, 220, 0, mid, 0, 0); gfx_vtx(640, 220, 0, mid, 0, 0); gfx_vtx(640, 480, 0, HAZE, 0, 0); gfx_vtx(0, 480, 0, HAZE, 0, 0);
  gfx_end();
  gfx_depth(1, 1);
}

// ------------------------------------------------------------------ the frame
void render_scene(const Race *r, const Camera *cam, float time) {
  frame_no++;
  tiles_drawn = 0;
  tris_drawn = 0;
  draw_sky();

  float aspect = gfx_aspect();
  gfx_perspective(cam->fov, aspect, 0.5f, 3400);
  Mtx34 view;
  mtx_lookat(&view, cam->eye, cam->target, v3(0, 1, 0));
  gfx_modelview(&view);
  gfx_fog(1, 90, 2100, HAZE);
  ceye = cam->eye;
  float fx = cam->target.x - cam->eye.x, fz = cam->target.z - cam->eye.z, fl = sqrtf(fx * fx + fz * fz);
  if (fl < 1e-3f) { fx = 0; fz = 1; fl = 1; }
  cfx = fx / fl; cfz = fz / fl;
  ctan = tanf(cam->fov * 0.5f * PI_F / 180) * aspect * 1.1f;

  // the far map, under everything
  gfx_texture(TEX_NONE);
  {
    float chunk_r = (W.extent / FAR_CH) * 0.75f;
    for (int cz = 0; cz < FAR_CH; cz++)
      for (int cx = 0; cx < FAR_CH; cx++) {
        float dx = far_cx[cz][cx] - ceye.x, dz = far_cz[cz][cx] - ceye.z;
        // chunks wholly inside the near ring are covered by the detailed tiles
        if (sqrtf(dx * dx + dz * dz) + chunk_r < NEAR_RADIUS - 60) continue;
        if (!visible(far_cx[cz][cx], far_cz[cz][cx], chunk_r)) continue;
        gfx_list_draw(far_mesh[cz][cx]);
      }
  }

  // near tiles: stream in what is in range, draw what is in view
  int builds = 0;
  float tsz = TILE * W.res, trad = tsz * 0.75f;
  int t0x = (int)((ceye.x - NEAR_RADIUS + W.half) / tsz), t1x = (int)((ceye.x + NEAR_RADIUS + W.half) / tsz);
  int t0z = (int)((ceye.z - NEAR_RADIUS + W.half) / tsz), t1z = (int)((ceye.z + NEAR_RADIUS + W.half) / tsz);
  if (t0x < 0) t0x = 0;
  if (t0z < 0) t0z = 0;
  if (t1x >= NT) t1x = NT - 1;
  if (t1z >= NT) t1z = NT - 1;
  static int draw_list[2048];
  static u8 draw_lod[2048];
  int nd = 0;
  for (int tz = t0z; tz <= t1z; tz++)
    for (int tx = t0x; tx <= t1x; tx++) {
      float cx = -W.half + (tx + 0.5f) * tsz, cz = -W.half + (tz + 0.5f) * tsz;
      float dx = cx - ceye.x, dz = cz - ceye.z, d = sqrtf(dx * dx + dz * dz);
      if (d - trad > NEAR_RADIUS) continue;
      int lod = d < LOD0_RADIUS ? 0 : d < LOD1_RADIUS ? 1 : 2;
      TileSlot *s = &tiles[tz * NT + tx];
      s->last[lod] = frame_no;
      if (!visible(cx, cz, trad)) continue;
      if (!s->l[lod] && (builds < 6 || lod == 2 || (!s->l[0] && !s->l[1] && !s->l[2]))) {
        s->l[lod] = build_tile(tx, tz, lod);
        builds++;
      }
      int use = s->l[lod] ? lod : s->l[2] ? 2 : s->l[1] ? 1 : 0;
      if (!s->l[use]) continue;
      if (nd < 2048) { draw_list[nd] = tz * NT + tx; draw_lod[nd++] = (u8)use; }
    }
  for (int pass = 0; pass < 3; pass++) {
    gfx_texture(pass == 0 ? TEX_GROUND : TEX_NONE);
    for (int k = 0; k < nd; k++)
      if (draw_lod[k] == pass) {
        gfx_list_draw(tiles[draw_list[k]].l[pass]);
        tiles_drawn++;
        int cells = TILE >> pass;
        tris_drawn += cells * cells * 2 + cells * 8;
      }
  }
  // let go of tiles (and detail levels) not wanted for a couple of seconds: only what is near stays in memory
  if (frame_no % 20 == 0)
    for (int i = 0; i < NT * NT; i++)
      for (int l = 0; l < 3; l++)
        if (tiles[i].l[l] && frame_no - tiles[i].last[l] > 150) { gfx_list_free(tiles[i].l[l]); tiles[i].l[l] = 0; }

  // road
  if (cur) {
    gfx_texture(TEX_ROAD);
    for (int c = 0; c < nchunks; c++) {
      if (!chunks[c].l) continue;
      float dx = chunks[c].cx - ceye.x, dz = chunks[c].cz - ceye.z;
      if (sqrtf(dx * dx + dz * dz) - chunks[c].r > NEAR_RADIUS + 80) continue;
      if (!visible(chunks[c].cx, chunks[c].cz, chunks[c].r)) continue;
      gfx_list_draw(chunks[c].l);
    }
    draw_start(cur);
  }
  draw_lava(time);
  draw_buildings();
  if (r) {
    draw_shadows(r);
    for (int k = 0; k < r->ncars; k++) {
      const Car *c = &r->cars[k];
      float dx = c->p.x - ceye.x, dz = c->p.z - ceye.z;
      if (dx * dx + dz * dz > 900.0f * 900.0f || !visible(c->p.x, c->p.z, 4)) continue;
      truck_draw(c->model, c, &view, cam->eye);
    }
  }
  gfx_fog(0, 0, 0, HAZE);
}

void render_stats(int *resident, int *bytes, int *drawn, int *tris) {
  int n = 0, b = 0;
  for (int i = 0; i < NT * NT; i++)
    for (int l = 0; l < 3; l++)
      if (tiles[i].l[l]) { n++; b += gfx_list_bytes(tiles[i].l[l]); }
  *resident = n;
  *bytes = b;
  *drawn = tiles_drawn;
  *tris = tris_drawn;
}
