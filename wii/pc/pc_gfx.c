// The same drawing layer as source/wii_gfx.c, on fixed-function OpenGL through OSMesa (software, offscreen).
// It exists only to preview the Wii game's frames on a PC: GX and legacy GL share the same model (vertex
// colours, one modulated texture, linear fog, display lists), so a frame here is a close match.
#include <GL/osmesa.h>
#include <GL/gl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../source/gr.h"

int pc_width = 640, pc_height = 480;
static OSMesaContext ctx;
static unsigned char *fb;
static GLuint tex[TEX_COUNT];
static float aspect = 4.0f / 3.0f;
static int list_verts, counting;

struct GfxList { GLuint id; int bytes; };
static GfxList *open_list;

void gfx_init(void) {
  ctx = OSMesaCreateContextExt(OSMESA_RGBA, 24, 0, 0, NULL);
  fb = malloc(pc_width * pc_height * 4);
  if (!ctx || !OSMesaMakeCurrent(ctx, fb, GL_UNSIGNED_BYTE, pc_width, pc_height)) {
    fprintf(stderr, "OSMesa context failed\n");
    exit(1);
  }
  aspect = (float)pc_width / pc_height;
  glViewport(0, 0, pc_width, pc_height);
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LEQUAL);
  glDisable(GL_CULL_FACE);
  glShadeModel(GL_SMOOTH);
  glLineWidth(1.5f);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
}

void gfx_frame_begin(u32 c) {
  glClearColor((c >> 24) / 255.0f, ((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, 1);
  glDepthMask(GL_TRUE);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void gfx_frame_end(void) { glFinish(); }

// writes the last frame as a binary PPM (flipped: GL rows start at the bottom)
void pc_save_ppm(const char *path) {
  FILE *f = fopen(path, "wb");
  if (!f) return;
  fprintf(f, "P6\n%d %d\n255\n", pc_width, pc_height);
  for (int y = pc_height - 1; y >= 0; y--)
    for (int x = 0; x < pc_width; x++) fwrite(fb + (y * pc_width + x) * 4, 1, 3, f);
  fclose(f);
}

float gfx_aspect(void) { return aspect; }

void gfx_perspective(float fovy, float asp, float zn, float zf) {
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  float t = zn * tanf(fovy * 0.5f * (float)M_PI / 180);
  glFrustum(-t * asp, t * asp, -t, t, zn, zf);
  glMatrixMode(GL_MODELVIEW);
}

void gfx_ortho(float w, float h) {
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glOrtho(0, w, h, 0, 0, 1000);
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  glTranslatef(0, 0, -10);
}

void gfx_modelview(const Mtx34 *m) {
  float g[16] = {m->m[0][0], m->m[1][0], m->m[2][0], 0, m->m[0][1], m->m[1][1], m->m[2][1], 0,
                 m->m[0][2], m->m[1][2], m->m[2][2], 0, m->m[0][3], m->m[1][3], m->m[2][3], 1};
  glMatrixMode(GL_MODELVIEW);
  glLoadMatrixf(g);
}

void gfx_fog(int on, float start, float end, u32 c) {
  if (!on) { glDisable(GL_FOG); return; }
  float col[4] = {(c >> 24) / 255.0f, ((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, 1};
  glEnable(GL_FOG);
  glFogi(GL_FOG_MODE, GL_LINEAR);
  glFogf(GL_FOG_START, start);
  glFogf(GL_FOG_END, end);
  glFogfv(GL_FOG_COLOR, col);
}

void gfx_texture(int t) {
  if (t == TEX_NONE || !tex[t]) { glDisable(GL_TEXTURE_2D); return; }
  glEnable(GL_TEXTURE_2D);
  glBindTexture(GL_TEXTURE_2D, tex[t]);
}

void gfx_depth(int test, int write) {
  if (test) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
  glDepthMask(write ? GL_TRUE : GL_FALSE);
}

void gfx_blend(int on) {
  if (on) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
  else glDisable(GL_BLEND);
}

void gfx_cull(int on) { (void)on; }

static int expect;
void gfx_begin(int prim, int count) {
  static const GLenum P[] = {GL_TRIANGLES, GL_QUADS, GL_TRIANGLE_STRIP, GL_LINES};
  expect = count;
  glBegin(P[prim]);
}

void gfx_vtx(float x, float y, float z, u32 c, float s, float t) {
  glColor4ub(c >> 24, (c >> 16) & 255, (c >> 8) & 255, c & 255);
  glTexCoord2f(s, t);
  glVertex3f(x, y, z);
  expect--;
  if (counting) list_verts++;
}

void gfx_end(void) {
  glEnd();
  // GX needs the exact count up front: catch any mismatch here, where it is easy to see
  if (expect != 0) { fprintf(stderr, "gfx_begin count off by %d\n", expect); abort(); }
}

void gfx_list_begin(int max_vertices) {
  (void)max_vertices;
  open_list = malloc(sizeof *open_list);
  open_list->id = glGenLists(1);
  list_verts = 0;
  counting = 1;
  glNewList(open_list->id, GL_COMPILE);
}

GfxList *gfx_list_end(void) {
  glEndList();
  counting = 0;
  open_list->bytes = list_verts * 24;
  GfxList *l = open_list;
  open_list = NULL;
  return l;
}

void gfx_list_draw(const GfxList *l) { if (l) glCallList(l->id); }
void gfx_list_free(GfxList *l) { if (l) { glDeleteLists(l->id, 1); free(l); } }
int gfx_list_bytes(const GfxList *l) { return l ? l->bytes : 0; }

void gfx_make_texture(int id, int w, int h, const u8 *texels) {
  glGenTextures(1, &tex[id]);
  glBindTexture(GL_TEXTURE_2D, tex[id]);
  glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, w, h, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, texels);
}
