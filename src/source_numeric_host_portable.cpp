#include "sgn/retail_viewport.hpp"
#include "sgn/source_leaves_portable.hpp"
#include "sgn/source_numeric_control.hpp"
#include "sgn/source_numeric_win64.hpp"
#include "sgn/source_viewport_win64.hpp"
#include <stdexcept>
#if defined(__x86_64__)
#include <xmmintrin.h>
#endif

// NEW, porting macOS/Linux (Fase 4.6): the host side of source_numeric_win64.cpp and
// source_viewport_win64.cpp on the software x87 unit of source_numeric_portable.cpp. No hardware
// exception reaches this code, so the __finally of 424BD0 has nothing to restore.
extern "C" std::uint32_t sgn_source_viewport_424bd0(void *state, std::uint32_t x, std::uint32_t y,
                                                    sgn::retail::portable_x87::SourceViewportNativeCall *call) noexcept;
namespace sgn::retail
{
namespace
{
class PortableControl final : public SourceX87Control
{
  public:
    std::uint16_t fstcw() override
    {
        const auto word = sgn_source_read_x87_control();
        if ((word & 0x3fu) != 0x3fu)
            throw std::runtime_error("source numeric receiver requires masked x87 exceptions");
        return word;
    }
    void fldcw(std::uint16_t word) override
    {
        sgn_source_write_x87_control(word);
#if defined(__x86_64__)
        _mm_setcsr(source_compatible_mxcsr(_mm_getcsr(), word));
#endif
    }
};
} // namespace
void prepare_source_numeric_win64_429510()
{
    PortableControl native;
    prepare_source_numeric_429510(native);
}
SourceViewportAdmission set_viewport_origin_win64_424bd0(ViewportState &state, std::uint32_t x, std::uint32_t y,
                                                         std::uint16_t expected, SourceViewportObservation *observation)
{
    portable_x87::SourceViewportNativeCall call{expected, 0, 0, observation};
    return static_cast<SourceViewportAdmission>(sgn_source_viewport_424bd0(&state, x, y, &call));
}
} // namespace sgn::retail
