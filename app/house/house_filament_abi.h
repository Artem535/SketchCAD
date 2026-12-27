#pragma once

#include "sketchcad/facade_layout.h"

// C ABI boundary between the Qt/libstdc++ application and the Filament
// wrapper compiled against libc++. Only POD data and plain buffers cross it.
extern "C" {

// Camera in the renderer's Y-up scene coordinates. A null camera keeps the
// fixed fallback perspective used by the POC tests.
typedef struct SketchcadFilamentColors {
  unsigned int wall;
  unsigned int roof;
  unsigned int panel;
  int wall_finish;  // 0 brick, 1 plaster, 2 stone, 3 wood, 4 panels, 5 siding
  unsigned int plinth;
  unsigned int accent;
  int accent_finish;
  unsigned int trim;
  unsigned int window_frame;
  unsigned int glass;
  unsigned int door;
  unsigned int column;
} SketchcadFilamentColors;

typedef struct SketchcadFilamentTriangle {
  int kind;
  double v[3][3];
} SketchcadFilamentTriangle;

typedef struct SketchcadFilamentCamera {
  int orthographic;
  double eye[3];
  double center[3];
  double up[3];
  double fov_y;
  double ortho_height;
  double near_plane;
  double far_plane;
  double background[3];
} SketchcadFilamentCamera;

// Renders facade boxes with Filament into a top-down RGBA8888 image. The
// caller owns *out_rgba and releases it with sketchcad_house_filament_free.
// Returns 1 on success, 0 on failure; error receives a NUL-terminated reason.
int sketchcad_house_filament_render(
    const sketchcad::FacadeBox* boxes, int box_count,
    int width, int height, const char* hdri_path,
    const SketchcadFilamentCamera* camera,
    unsigned char** out_rgba, int* out_width, int* out_height,
    char* error, int error_capacity);

// Same as above, plus optional triangle mesh (hip roof). box_count or
// triangle_count may be zero, but not both.
int sketchcad_house_filament_render_mesh(
    const sketchcad::FacadeBox* boxes, int box_count,
    const SketchcadFilamentTriangle* triangles, int triangle_count,
    int width, int height, const char* hdri_path,
    const SketchcadFilamentCamera* camera,
    unsigned char** out_rgba, int* out_width, int* out_height,
    char* error, int error_capacity);

// Same as render_mesh, with quality 0=draft, 1=normal, 2=high.
int sketchcad_house_filament_render_mesh_quality(
    const sketchcad::FacadeBox* boxes, int box_count,
    const SketchcadFilamentTriangle* triangles, int triangle_count,
    int quality, int width, int height, const char* hdri_path,
    const SketchcadFilamentCamera* camera,
    unsigned char** out_rgba, int* out_width, int* out_height,
    char* error, int error_capacity);

// Same as above, with optional base-color overrides for wall/panel/roof.
int sketchcad_house_filament_render_mesh_quality_colors(
    const sketchcad::FacadeBox* boxes, int box_count,
    const SketchcadFilamentTriangle* triangles, int triangle_count,
    int quality, int width, int height, const char* hdri_path,
    const SketchcadFilamentCamera* camera,
    const SketchcadFilamentColors* colors,
    unsigned char** out_rgba, int* out_width, int* out_height,
    char* error, int error_capacity);

void sketchcad_house_filament_free(unsigned char* pixels);

}  // extern "C"
