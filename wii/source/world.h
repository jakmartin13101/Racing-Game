#ifndef WORLD_H
#define WORLD_H
#include "gr.h"

// ------------------------------------------------------------------ the volcano map (data/world.bin)
typedef struct { int n; float *x, *y, *z, *w; float minx, maxx, minz, maxz; } River;
typedef struct { float x, z, y, yaw, w, d; int floors, kind; } Building;
typedef struct {
  int grid;              // samples per side (513)
  float extent, half, res;
  float *h;              // heights, grid * grid
  u16 *col;              // baked vertex colours, RGB565
  int nrivers;
  River rivers[8];
  float lake[4], crater[4];  // x, z, radius, surface height
  int nbuild;
  Building *b;
} World;
extern World W;

int world_load(void);
float world_height(float x, float z);
u32 world_color(int ix, int iz);
int world_in_lava(float x, float y, float z);

// ------------------------------------------------------------------ tracks (data/tracks.bin)
enum { ROW_ROAD, ROW_GAP, ROW_BRIDGE };
typedef struct { float x, z, yl, yc, yr; int kind; } Row;
typedef struct {
  char name[24], id[12];
  int closed, laps, n, start, runout;
  int jump, lip, land, td, bridge0, bridge1;
  float width, leapV, leapAngle;
  Row *r;
  float *tx, *tz;     // unit tangent per row (the normal, positive lat, is (-tz, tx))
  float *curv;        // smoothed heading change per metre
  int line;           // start/finish row
  int finishRel;      // sprint: metres past the line to the finish
  int jumpLand;       // where a truck that fell into the jump's lava is put back
  float length;
} Track;
#define MAX_TRACKS 8
extern Track TRACKS[MAX_TRACKS];
extern int NTRACKS;

int tracks_load(void);
int trk_wrap(const Track *t, int i);
static inline const Row *trk_row(const Track *t, int i) { return &t->r[trk_wrap(t, i)]; }
float trk_heading(const Track *t, int i);
float trk_road_y(const Track *t, int i, float lat);
// nearest row to (x, z), searching +-60 rows around hint (or everything when hint < 0); lat is the signed
// sideways offset from the centre line
int trk_nearest(const Track *t, float x, float z, int hint, float *lat, float *dist);
float trk_rel(const Track *t, int i);
int trk_ahead(const Track *t, int a, int b);
void trk_grid_slot(const Track *t, int k, float *x, float *z, float *yaw, int *row);
float trk_turn_ahead(const Track *t, int i, int from, int to);
// the ground under a point on or off this track: the road surface when on it, else the terrain.
// *surface: 1 on the road, 0 on loose ground
float ground_height(const Track *t, int row, float lat, float x, float z, float *surface);

#endif
