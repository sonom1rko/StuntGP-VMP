#pragma once
#include <cstdint>

// Argument bundle of sgn_source_trail_vertex_4344ad, shared by src/source_trail_packet_writer.cpp
// and the two implementations: src/source_trail_packet_writer_x64.asm (Windows x64) and
// src/source_trail_packet_writer_portable.cpp (porting macOS/Linux). Moved here from
// source_trail_packet_writer.cpp so that both declare the same type.
namespace sgn::retail
{
struct SourceTrailPolygon;
}
struct SourceTrailBillboardInputs
{
    const sgn::retail::SourceTrailPolygon *trail;
    const std::uint32_t *rectangle;
    const float *matrix;
};
