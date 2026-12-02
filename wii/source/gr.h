// Gravel Riot for Wii: shared types, maths and the interfaces between the game and the platform layer.
//
// The game code (everything in source/ that does not start with wii_) is plain C99 with no libogc in it, so
// the same code also builds on a PC for the preview renderer in pc/. The platform layer gives it a tiny
// fixed-function drawing API (gfx_*), the controller state (Pad) and the embedded data files.
#ifndef GR_H
#define GR_H

#include <math.h>
#include <stdint.h>
#include <stddef.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int16_t s16;
typedef int32_t s32;

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define PI_F 3.14159265f

static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float wrap_angle(float a) {
  while (a > PI_F) a -= 2 * PI_F;
  while (a < -PI_F) a += 2 * PI_F;
  return a;
}
static inline float approach(float v, float target, float rate) {
  if (v < target) return v + rate > target ? target : v + rate;
  return v - rate < target ? target : v - rate;
}

typedef struct { float x, y, z; } Vec3;
static inline Vec3 v3(float x, float y, float z) { Vec3 v = {x, y, z}; return v; }
static inline Vec3 v3add(Vec3 a, Vec3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline Vec3 v3sub(Vec3 a, Vec3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline Vec3 v3scale(Vec3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline float v3dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vec3 v3cross(Vec3 a, Vec3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline float v3len(Vec3 a) { return sqrtf(v3dot(a, a)); }
static inline Vec3 v3norm(Vec3 a) { float l = v3len(a); return l > 1e-6f ? v3scale(a, 1.0f / l) : v3(0, 1, 0); }

// 3x4 row-major affine matrix, v' = M * [x y z 1]: the same layout as libogc's Mtx, so GX loads it directly
typedef struct { float m[3][4]; } Mtx34;
void mtx_identity(Mtx34 *o);
void mtx_concat(const Mtx34 *a, const Mtx34 *b, Mtx34 *o);  // o = a * b
void mtx_lookat(Mtx34 *o, Vec3 eye, Vec3 target, Vec3 up);
// rotation from a heading (yaw about +y, 0 = facing +z), pitch (nose up) and roll (right side down), then a move
void mtx_pose(Mtx34 *o, Vec3 pos, float yaw, float pitch, float roll);
Vec3 mtx_apply(const Mtx34 *m, Vec3 v);
Vec3 mtx_rotate(const Mtx34 *m, Vec3 v);

// colours are 0xRRGGBBAA
#define RGBA(r, g, b, a) (((u32)(r) << 24) | ((u32)(g) << 16) | ((u32)(b) << 8) | (u32)(a))
u32 rgb_scale(u32 c, float s);
u32 rgb_mix(u32 a, u32 b, float t);

// big-endian readers for the data files (the Wii is big-endian, a PC is not)
static inline u16 rd16(const u8 *p) { return (u16)((p[0] << 8) | p[1]); }
static inline u32 rd32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
static inline float rdf(const u8 *p) { union { u32 u; float f; } c; c.u = rd32(p); return c.f; }

// ------------------------------------------------------------------ platform: drawing
// One vertex format everywhere: position (f32 xyz), colour (RGBA8) and one texture coordinate (f32 st).
enum { GFX_TRIS, GFX_QUADS, GFX_STRIP, GFX_LINES };
enum { TEX_NONE, TEX_GROUND, TEX_ROAD, TEX_LAVA, TEX_COUNT };
void gfx_init(void);
void gfx_frame_begin(u32 clear);
void gfx_frame_end(void);
float gfx_aspect(void);
void gfx_perspective(float fovy_deg, float aspect, float znear, float zfar);
void gfx_ortho(float w, float h);  // 2D: (0,0) top-left, (w,h) bottom-right
void gfx_modelview(const Mtx34 *m);
void gfx_fog(int on, float start, float end, u32 color);
void gfx_texture(int tex);
void gfx_depth(int test, int write);
void gfx_blend(int on);
void gfx_cull(int on);
void gfx_begin(int prim, int count);  // count must match the number of gfx_vtx calls
void gfx_vtx(float x, float y, float z, u32 rgba, float s, float t);
void gfx_end(void);
// display lists: record once, replay every frame (terrain tiles and road chunks)
typedef struct GfxList GfxList;
void gfx_list_begin(int max_vertices);
GfxList *gfx_list_end(void);
void gfx_list_draw(const GfxList *l);
void gfx_list_free(GfxList *l);
int gfx_list_bytes(const GfxList *l);
// textures are made procedurally at start-up: 8-bit intensity, w x h texels, repeat-wrapped
void gfx_make_texture(int id, int w, int h, const u8 *texels);

// ------------------------------------------------------------------ platform: data, sound, time
double plat_time(void);  // seconds
const u8 *plat_world_data(size_t *size);
const u8 *plat_tracks_data(size_t *size);
void audio_engine(int on, float rpm01, float load);  // a looped engine note; rpm01 is 0..1
void audio_event(int kind);                           // short one-shots
enum { SND_BEEP, SND_GO, SND_LAND, SND_HIT, SND_MENU };

// ------------------------------------------------------------------ controllers
// Everything the game needs to know about the player's controller, already mapped to driving controls by the
// platform layer (see wii_input.c for the Wii Remote, Nunchuk and GameCube pad mappings).
enum { CTRL_NONE, CTRL_SIDEWAYS, CTRL_NUNCHUK, CTRL_GAMECUBE };
enum { STEER_DPAD, STEER_TILT };
typedef struct {
  int connected;
  int kind;          // CTRL_*
  float steer;       // -1 left .. +1 right
  float throttle;    // 0..1
  float brake;       // 0..1 (brake, then reverse once stopped)
  int boost, hand;   // held
  int analog;        // steer came from a stick or from tilting (not from the D-pad)
  float tilt;        // raw tilt angle of the remote in radians (for the settings screen)
  // menu presses (edge-triggered) in screen directions, whichever way the remote is held
  int up, down, left, right, ok, back, pause, camera, toggle_steer, quit;
} Pad;
void input_poll(Pad *p, int steer_mode, int invert_tilt);

#endif
