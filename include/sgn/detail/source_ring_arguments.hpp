#pragma once

// Argument bundles of sgn_source_ring_world_point_41e792 and sgn_source_ring_screen_head_41ee41,
// shared by src/source_race_ring_render.cpp and the two implementations:
// src/source_race_ring_render_x64.asm (Windows x64) and src/source_race_ring_render_portable.cpp
// (porting macOS/Linux). Moved here from source_race_ring_render.cpp so that both declare the
// same type.
struct SourceRingPointInputs
{
    const void *shape;
    const float *matrix;
    const void *point;
    const float *width;
};
struct SourceRingScreenInputs
{
    const void *profile;
    const void *point;
    const float *scale;
    void *frame;
};
