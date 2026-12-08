/* CuteCraft - OpenGL ES 2.0 renderer.
 *
 * Budget rules that keep the Mali-G31 comfortable: one shader program for the
 * whole game, one atlas texture, one draw call per chunk, frustum + distance
 * culling, exp2 fog, and at most one chunk remeshed per frame.
 */
#ifndef FOX_RENDERER_H
#define FOX_RENDERER_H

#include "mat.h"
#include "mesher.h"
#include "world.h"
#include <GLES2/gl2.h>

#define FOX_IBO_QUADS 3072 /* covers a full box batch and a full HUD page */

typedef struct {
  vec3 eye;      /* final camera position */
  vec3 focus;    /* point the camera looks at */
  float yaw, pitch;      /* used to build the view matrix */
  float fov_deg, aspect, near_p, far_p;
  bool third_person;
} Camera;

typedef struct {
  float day;      /* 0..1 through the day */
  float light;    /* 0.28 .. 1.0 world brightness */
  vec3 fog_color;
  float fog_density;
  bool day_visible; /* how much of the day sky shows through, 0..1 */
} Sky;

/* Vertex format for everything that is not terrain (creatures, particles,
 * HUD). Terrain uses the leaner MeshVertex and simply leaves uUseTint at 0. */
typedef struct {
  float x, y, z;
  float u, v;
  float shade;
  float r, g, b, a;
} QuadVertex;

typedef struct {
  float x, y, z;         /* centre */
  float hx, hy, hz;      /* half extents */
  float yaw;             /* rotation around y, radians */
  float pitch;           /* tilt around the local x axis, radians (head pitch) */
  int tile;
  float r, g, b, a;
} BoxInst;

/* GPU side record for one chunk column. */
typedef struct ChunkGpu {
  GLuint vbo_s, ibo_s, vbo_w, ibo_w, vbo_g, ibo_g;
  int n_solid, n_water, n_glass;
  float cx, cy, cz, radius;
  bool valid;
} ChunkGpu;

typedef struct Renderer {
  GLuint prog;
  GLint a_pos, a_uv, a_shade, a_tint;
  GLint u_use_tint;
  GLint u_mvp, u_origin, u_eye, u_fog_density, u_fog_on, u_light, u_tint, u_fog_color, u_cut, u_tex;

  GLuint atlas, font;
  GLuint quad_vbo;   /* scratch quad used for sky, hud, highlights */
  GLuint box_vbo;    /* streaming box batch */
  GLuint quad_ibo;   /* shared 0,1,2 / 0,2,3 index list for every quad pass */
  int box_cap;

  ChunkGpu *chunks; /* one per world chunk, indexed cz * gx + cx */
  int chunk_count;
  int gx;           /* chunks across, so a chunk column maps to its slot */

  MeshScratch scratch;
  int uploads_this_frame;
  int draws;
} Renderer;

void sky_update(Sky *s, float day, bool enabled);
/* `eye` is the player's own eye (player_eye). Third person orbits behind it, and the
 * eye line stays put so what the crosshair marks does not jump between views. */
void camera_from_player(Camera *cam, const vec3 eye, float yaw, float pitch, bool third_person,
                        float orbit_dist, float orbit_height, const World *w, float aspect);

bool renderer_init(Renderer *r, const World *w);
void renderer_free(Renderer *r);
void renderer_set_atlas(Renderer *r, GLuint atlas, GLuint font);

void renderer_upload_chunk(Renderer *r, const World *w, int cx, int cz, MeshScratch *ms);
void renderer_free_chunk(Renderer *r, int cx, int cz);

/* Draws the world. Returns the number of draw calls issued. */
int renderer_draw_world(Renderer *r, const World *w, const Camera *cam, const Sky *sky);

/* Batched boxes (creatures, particles, held block). */
void renderer_boxes_reset(Renderer *r);
bool renderer_box(Renderer *r, const BoxInst *b);
int renderer_draw_boxes(Renderer *r, const mat4 *mvp, const vec3 *eye, const Sky *sky);

/* Wire outline around a targeted voxel, one frame per shape box. `boxes` is
   a world_shape_bounds list ({x0,x1,y0,y1,z0,z1} cell-local, nbox rows);
   NULL draws the unit cube. */
int renderer_draw_highlight(Renderer *r, const mat4 *mvp, const vec3 *eye, const Sky *sky, int bx,
                            int by, int bz, const float *boxes, int nbox);

GLuint renderer_atlas(const Renderer *r);
GLuint renderer_font(const Renderer *r);
GLuint renderer_program(const Renderer *r);
MeshScratch *renderer_scratch(Renderer *r);

#endif /* FOX_RENDERER_H */
