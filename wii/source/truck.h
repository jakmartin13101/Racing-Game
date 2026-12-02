#ifndef TRUCK_H
#define TRUCK_H
#include "car.h"

// Low-poly "Ridgeline" trophy truck, built from code in three levels of detail. What makes the browser game's
// truck recognisable is kept at every distance: the paint, the white racing stripes over the bonnet and down
// the sides, the roof light bar, the big black tyres and the tall stance. Up close it also has its race
// number on the doors, the open bed with its roll cage and spare tyre, the nudge bar, grille and lamps.
void *truck_build(u32 paint_rgb, int number);
void truck_free(void *model);
// view: the camera matrix; eye: camera position (for back-face rejection and level of detail)
void truck_draw(const void *model, const Car *c, const Mtx34 *view, Vec3 eye);
int truck_triangles(const void *model, int lod);

#endif
