#include "sgn/source_scene_crt_power.hpp"
#include "sgn/source_native_crt.hpp"
#include "sgn/retail_frontend_state.hpp"
#include "sgn/race_session.hpp"
#include <cstddef>
#include "sgn/detail/source_scene_power_run.hpp"
namespace sgn::retail
{
namespace
{
using PowerRun = detail::SourceScenePowerRun; // shared with both sgn_scene_crt_power_462bb0 forms
} // namespace
SourceSceneExtended80 SourceSceneCrtPower::power_462bb0(FrontendState &f, NativeSourceMenuCrt &crt,
                                                        std::uint32_t callsite, const SourceScenePowerArguments &input)
{
    switch (callsite)
    {
    case 0x4223a1:
    case 0x4223bd:
    case 0x422446:
    case 0x422462:
    case 0x42249e:
    case 0x4224ba:
        break;
    default:
        throw SourceSceneSmallBoundary(callsite, 0x462bb0, "unbound color-table source POW callsite");
    }
    const auto p = f.shared_platform();
    if (!p || !p->source_construction_only_entry() || &p->state() != &f.world())
        throw FormatError("source POW requires actual Core frontend/platform");
    p->require_owner_thread();
    crt.require_platform(*p);
    // Same pre-existing process storage as source4650D5. Borrow, never snapshot
    // or reset636528. This method also enforces completed CRT startup.
    auto &storage = crt.fraction_storage_46291a();
    PowerRun run{&input, &storage.bypass_636528};
    const auto result = sgn_scene_crt_power_462bb0(&run);
    if (result != 0)
    {
        const char *reason =
            result == 1   ? "POW Win64 transport requires empty physical x87 stack and captured two-operand TOP6"
            : result == 2 ? "source POW reached an unimplemented special exponent/base or zero/negative-base path"
            : result == 3
                ? "source POW result reached actual underflow/overflow classification outside normal result path"
                : "source POW precision exception requires actual46B6D5 CRT/matherr/Windows exception continuation";
        throw SourceSceneSmallBoundary(run.source_frontier, run.required_child, reason);
    }
    return run.output;
}
bool perform_source_race_scene_small_child_with_crt_power(SceneOperation op, FrontendState &f,
                                                          SourceBootFilePlatform &files, NativeSourceMenuCrt &crt)
{
    SourceSceneCrtPower required;
    return perform_source_race_scene_small_child(op, f, files, crt, required);
}
} // namespace sgn::retail
