#ifndef FONT_H
#define FONT_H
#include "gr.h"

enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };
// px is the size of one font pixel; a character cell is 6 x 7 of them
void font_text(float x, float y, float px, u32 col, const char *s, int align);
float font_width(const char *s, float px);
// text on a plane in the 3D world, centred on o (the gantry banner)
void font_text3d(Vec3 o, Vec3 right, Vec3 up, float px, u32 col, const char *s);
void rect2d(float x, float y, float w, float h, u32 col);

#endif
