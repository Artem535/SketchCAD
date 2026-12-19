#pragma once

#include "sketchcad/facade_layout.h"

// C ABI boundary between the Qt/libstdc++ application and the Filament
// wrapper compiled against libc++. Only POD data and plain buffers cross it.
extern "C" {

// Renders facade boxes with Filament into a top-down RGBA8888 image. The
// caller owns *out_rgba and releases it with sketchcad_house_filament_free.
// Returns 1 on success, 0 on failure; error receives a NUL-terminated reason.
int sketchcad_house_filament_render(
    const sketchcad::FacadeBox* boxes, int box_count,
    int width, int height, const char* hdri_path,
    unsigned char** out_rgba, int* out_width, int* out_height,
    char* error, int error_capacity);

void sketchcad_house_filament_free(unsigned char* pixels);

}  // extern "C"
