#ifndef RENDER_H
#define RENDER_H
#include "race.h"

// Draw distance and detail, sized for the Wii (88 MB RAM, a 243 MHz fixed-function GPU):
//  - the ground near the camera is streamed in 96 m tiles, built into display lists only when they come
//    into view and freed again once well out of range, at three levels of detail (6, 12 and 24 m)
//  - only the nearest tiles get the detail texture; further out the ground is plain vertex colour
//  - past NEAR_RADIUS a single coarse mesh of the whole map (48 m) stands in, and haze closes the distance
#define NEAR_RADIUS 560.0f
#define LOD0_RADIUS 170.0f
#define LOD1_RADIUS 340.0f

typedef struct {
  Vec3 eye, target;
  float fov;
} Camera;

void render_init(void);
void render_set_track(const Track *t);  // builds that track's road display lists
void render_scene(const Race *r, const Camera *cam, float time);
void render_stats(int *tiles_resident, int *tile_bytes, int *tiles_drawn, int *tris);

#endif
