#include "sgn/sdr_gamma_d3d12.hpp"
#include "sgn/host_shader_text.hpp"
#include "sgn/host_shader_cache.hpp"
#include "sgn/renderer.hpp"
#include <d3dcompiler.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <limits>
#include <utility>

namespace sgn
{
namespace
{
using Microsoft::WRL::ComPtr;
void checked(HRESULT status, const char *operation)
{
    if (FAILED(status))
        throw GraphicsError(status, operation);
}
D3D12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE type)
{
    D3D12_HEAP_PROPERTIES value{};
    value.Type = type;
    value.CreationNodeMask = value.VisibleNodeMask = 1;
    return value;
}
D3D12_RESOURCE_BARRIER transition(ID3D12Resource &resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {&resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
    return b;
}
// Input and output are explicitly UNORM, never SRGB views. Every input texel
// is loaded once without filtering; its stored 8-bit RGB selects one U16 per
// channel. There is no interpolation between ramp entries. Alpha is retained.
constexpr auto &shader = host_shader_text::gamma; // Fase 4.7: text and variants are shared
using host_shader_text::dithered_text;
// NEW HOST (R23) post anti-aliasing: FXAA 3.11, "quality" algorithm (luma
// edge test, 3x3 edge orientation, two-sided end-of-edge search, sub-pixel
// blend), written for this pass. It reads the resolved UNORM image (display
// gamma values, i.e. perceptual luma) with a bilinear clamp sampler at exact
// pixel centres, and feeds its colour into the SAME exact ramp lookup as the
// plain pass. Alpha is the centre pixel's. Tuning: sub-pixel 0.75, edge
// threshold 0.166, minimum 0.0833, search steps 1,1.5,2,2,2,2,4,8 pixels.
constexpr auto &fxaa_shader = host_shader_text::fxaa;
ComPtr<ID3DBlob> compile_text(const char *text, std::size_t size, const char *name, const char *entry,
                              const char *target)
{
    ComPtr<ID3DBlob> bytecode, errors;
    const auto status = host_shader_cache::compile(text, size, name, nullptr, entry, target,
                                                   D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_WARNINGS_ARE_ERRORS |
                                                       D3DCOMPILE_OPTIMIZATION_LEVEL3,
                                                   0, &bytecode, &errors);
    if (FAILED(status))
        throw GraphicsError(
            status, errors ? std::string(static_cast<const char *>(errors->GetBufferPointer()), errors->GetBufferSize())
                           : "gamma shader compile");
    return bytecode;
}
ComPtr<ID3DBlob> compile(const char *entry, const char *target)
{
    return compile_text(shader, sizeof(shader), "sgn-window-sdr-gamma", entry, target);
}
// Root of the FXAA and dithered passes: the plain pass's SRV table (t0) and
// ramp CBV (b0), plus `constants` root constants (b1) and one bilinear clamp
// sampler (s0).
ComPtr<ID3D12RootSignature> sampled_root(ID3D12Device &device, UINT constants, const char *serialization,
                                         const char *creation)
{
    D3D12_DESCRIPTOR_RANGE texture{};
    texture.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    texture.NumDescriptors = 1;
    D3D12_ROOT_PARAMETER parameters[3]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable = {1, &texture};
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[1].Descriptor.ShaderRegister = 0;
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[2].Constants = {1, 0, constants};
    parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxAnisotropy = 1;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxLOD = 0;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC root{};
    root.NumParameters = 3;
    root.pParameters = parameters;
    root.NumStaticSamplers = 1;
    root.pStaticSamplers = &sampler;
    root.Flags = D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
                 D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
                 D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
    ComPtr<ID3DBlob> serialized, error;
    ComPtr<ID3D12RootSignature> result;
    checked(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &error), serialization);
    checked(device.CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
                                       IID_PPV_ARGS(&result)),
            creation);
    return result;
}
// Shared fixed-function state of both full-screen passes.
D3D12_GRAPHICS_PIPELINE_STATE_DESC fullscreen_state(ID3D12RootSignature &root, ID3DBlob &vs, ID3DBlob &ps)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC state{};
    state.pRootSignature = &root;
    state.VS = {vs.GetBufferPointer(), vs.GetBufferSize()};
    state.PS = {ps.GetBufferPointer(), ps.GetBufferSize()};
    state.SampleMask = (std::numeric_limits<UINT>::max)();
    state.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    state.NumRenderTargets = 1;
    state.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    state.SampleDesc.Count = 1;
    state.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    state.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    state.RasterizerState.DepthClipEnable = TRUE;
    state.DepthStencilState.DepthEnable = FALSE;
    state.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    state.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    state.DepthStencilState.FrontFace = {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
                                         D3D12_COMPARISON_FUNC_ALWAYS};
    state.DepthStencilState.BackFace = state.DepthStencilState.FrontFace;
    auto &blend = state.BlendState.RenderTarget[0];
    blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_ZERO;
    blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    blend.LogicOp = D3D12_LOGIC_OP_NOOP;
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    return state;
}
} // namespace
SdrGammaD3D12::SdrGammaD3D12(ID3D12Device &device) : device_(&device)
{
    D3D12_DESCRIPTOR_RANGE texture{};
    texture.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    texture.NumDescriptors = 1;
    D3D12_ROOT_PARAMETER parameters[2]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable = {1, &texture};
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[1].Descriptor.ShaderRegister = 0;
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC root{};
    root.NumParameters = 2;
    root.pParameters = parameters;
    root.Flags = D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
                 D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
                 D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
    ComPtr<ID3DBlob> serialized, error;
    checked(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &error),
            "gamma root serialization");
    checked(device_->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
                                         IID_PPV_ARGS(&root_)),
            "gamma root");
    const auto vs = compile("vs", "vs_5_0"), ps = compile("ps", "ps_5_0");
    const auto state = fullscreen_state(*root_.Get(), *vs.Get(), *ps.Get());
    checked(device_->CreateGraphicsPipelineState(&state, IID_PPV_ARGS(&pipeline_)), "gamma fullscreen pipeline");
}
SdrGammaVariant SdrGammaD3D12::build_variant(ID3D12Device &device, bool fxaa, bool dither)
{
    if (!fxaa && !dither)
        throw FormatError("the plain gamma pass is not a variant");
    SdrGammaVariant result;
    if (dither)
    {
        // NEW HOST (R27): smooth-gradient variant of the requested pass (8 root constants).
        result.root = sampled_root(device, 8, "smooth gradient gamma root serialization", "smooth gradient gamma root");
        const auto text = fxaa ? dithered_text(fxaa_shader, true) : dithered_text(shader, false);
        const auto name = fxaa ? "sgn-window-fxaa-gamma-smooth" : "sgn-window-sdr-gamma-smooth";
        const auto vs = compile_text(text.c_str(), text.size() + 1, name, "vs", "vs_5_0");
        const auto ps = compile_text(text.c_str(), text.size() + 1, name, "ps", "ps_5_0");
        const auto state = fullscreen_state(*result.root.Get(), *vs.Get(), *ps.Get());
        checked(device.CreateGraphicsPipelineState(&state, IID_PPV_ARGS(&result.pipeline)),
                "smooth gradient gamma fullscreen pipeline");
        return result;
    }
    // NEW HOST (R23): same SRV table and ramp CBV as the plain pass, plus the
    // reciprocal frame size (b1) and one bilinear clamp sampler (s0).
    result.root = sampled_root(device, 4, "FXAA root serialization", "FXAA root");
    const auto vs = compile_text(fxaa_shader, sizeof(fxaa_shader), "sgn-window-fxaa-gamma", "vs", "vs_5_0");
    const auto ps = compile_text(fxaa_shader, sizeof(fxaa_shader), "sgn-window-fxaa-gamma", "ps", "ps_5_0");
    const auto state = fullscreen_state(*result.root.Get(), *vs.Get(), *ps.Get());
    checked(device.CreateGraphicsPipelineState(&state, IID_PPV_ARGS(&result.pipeline)),
            "FXAA gamma fullscreen pipeline");
    return result;
}
bool SdrGammaD3D12::has_variant(bool fxaa, bool dither) const noexcept
{
    if (dither)
        return (fxaa ? fxaa_dither_pipeline_ : dither_pipeline_) != nullptr;
    return !fxaa || fxaa_pipeline_ != nullptr;
}
void SdrGammaD3D12::adopt_variant(bool fxaa, bool dither, SdrGammaVariant variant)
{
    if (!variant.root || !variant.pipeline || (!fxaa && !dither))
        throw FormatError("gamma variant adoption requires a built fxaa/dither variant");
    if (has_variant(fxaa, dither))
        return; // keep the pipeline recorded lists already reference
    auto &root = dither ? (fxaa ? fxaa_dither_root_ : dither_root_) : fxaa_root_;
    auto &pipeline = dither ? (fxaa ? fxaa_dither_pipeline_ : dither_pipeline_) : fxaa_pipeline_;
    root = std::move(variant.root);
    pipeline = std::move(variant.pipeline);
}
void SdrGammaD3D12::prepare(SdrGammaFrame &frame, const D3D12_RESOURCE_DESC &back, const SdrGammaRamp &ramp, bool fxaa,
                            bool dither)
{
    // R28b: normally prebuilt off the render thread and adopted; built here only as a fallback.
    if ((fxaa || dither) && !has_variant(fxaa, dither))
        adopt_variant(fxaa, dither, build_variant(*device_.Get(), fxaa, dither));
    if (back.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || back.Format != DXGI_FORMAT_R8G8B8A8_UNORM ||
        back.SampleDesc.Count != 1 || back.DepthOrArraySize != 1 || back.MipLevels != 1 || !back.Width || !back.Height)
        throw FormatError("gamma pass requires resolved SDR R8G8B8A8_UNORM image");
    if (frame.input)
    {
        const auto d = frame.input->GetDesc();
        if (d.Width != back.Width || d.Height != back.Height)
            throw FormatError("gamma frame cache was not retired on resize");
    }
    else
    {
        SdrGammaFrame next;
        auto description = back;
        description.Flags = D3D12_RESOURCE_FLAG_NONE;
        const auto gpu = heap(D3D12_HEAP_TYPE_DEFAULT);
        checked(device_->CreateCommittedResource(&gpu, D3D12_HEAP_FLAG_NONE, &description,
                                                 D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&next.input)),
                "gamma image copy allocation");
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = 768u * sizeof(std::uint32_t);
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        static_assert((768u * sizeof(std::uint32_t)) % D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT == 0);
        const auto upload = heap(D3D12_HEAP_TYPE_UPLOAD);
        checked(device_->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &buffer,
                                                 D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                 IID_PPV_ARGS(&next.constants)),
                "gamma constants allocation");
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        desc.NumDescriptors = 1;
        desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        checked(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&next.descriptors)), "gamma descriptor heap");
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(next.input.Get(), &srv,
                                          next.descriptors->GetCPUDescriptorHandleForHeapStart());
        frame = std::move(next);
    }
    // Exactly one frame-local upload, overwritten only after its fence. The
    // expanded UINT representation matches uint4[192] without HLSL array padding.
    std::array<std::uint32_t, 768> expanded{};
    for (std::size_t i = 0; i < expanded.size(); ++i)
        expanded[i] = ramp[i];
    void *mapped{};
    D3D12_RANGE no_read{};
    checked(frame.constants->Map(0, &no_read, &mapped), "gamma constants map");
    std::memcpy(mapped, expanded.data(), sizeof(expanded));
    D3D12_RANGE written{0, sizeof(expanded)};
    frame.constants->Unmap(0, &written);
    // NEW HOST (R27): per-channel full scale of the dithered pass (see dithered_text).
    for (unsigned channel = 0; channel < 3; ++channel)
        frame.full_scale[channel] =
            dither ? static_cast<float>(std::clamp<unsigned>(ramp[channel * 256 + 255], 65025u, 65535u)) : 65535.0f;
}
void SdrGammaD3D12::record(ID3D12GraphicsCommandList &list, SdrGammaFrame &frame, ID3D12Resource &back,
                           D3D12_RESOURCE_STATES before, D3D12_CPU_DESCRIPTOR_HANDLE output, unsigned width,
                           unsigned height, bool fxaa, bool dither) const noexcept
{
    // prepare(...) created every pipeline asked for here; record never allocates.
    ID3D12PipelineState *const smooth_pipeline = fxaa ? fxaa_dither_pipeline_.Get() : dither_pipeline_.Get();
    ID3D12RootSignature *const smooth_root = fxaa ? fxaa_dither_root_.Get() : dither_root_.Get();
    const bool smooth = dither && smooth_root != nullptr && smooth_pipeline != nullptr; // NEW HOST (R27)
    const bool smoothing = !smooth && fxaa && fxaa_pipeline_ != nullptr;
    auto b = transition(back, before, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list.ResourceBarrier(1, &b);
    list.CopyResource(frame.input.Get(), &back);
    std::array<D3D12_RESOURCE_BARRIER, 2> ready{
        transition(back, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
        transition(*frame.input.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
    list.ResourceBarrier(static_cast<UINT>(ready.size()), ready.data());
    list.OMSetRenderTargets(1, &output, FALSE, nullptr);
    D3D12_VIEWPORT viewport{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    D3D12_RECT rect{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    list.RSSetViewports(1, &viewport);
    list.RSSetScissorRects(1, &rect);
    list.SetGraphicsRootSignature(smooth ? smooth_root : smoothing ? fxaa_root_.Get() : root_.Get());
    list.SetPipelineState(smooth ? smooth_pipeline : smoothing ? fxaa_pipeline_.Get() : pipeline_.Get());
    ID3D12DescriptorHeap *heaps[]{frame.descriptors.Get()};
    list.SetDescriptorHeaps(1, heaps);
    list.SetGraphicsRootDescriptorTable(0, frame.descriptors->GetGPUDescriptorHandleForHeapStart());
    list.SetGraphicsRootConstantBufferView(1, frame.constants->GetGPUVirtualAddress());
    if (smoothing)
    {
        const float frame_size[4]{1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height), 0.0f, 0.0f};
        list.SetGraphicsRoot32BitConstants(2, 4, frame_size, 0);
    }
    if (smooth)
    {
        const float constants[8]{1.0f / static_cast<float>(width),
                                 1.0f / static_cast<float>(height),
                                 0.0f,
                                 0.0f,
                                 frame.full_scale[0],
                                 frame.full_scale[1],
                                 frame.full_scale[2],
                                 1.0f};
        list.SetGraphicsRoot32BitConstants(2, 8, constants, 0);
    }
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list.DrawInstanced(3, 1, 0, 0);
    b = transition(*frame.input.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    list.ResourceBarrier(1, &b);
}
} // namespace sgn
