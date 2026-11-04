#pragma once
#include "sgn/platform/win32_crt_compat.hpp"

// NEW, porting macOS/Linux (Fase 4.6): the dinput.h structures source_force_feedback.cpp fills, so
// that its source writes stay the same on this platform, where no device ever takes an effect.
// Never included on Windows.
#if defined(_WIN32)
#error dinput_compat.hpp replaces dinput.h outside Windows only
#endif
struct DICONDITION
{
    LONG lOffset, lPositiveCoefficient, lNegativeCoefficient;
    DWORD dwPositiveSaturation, dwNegativeSaturation;
    LONG lDeadBand;
};
struct DIPERIODIC
{
    DWORD dwMagnitude;
    LONG lOffset;
    DWORD dwPhase, dwPeriod;
};
struct DIEFFECT_DX5
{
    DWORD dwSize, dwFlags, dwDuration, dwSamplePeriod, dwGain, dwTriggerButton, dwTriggerRepeatInterval, cAxes;
    DWORD *rgdwAxes;
    LONG *rglDirection;
    void *lpEnvelope;
    DWORD cbTypeSpecificParams;
    void *lpvTypeSpecificParams;
};
struct DIEFFECT : DIEFFECT_DX5
{
    DWORD dwStartDelay;
};
