#pragma once
#include "sgn/platform/win32_handles.hpp"
#include <cstdint>

// NEW, porting macOS/Linux (Fase 4.6): the names of d3d.h, d3dtypes.h, ddraw.h and d3d12.h that the
// host's device admission and surfaces use as plain numbers, with the values of the Windows SDK.
// Never included on Windows.
#if defined(_WIN32)
#error d3d_legacy_compat.hpp replaces the DirectX headers outside Windows only
#endif
// D3DTEXTURESTAGESTATETYPE and its values
enum : std::uint32_t
{
    D3DTSS_COLOROP = 1,
    D3DTSS_COLORARG1 = 2,
    D3DTSS_COLORARG2 = 3,
    D3DTSS_ALPHAOP = 4,
    D3DTSS_ALPHAARG1 = 5,
    D3DTSS_ALPHAARG2 = 6,
    D3DTSS_TEXCOORDINDEX = 11,
    D3DTSS_ADDRESSU = 13,
    D3DTSS_ADDRESSV = 14,
    D3DTSS_MAGFILTER = 16,
    D3DTSS_MINFILTER = 17,
    D3DTSS_MIPFILTER = 18,
    D3DTOP_DISABLE = 1,
    D3DTA_CURRENT = 1,
    D3DTA_TEXTURE = 2,
    D3DTADDRESS_WRAP = 1,
    D3DTFG_LINEAR = 2,
    D3DTFN_LINEAR = 2,
    D3DTFP_NONE = 1,
};
// D3DPRIMCAPS
enum : std::uint32_t
{
    D3DPCMPCAPS_NEVER = 0x01,
    D3DPCMPCAPS_LESS = 0x02,
    D3DPCMPCAPS_EQUAL = 0x04,
    D3DPCMPCAPS_LESSEQUAL = 0x08,
    D3DPCMPCAPS_GREATER = 0x10,
    D3DPCMPCAPS_NOTEQUAL = 0x20,
    D3DPCMPCAPS_GREATEREQUAL = 0x40,
    D3DPCMPCAPS_ALWAYS = 0x80,
    D3DPSHADECAPS_COLORGOURAUDRGB = 0x8,
    D3DPSHADECAPS_ALPHAGOURAUDBLEND = 0x4000,
    D3DPTFILTERCAPS_NEAREST = 0x1,
    D3DPTFILTERCAPS_LINEAR = 0x2,
};
struct D3DCOLORVALUE
{
    float r, g, b, a;
};
struct D3DVIEWPORT2
{
    DWORD dwSize, dwX, dwY, dwWidth, dwHeight;
    float dvClipX, dvClipY, dvClipWidth, dvClipHeight, dvMinZ, dvMaxZ;
};
struct D3DMATERIAL
{
    DWORD dwSize;
    D3DCOLORVALUE diffuse, ambient, specular, emissive;
    float power;
    DWORD hTexture, dwRampSize;
};
// D3D12_FORMAT_SUPPORT1 and D3D_FEATURE_LEVEL: what Renderer::device_info reports.
enum : std::uint32_t
{
    D3D12_FORMAT_SUPPORT1_TEXTURE2D = 0x20,
    D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE = 0x200,
    D3D12_FORMAT_SUPPORT1_RENDER_TARGET = 0x4000,
    D3D12_FORMAT_SUPPORT1_BLENDABLE = 0x8000,
    D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL = 0x10000,
    D3D_FEATURE_LEVEL_11_0 = 0xb000,
};
// ddraw.h results (MAKE_DDHRESULT(450), (584), and E_INVALIDARG).
inline constexpr std::uint32_t DDERR_INVALIDPARAMS = 0x80070057u, DDERR_SURFACELOST = 0x887601C2u,
                               DDERR_NOTLOCKED = 0x88760248u;
