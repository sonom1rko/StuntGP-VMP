#include "sgn/detail/gpu_world_ticket.hpp"
#include "sgn/format_require.hpp"

// NEW, porting macOS/Linux (Fase 4.6): the renderer side of gpu_world (R19) is D3D12 only. As when
// the D3D12 backend refuses to start, the mode stays unavailable and the source draws its track.
namespace sgn::gpu_world
{
void attach(Renderer &, PolygonDeviceContext &, const retail::PolygonSubmissionSink &)
{
}
void detach() noexcept
{
}
namespace detail
{
bool attached_to(const retail::PolygonSubmissionSink &) noexcept
{
    return false;
}
void insert_world_draw(const std::shared_ptr<const StaticMesh> &, WorldDraw &&)
{
    throw FormatError("gpu_world has no backend on this platform");
}
} // namespace detail
} // namespace sgn::gpu_world
