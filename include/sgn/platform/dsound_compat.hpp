#pragma once
#include "sgn/platform/soft_dsound.hpp"

// NEW, porting macOS/Linux (Fase 3.3c): the dsound.h names, at global scope, for the source
// files that call DirectSound directly (src/source_music_buffer_directsound.cpp) when they are
// built outside Windows on the software DirectSound. Never included on Windows.
#if defined(_WIN32)
#error dsound_compat.hpp replaces dsound.h outside Windows only
#endif
using sgn::platform::dsound::DSBUFFERDESC;
using sgn::platform::dsound::DWORD;
using sgn::platform::dsound::HRESULT;
using sgn::platform::dsound::IDirectSound;
using sgn::platform::dsound::LONG;
using sgn::platform::dsound::WAVEFORMATEX;
// winerror.h
#ifndef FAILED
#define FAILED(hr) (static_cast<::sgn::platform::dsound::HRESULT>(hr) < 0)
#endif
#ifndef SUCCEEDED
#define SUCCEEDED(hr) (static_cast<::sgn::platform::dsound::HRESULT>(hr) >= 0)
#endif
