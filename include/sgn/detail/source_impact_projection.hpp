#pragma once
#include "sgn/assets.hpp"
#include "sgn/contact_effects.hpp"
#include "sgn/retail_camera.hpp"
#include "sgn/retail_viewport.hpp"
#include "sgn/track_contact.hpp"
#include <cstddef>

// The 41E410 projection pointer bundle shared by src/source_impact_particle_update.cpp and the
// two implementations of sgn_source_impact_project_41e410: src/source_impact_particle_update_x64.asm
// (Windows x64) and src/source_impact_particle_update_portable.cpp (porting macOS/Linux).
// Moved here from source_impact_particle_update.cpp so that both declare the same type.
namespace sgn::retail::detail
{
struct SourceImpactProjectionOwners
{
    const CameraMatrix *world_view;
    const CameraMatrix *projection;
    const ViewportState *viewport;
    const float *near_plane;
};
static_assert(sizeof(SourceImpactProjectionOwners) == 32 && offsetof(SourceImpactProjectionOwners, near_plane) == 24);
static_assert(offsetof(SourceImpactProjectionOwners, world_view) == 0 &&
              offsetof(SourceImpactProjectionOwners, projection) == 8 &&
              offsetof(SourceImpactProjectionOwners, viewport) == 16);
} // namespace sgn::retail::detail
