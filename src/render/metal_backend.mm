#import <Metal/Metal.h>
#include <TargetConditionals.h>
#import <QuartzCore/CAMetalLayer.h>
#include "sgn/render/metal_backend.hpp"
#include "sgn/host_texture_processing.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_metal.h>
#include <algorithm>
#include <cfloat>
#include <cstring>
#include <map>
#include <tuple>
#include <vector>

// MSL of the shaders: host_shader_text.hpp through glslang and SPIRV-Cross (cmake/platform_sdl3.cmake).
#include "sgn_gamma_dither_ps_msl.h"
#include "sgn_gamma_fxaa_dither_ps_msl.h"
#include "sgn_gamma_fxaa_ps_msl.h"
#include "sgn_gamma_ps_msl.h"
#include "sgn_gamma_vs_msl.h"
#include "sgn_polygon_a2c_ps_msl.h"
#include "sgn_polygon_a2c_smooth_ps_msl.h"
#include "sgn_polygon_ps_msl.h"
#include "sgn_polygon_smooth_ps_msl.h"
#include "sgn_polygon_vs_msl.h"
#include "sgn_resolve_ps_msl.h"
#include "sgn_post_bloom_ps_msl.h"
#include "sgn_post_down_ps_msl.h"
#include "sgn_post_fxaa_bloom_ps_msl.h"
#include "sgn_post_fxaa_ps_msl.h"
#include "sgn_post_reduce4_ps_msl.h"
#include "sgn_post_up_ps_msl.h"

// NEW, porting macOS/Linux (Fase 4.7): see include/sgn/render/metal_backend.hpp.
namespace sgn::render
{
namespace
{
constexpr std::uint32_t frames_in_flight = 2;
constexpr NSUInteger vertex_buffer_index = 30; // above the shaders' buffer(0..1)
constexpr MTLPixelFormat depth_format = MTLPixelFormatDepth32Float;
constexpr MTLPixelFormat level_format = MTLPixelFormatRG11B10Float; // as the D3D12 levels
constexpr float bloom_strength = 0.75f;                             // host_bloom_strength of the D3D12 path

id<MTLFunction> function_of(id<MTLDevice> device, const char *source, const char *entry)
{
    NSError *error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:[NSString stringWithUTF8String:source] options:nil error:&error];
    if (!library)
        throw RenderError(std::string("Metal shader: ") + (error ? error.localizedDescription.UTF8String : "unknown error"));
    return [library newFunctionWithName:[NSString stringWithUTF8String:entry]];
}
MTLBlendFactor blend_factor(std::uint32_t d3d) noexcept
{
    switch (d3d)
    {
    case 1: return MTLBlendFactorZero;
    case 2: return MTLBlendFactorOne;
    case 3: return MTLBlendFactorSourceColor;
    case 4: return MTLBlendFactorOneMinusSourceColor;
    case 5: return MTLBlendFactorSourceAlpha;
    case 6: return MTLBlendFactorOneMinusSourceAlpha;
    case 7: return MTLBlendFactorDestinationAlpha;
    case 8: return MTLBlendFactorOneMinusDestinationAlpha;
    case 9: return MTLBlendFactorDestinationColor;
    default: return MTLBlendFactorOneMinusDestinationColor;
    }
}
// As describe_pipeline: colour factors on the alpha channel use their alpha form.
std::uint32_t alpha_blend(std::uint32_t v) noexcept
{
    return v == 3 ? 5 : v == 4 ? 6 : v == 9 ? 7 : v == 10 ? 8 : v;
}
MTLSamplerAddressMode address_mode(std::uint32_t d3d) noexcept
{
    return d3d == 1 ? MTLSamplerAddressModeRepeat : d3d == 2 ? MTLSamplerAddressModeMirrorRepeat : MTLSamplerAddressModeClampToEdge;
}
struct Texture
{
    id<MTLTexture> texture;
    RenderTextureFacts facts;
};
struct Surface
{
    id<MTLTexture> texture;
    RenderExtent extent;
};
struct Geometry
{
    id<MTLBuffer> buffer;
    std::size_t used{};
};
using PipelineId = std::tuple<PolygonPipelineKey, std::uint32_t>; // key, samples

class MetalBackend final : public IOffscreenRenderBackend
{
    SDL_Window *window_{};
    SDL_MetalView view_{};
    CAMetalLayer *layer_{};
    id<MTLDevice> device_;
    id<MTLCommandQueue> queue_;
    dispatch_semaphore_t slots_;
    MTLPixelFormat color_format_;
    id<MTLFunction> polygon_vs_, gamma_vs_;
    std::array<id<MTLFunction>, 4> polygon_ps_, gamma_ps_; // as vulkan_backend.cpp
    id<MTLRenderPipelineState> resolve_;
    // R28: the 3D part of a split frame, the lights on black (resolved), the blur levels 1/4, 1/8,
    // 1/16, 1/8, 1/4 and the passes between them.
    std::array<id<MTLFunction>, 3> composite_ps_; // index: FXAA + 2 * bloom - 1
    std::map<std::pair<std::uint32_t, std::uint32_t>, id<MTLRenderPipelineState>> composite_; // samples, index
    std::array<id<MTLRenderPipelineState>, 3> blur_;                                          // reduce, down, up
    id<MTLTexture> world_, emissive_, emissive_resolved_;
    std::array<id<MTLTexture>, 5> levels_;
    bool world_expected_{}, world_finished_{};
    std::array<id<MTLRenderPipelineState>, 4> gamma_;
    id<MTLSamplerState> bilinear_;
    std::map<PipelineId, id<MTLRenderPipelineState>> pipelines_;
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, id<MTLDepthStencilState>> depth_states_;
    std::map<RenderTexture, Texture> textures_;
    RenderTexture next_texture_{1};
    std::vector<std::pair<PolygonSamplerDesc, id<MTLSamplerState>>> samplers_;
    RenderTexture blank_{};
    std::map<RenderSurface, Surface> surfaces_;
    RenderSurface next_surface_{1};
    id<MTLTexture> scene_, scene_samples_, depth_, target_;
    RenderExtent scene_extent_{}, target_extent_{}, completed_{};
    std::uint32_t scene_sample_count_{1}, depth_samples_{1};
    RenderQuality quality_{};
    std::array<Geometry, frames_in_flight> geometry_;
    std::uint32_t slot_{};
    // The open frame.
    id<MTLCommandBuffer> command_;
    id<MTLRenderCommandEncoder> encoder_;
    id<CAMetalDrawable> drawable_;
    RenderExtent frame_extent_{};
    RenderSurface destination_{};
    std::uint32_t frame_samples_{1};
    bool recording_{}, gamma_frame_{}, vsync_{true};
    std::vector<std::uint8_t> pixels_;

    id<MTLRenderPipelineState> make_fullscreen(id<MTLFunction> pixel, MTLPixelFormat format, std::uint32_t samples = 1,
                                               bool add = false)
    {
        MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = gamma_vs_;
        d.fragmentFunction = pixel;
        d.rasterSampleCount = samples;
        d.colorAttachments[0].pixelFormat = format;
        if (add)
        {
            auto *color = d.colorAttachments[0];
            color.blendingEnabled = YES;
            color.sourceRGBBlendFactor = color.sourceAlphaBlendFactor = MTLBlendFactorOne;
            color.destinationRGBBlendFactor = color.destinationAlphaBlendFactor = MTLBlendFactorOne;
        }
        NSError *error = nil;
        id<MTLRenderPipelineState> state = [device_ newRenderPipelineStateWithDescriptor:d error:&error];
        if (!state)
            throw RenderError(std::string("Metal pipeline: ") + error.localizedDescription.UTF8String);
        return state;
    }
    id<MTLRenderPipelineState> pipeline(const PolygonPipelineKey &key)
    {
        const PipelineId id_{key, frame_samples_};
        if (const auto found = pipelines_.find(id_); found != pipelines_.end())
            return found->second;
        MTLVertexDescriptor *input = [MTLVertexDescriptor new];
        const MTLVertexFormat formats[4]{MTLVertexFormatFloat4, MTLVertexFormatUInt, MTLVertexFormatUInt, MTLVertexFormatFloat4};
        const NSUInteger offsets[4]{0, 16, 20, 24}; // FVF 0x2C4: XYZRHW, diffuse, specular, two UV pairs
        for (NSUInteger i = 0; i < 4; ++i)
        {
            input.attributes[i].format = formats[i];
            input.attributes[i].offset = offsets[i];
            input.attributes[i].bufferIndex = vertex_buffer_index;
        }
        input.layouts[vertex_buffer_index].stride = 40;
        MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = polygon_vs_;
        d.fragmentFunction = polygon_ps_[key.alpha_to_coverage + 2u * key.smooth_magnification];
        d.vertexDescriptor = input;
        d.rasterSampleCount = frame_samples_;
        d.alphaToCoverageEnabled = key.alpha_to_coverage != 0;
        d.depthAttachmentPixelFormat = depth_format;
        auto *color = d.colorAttachments[0];
        color.pixelFormat = color_format_;
        color.blendingEnabled = key.blend_enabled != 0;
        color.sourceRGBBlendFactor = blend_factor(key.source);
        color.destinationRGBBlendFactor = blend_factor(key.destination);
        color.sourceAlphaBlendFactor = blend_factor(alpha_blend(key.source));
        color.destinationAlphaBlendFactor = blend_factor(alpha_blend(key.destination));
        NSError *error = nil;
        id<MTLRenderPipelineState> state = [device_ newRenderPipelineStateWithDescriptor:d error:&error];
        if (!state)
            throw RenderError(std::string("Metal pipeline: ") + error.localizedDescription.UTF8String);
        pipelines_.emplace(id_, state);
        return state;
    }
    id<MTLDepthStencilState> depth_state(const PolygonPipelineKey &key)
    {
        const auto id_ = std::make_tuple(key.z, key.zwrite, key.zfunc);
        if (const auto found = depth_states_.find(id_); found != depth_states_.end())
            return found->second;
        MTLDepthStencilDescriptor *d = [MTLDepthStencilDescriptor new];
        // D3D 1..8 = NEVER..ALWAYS, Metal 0..7, with the same order.
        d.depthCompareFunction = key.z ? MTLCompareFunction(key.zfunc - 1) : MTLCompareFunctionAlways;
        d.depthWriteEnabled = key.z && key.zwrite;
        id<MTLDepthStencilState> state = [device_ newDepthStencilStateWithDescriptor:d];
        depth_states_.emplace(id_, state);
        return state;
    }
    id<MTLSamplerState> sampler(const PolygonSamplerDesc &desc)
    {
        for (const auto &[known, state] : samplers_)
            if (known == desc)
                return state;
        MTLSamplerDescriptor *d = [MTLSamplerDescriptor new];
        d.magFilter = desc.mag_linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        d.minFilter = desc.min_linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        d.mipFilter = desc.mip_linear ? MTLSamplerMipFilterLinear : MTLSamplerMipFilterNearest;
        d.sAddressMode = address_mode(desc.address_u);
        d.tAddressMode = address_mode(desc.address_v);
        d.rAddressMode = MTLSamplerAddressModeClampToEdge;
        d.maxAnisotropy = desc.anisotropic ? desc.max_anisotropy : 1; // Metal has no LOD bias on a sampler
        d.lodMinClamp = 0.0f;
        d.lodMaxClamp = desc.single_level ? 0.0f : FLT_MAX;
        id<MTLSamplerState> state = [device_ newSamplerStateWithDescriptor:d];
        samplers_.emplace_back(desc, state);
        return state;
    }
    id<MTLTexture> make_target(RenderExtent extent, MTLPixelFormat format, std::uint32_t samples, MTLTextureUsage usage,
                               MTLStorageMode storage)
    {
        MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                     width:extent.width
                                                                                    height:extent.height
                                                                                 mipmapped:NO];
        d.textureType = samples > 1 ? MTLTextureType2DMultisample : MTLTextureType2D;
        d.sampleCount = samples;
        d.usage = usage;
        d.storageMode = storage;
        return [device_ newTextureWithDescriptor:d];
    }
    void require_depth(RenderExtent extent, std::uint32_t samples)
    {
        if (depth_ && depth_.width == extent.width && depth_.height == extent.height && depth_samples_ == samples)
            return;
        depth_ = make_target(extent, depth_format, samples, MTLTextureUsageRenderTarget, MTLStorageModePrivate);
        depth_samples_ = samples;
    }
    void require_scene(RenderExtent extent)
    {
        constexpr MTLTextureUsage usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        if (scene_extent_ != extent)
        {
            scene_ = make_target(extent, color_format_, 1, usage, MTLStorageModePrivate);
            scene_samples_ = nil;
            scene_extent_ = extent;
        }
        if (quality_.samples > 1 && (!scene_samples_ || scene_sample_count_ != quality_.samples))
        {
            scene_samples_ = make_target(extent, color_format_, quality_.samples, usage, MTLStorageModePrivate);
            scene_sample_count_ = quality_.samples;
        }
    }
    void require_target(RenderExtent extent)
    {
        if (target_ && target_extent_ == extent)
            return;
        target_ = make_target(extent, color_format_, 1,
                              MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModeShared);
        target_extent_ = extent;
    }
    // A frame slot is free: at most frames_in_flight command buffers are on their way.
    void begin_command()
    {
        dispatch_semaphore_wait(slots_, DISPATCH_TIME_FOREVER);
        command_ = [queue_ commandBuffer];
        dispatch_semaphore_t slots = slots_;
        [command_ addCompletedHandler:^(id<MTLCommandBuffer>) {
          dispatch_semaphore_signal(slots);
        }];
        geometry_[slot_].used = 0;
    }
    void finish_command()
    {
        [command_ commit];
        slot_ = (slot_ + 1) % frames_in_flight;
    }
    id<MTLRenderCommandEncoder> pass(id<MTLTexture> color, MTLLoadAction load, RenderColor clear, id<MTLTexture> depth,
                                     double clear_depth, MTLLoadAction depth_load = MTLLoadActionClear,
                                     MTLStoreAction depth_store = MTLStoreActionDontCare, id<MTLTexture> resolved = nil)
    {
        MTLRenderPassDescriptor *d = [MTLRenderPassDescriptor renderPassDescriptor];
        d.colorAttachments[0].texture = color;
        d.colorAttachments[0].loadAction = load;
        d.colorAttachments[0].storeAction = MTLStoreActionStore;
        d.colorAttachments[0].clearColor = MTLClearColorMake(clear[0], clear[1], clear[2], clear[3]);
        if (resolved)
        {
            d.colorAttachments[0].resolveTexture = resolved;
            d.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
        }
        if (depth)
        {
            d.depthAttachment.texture = depth;
            d.depthAttachment.loadAction = depth_load;
            d.depthAttachment.storeAction = depth_store;
            d.depthAttachment.clearDepth = clear_depth;
        }
        return [command_ renderCommandEncoderWithDescriptor:d];
    }
    bool acquire_drawable(RenderExtent extent)
    {
        if (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED)
            return false;
        layer_.drawableSize = CGSizeMake(extent.width, extent.height);
        drawable_ = [layer_ nextDrawable];
        return drawable_ != nil;
    }
    void read_back_target()
    {
        [command_ commit];
        [command_ waitUntilCompleted];
        slot_ = (slot_ + 1) % frames_in_flight;
        const auto extent = target_extent_;
        pixels_.resize(std::size_t(extent.width) * extent.height * 4);
        [target_ getBytes:pixels_.data()
              bytesPerRow:extent.width * 4
               fromRegion:MTLRegionMake2D(0, 0, extent.width, extent.height)
              mipmapLevel:0];
        completed_ = extent;
    }
    void present_or_read()
    {
        if (window_)
        {
            [command_ presentDrawable:drawable_];
            drawable_ = nil;
            finish_command();
        }
        else
            read_back_target();
    }
    void fullscreen(id<MTLRenderCommandEncoder> e, id<MTLRenderPipelineState> state)
    {
        [e setRenderPipelineState:state];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e endEncoding];
    }
    // R27: every pixel of the MSAA image, averaged in linear light, into `target`.
    void resolve_into(id<MTLTexture> target)
    {
        id<MTLRenderCommandEncoder> e = pass(target, MTLLoadActionDontCare, {}, nil, 0);
        const std::array<std::uint32_t, 8> count{quality_.samples};
        [e setFragmentBytes:count.data() length:32 atIndex:0];
        [e setFragmentTexture:scene_samples_ atIndex:0];
        fullscreen(e, resolve_);
    }
    void draw_plan(const PolygonFramePlan &plan, const PolygonCanvas &canvas,
                   const std::function<RenderTexture(std::uint32_t)> &texture, const PolygonRasterQuality &quality)
    {
        if (plan.draws.empty())
            return;
        auto &frame = geometry_[slot_];
        const std::size_t vertex_bytes = plan.vertices * 40, index_at = (vertex_bytes + 3) & ~std::size_t(3);
        const std::size_t bytes = std::max<std::size_t>(index_at + plan.indices * 4, 4);
        std::size_t base = (frame.used + 15) & ~std::size_t(15);
        if (!frame.buffer || base + bytes > frame.buffer.length)
        {
            // The command buffer keeps the old buffer for the draws already encoded.
            frame.buffer = [device_ newBufferWithLength:std::max<std::size_t>(bytes * 2, 1 << 20)
                                                options:MTLResourceStorageModeShared | MTLResourceCPUCacheModeWriteCombined];
            base = 0;
        }
        auto *mapped = static_cast<std::byte *>(frame.buffer.contents) + base;
        (void)write_polygon_geometry(plan.draws, mapped, reinterpret_cast<std::uint32_t *>(mapped + index_at), canvas.offset_x,
                                     canvas.offset_y);
        frame.used = base + bytes;
        const MTLViewport viewport{canvas.viewport_x, canvas.viewport_y, canvas.viewport_width, canvas.viewport_height, 0.0, 1.0};
        [encoder_ setViewport:viewport];
        [encoder_ setVertexBuffer:frame.buffer offset:base atIndex:vertex_buffer_index];
        PolygonSamplerDesc inactive;
        inactive.address_u = inactive.address_v = 3;
        inactive.single_level = true;
        id<MTLTexture> blank_texture = textures_.at(blank_).texture;
        id<MTLSamplerState> blank_sampler = sampler(inactive);
        for (const auto &d : plan.draws)
        {
            std::array<id<MTLTexture>, 2> views{blank_texture, blank_texture};
            std::array<id<MTLSamplerState>, 2> states{blank_sampler, blank_sampler};
            for (unsigned stage = 0; stage < 2; ++stage)
                if (d.textures[stage])
                {
                    const auto &found = find(texture(d.textures[stage]));
                    views[stage] = found.texture;
                    states[stage] = sampler(resolve_polygon_sampler(*d.samplers[stage], quality, found.facts.levels));
                }
            auto key = d.pipeline;
            key.alpha_to_coverage = quality.alpha_to_coverage && frame_samples_ > 1 && d.coverage_capable ? 1u : 0u;
            key.smooth_magnification = quality.smooth_magnification && d.smooth_capable && !d.screen_flat ? 1u : 0u;
            [encoder_ setRenderPipelineState:pipeline(key)];
            [encoder_ setDepthStencilState:depth_state(key)];
            // D3D7 CULL: 1 none, 2 clockwise, 3 counter-clockwise triangles are removed (as seen on screen).
            [encoder_ setCullMode:key.cull == 1 ? MTLCullModeNone : MTLCullModeBack];
            [encoder_ setFrontFacingWinding:key.cull == 2 ? MTLWindingCounterClockwise : MTLWindingClockwise];
            [encoder_ setVertexBytes:d.constants.data() length:96 atIndex:0];
            [encoder_ setFragmentBytes:d.constants.data() length:96 atIndex:0];
            [encoder_ setFragmentTexture:views[0] atIndex:0];
            [encoder_ setFragmentTexture:views[1] atIndex:1];
            [encoder_ setFragmentSamplerState:states[0] atIndex:2];
            [encoder_ setFragmentSamplerState:states[1] atIndex:3];
            const auto primitive = d.type == 2 ? MTLPrimitiveTypeLine : d.type == 5 ? MTLPrimitiveTypeTriangleStrip : MTLPrimitiveTypeTriangle;
            if (d.uses_indices)
            {
                if (d.index_count)
                    [encoder_ drawIndexedPrimitives:primitive
                                         indexCount:d.index_count
                                          indexType:MTLIndexTypeUInt32
                                        indexBuffer:frame.buffer
                                  indexBufferOffset:base + index_at + d.first_index * 4];
            }
            else if (!d.source->vertices.empty())
                [encoder_ drawPrimitives:primitive vertexStart:d.first_vertex vertexCount:d.source->vertices.size()];
        }
    }
    const Texture &find(RenderTexture id) const
    {
        const auto found = textures_.find(id);
        if (found == textures_.end())
            throw RenderError("unknown render texture");
        return found->second;
    }
    const Surface &surface(RenderSurface id) const
    {
        const auto found = surfaces_.find(id);
        if (found == surfaces_.end())
            throw RenderError("unknown surface");
        return found->second;
    }
    void create()
    {
        device_ = MTLCreateSystemDefaultDevice();
        if (!device_)
            throw RenderError("no Metal device");
        queue_ = [device_ newCommandQueue];
        slots_ = dispatch_semaphore_create(frames_in_flight);
        polygon_vs_ = function_of(device_, sgn_polygon_vs_msl, "vs");
        gamma_vs_ = function_of(device_, sgn_gamma_vs_msl, "vs");
        polygon_ps_ = {function_of(device_, sgn_polygon_ps_msl, "ps"), function_of(device_, sgn_polygon_a2c_ps_msl, "ps"),
                       function_of(device_, sgn_polygon_smooth_ps_msl, "ps"),
                       function_of(device_, sgn_polygon_a2c_smooth_ps_msl, "ps")};
        gamma_ps_ = {function_of(device_, sgn_gamma_ps_msl, "ps"), function_of(device_, sgn_gamma_fxaa_ps_msl, "ps"),
                     function_of(device_, sgn_gamma_dither_ps_msl, "ps"), function_of(device_, sgn_gamma_fxaa_dither_ps_msl, "ps")};
        for (std::size_t i = 0; i < gamma_.size(); ++i)
            gamma_[i] = make_fullscreen(gamma_ps_[i], color_format_);
        resolve_ = make_fullscreen(function_of(device_, sgn_resolve_ps_msl, "ps"), color_format_);
        composite_ps_ = {function_of(device_, sgn_post_fxaa_ps_msl, "composite"),
                         function_of(device_, sgn_post_bloom_ps_msl, "composite"),
                         function_of(device_, sgn_post_fxaa_bloom_ps_msl, "composite")};
        blur_ = {make_fullscreen(function_of(device_, sgn_post_reduce4_ps_msl, "reduce4"), level_format),
                 make_fullscreen(function_of(device_, sgn_post_down_ps_msl, "down"), level_format),
                 make_fullscreen(function_of(device_, sgn_post_up_ps_msl, "up"), level_format)};
        MTLSamplerDescriptor *clamp = [MTLSamplerDescriptor new];
        clamp.magFilter = clamp.minFilter = MTLSamplerMinMagFilterLinear;
        clamp.sAddressMode = clamp.tAddressMode = MTLSamplerAddressModeClampToEdge;
        bilinear_ = [device_ newSamplerStateWithDescriptor:clamp];
        // An inactive stage still needs a valid texture: one white texel, never read by the shader.
        const std::uint16_t white = 0xFFFF;
        blank_ = upload_texture(1, 1, std::span(&white, 1), {});
    }

  public:
    MetalBackend() : color_format_(MTLPixelFormatRGBA8Unorm)
    {
        create();
    }
    explicit MetalBackend(SDL_Window *window) : window_(window), color_format_(MTLPixelFormatBGRA8Unorm)
    {
        if (!window_ || !(SDL_GetWindowFlags(window_) & SDL_WINDOW_METAL))
            throw RenderError("the Metal window backend needs an SDL window created with SDL_WINDOW_METAL");
        view_ = SDL_Metal_CreateView(window_);
        if (!view_)
            throw RenderError(std::string("SDL_Metal_CreateView: ") + SDL_GetError());
        layer_ = (__bridge CAMetalLayer *)SDL_Metal_GetLayer(view_);
        create();
        layer_.device = device_;
        layer_.pixelFormat = color_format_;
        layer_.framebufferOnly = NO; // surfaces reach the drawable through a copy
#if !TARGET_OS_IPHONE
        layer_.displaySyncEnabled = YES;
#endif // iOS presents in step with the display always (no displaySyncEnabled)
    }
    ~MetalBackend() override
    {
        id<MTLCommandBuffer> last = [queue_ commandBuffer];
        [last commit];
        [last waitUntilCompleted];
        for (std::uint32_t i = 0; i < frames_in_flight; ++i)
            dispatch_semaphore_wait(slots_, DISPATCH_TIME_FOREVER);
        for (std::uint32_t i = 0; i < frames_in_flight; ++i)
            dispatch_semaphore_signal(slots_);
        if (view_)
            SDL_Metal_DestroyView(view_);
    }
    RenderBackendInfo info() const override
    {
        return {"Metal", device_.name.UTF8String, "Metal", 0};
    }
    RenderExtent display_extent() const override
    {
        if (!window_)
            return target_extent_;
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        return {std::uint32_t(std::max(w, 0)), std::uint32_t(std::max(h, 0))};
    }
    void set_vsync(bool enabled) override
    {
        vsync_ = enabled;
#if !TARGET_OS_IPHONE
        if (layer_)
            layer_.displaySyncEnabled = enabled;
#endif
    }
    std::uint32_t apply_quality(const RenderQuality &quality) override
    {
        if (recording_)
            throw RenderError("apply_quality inside a frame");
        quality_ = quality;
        quality_.samples = 1;
        for (std::uint32_t samples = 8; samples > 1; samples /= 2)
            if (samples <= quality.samples && [device_ supportsTextureSampleCount:samples])
            {
                quality_.samples = samples;
                break;
            }
        return quality_.samples;
    }
    bool begin_frame(RenderExtent target, RenderColor clear) override
    {
        @autoreleasepool
        {
            if (recording_)
                throw RenderError("begin_frame while a frame is open");
            if (target.width == 0 || target.height == 0)
                return false;
            if (window_)
            {
                if (!acquire_drawable(target))
                    return false;
            }
            else
                require_target(target);
            require_depth(target, 1);
            begin_command();
            frame_extent_ = target;
            frame_samples_ = 1;
            encoder_ = pass(window_ ? drawable_.texture : target_, MTLLoadActionClear, clear, depth_, 1.0);
            recording_ = true;
            gamma_frame_ = false;
            return true;
        }
    }
    void end_frame() override
    {
        @autoreleasepool
        {
            if (!recording_ || gamma_frame_)
                throw RenderError("end_frame without begin_frame");
            recording_ = false;
            [encoder_ endEncoding];
            encoder_ = nil;
            present_or_read();
        }
    }
    RenderTexture upload_texture(std::uint32_t width, std::uint32_t height, std::span<const std::uint16_t> pixels,
                                 const PolygonTextureProfile &profile) override
    {
        @autoreleasepool
        {
            if (recording_)
                throw RenderError("upload_texture inside a frame");
            if (width == 0 || height == 0 || width > 16384 || height > 16384 || pixels.size() != std::size_t(width) * height)
                throw RenderError("polygon A1R5G5B5 upload dimensions");
            const bool wide = profile.high_precision;
            const host_texture_processing::Shape shape{profile.edge_fix, wide, profile.mipmaps};
            const auto request = host_texture_processing::request_for(shape, width, height);
            const auto levels = request.levels;
            const auto prepared = host_texture_processing::prepare(width, height, pixels, request);
            if (prepared && !wide && !prepared->edge_fixed.empty())
                pixels = prepared->edge_fixed;
            // BGR5A1Unorm has the bit layout of Vulkan's A1R5G5B5 and D3D's B5G5R5A1: A15, R14..10, G9..5, B4..0.
            MTLTextureDescriptor *d = [MTLTextureDescriptor
                texture2DDescriptorWithPixelFormat:wide ? MTLPixelFormatBGRA8Unorm : MTLPixelFormatBGR5A1Unorm
                                             width:width
                                            height:height
                                         mipmapped:NO];
            d.mipmapLevelCount = levels;
            d.usage = MTLTextureUsageShaderRead;
            d.storageMode = MTLStorageModeShared; // a new texture: no frame can be reading it yet
            id<MTLTexture> texture = [device_ newTextureWithDescriptor:d];
            const std::size_t texel = wide ? 4 : 2;
            for (std::uint32_t level = 0; level < levels; ++level)
            {
                const auto w = std::max(width >> level, 1u), h = std::max(height >> level, 1u);
                const void *data = wide ? static_cast<const void *>(prepared->wide[level].data())
                                        : (level == 0 ? static_cast<const void *>(pixels.data())
                                                      : static_cast<const void *>(prepared->mips[level - 1].data()));
                [texture replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:level withBytes:data bytesPerRow:w * texel];
            }
            const auto id_ = next_texture_++;
            textures_.emplace(id_, Texture{texture, {width, height, levels, wide}});
            return id_;
        }
    }
    RenderTextureFacts texture_facts(RenderTexture texture) const override
    {
        return find(texture).facts;
    }
    // Command buffers retain what they use: dropping the reference is all there is.
    void destroy_texture(RenderTexture texture) override
    {
        (void)find(texture);
        textures_.erase(texture);
    }
    void draw(const PolygonFramePlan &plan, const std::function<RenderTexture(std::uint32_t)> &texture,
              const PolygonRasterQuality &quality) override
    {
        if (!recording_)
            throw RenderError("draw outside a frame");
        PolygonCanvas canvas;
        canvas.canvas_width = canvas.viewport_width = float(frame_extent_.width);
        canvas.canvas_height = canvas.viewport_height = float(frame_extent_.height);
        draw_on_canvas(plan, canvas, texture, quality);
    }
    void draw_on_canvas(const PolygonFramePlan &plan, const PolygonCanvas &canvas,
                        const std::function<RenderTexture(std::uint32_t)> &texture,
                        const PolygonRasterQuality &quality) override
    {
        @autoreleasepool
        {
            if (!recording_)
                throw RenderError("draw outside a frame");
            draw_plan(plan, canvas, texture, quality);
        }
    }
    RenderSurface create_surface(RenderExtent extent) override
    {
        if (extent.width == 0 || extent.height == 0)
            throw RenderError("a surface needs a size");
        const auto id_ = next_surface_++;
        surfaces_.emplace(id_, Surface{make_target(extent, color_format_, 1, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead,
                                                   MTLStorageModePrivate),
                                       extent});
        return id_;
    }
    void destroy_surface(RenderSurface id) override
    {
        if (recording_)
            throw RenderError("destroy_surface inside a frame");
        (void)surface(id);
        surfaces_.erase(id);
    }
    bool begin_gamma_frame(RenderSurface destination, RenderExtent target) override
    {
        @autoreleasepool
        {
            if (recording_)
                throw RenderError("begin_gamma_frame while a frame is open");
            if (target.width == 0 || target.height == 0)
                return false;
            if (destination)
            {
                if (surface(destination).extent != target)
                    throw RenderError("frame size differs from its surface");
            }
            else if (window_)
            {
                if (!acquire_drawable(target))
                    return false;
            }
            else
                require_target(target);
            require_scene(target);
            require_depth(target, quality_.samples);
            begin_command();
            frame_extent_ = target;
            frame_samples_ = quality_.samples;
            encoder_ = pass(quality_.samples > 1 ? scene_samples_ : scene_, MTLLoadActionClear, {0, 0, 0, 1}, depth_, 0.0,
                            MTLLoadActionClear, world_expected_ ? MTLStoreActionStore : MTLStoreActionDontCare);
            recording_ = gamma_frame_ = true;
            destination_ = destination;
            return true;
        }
    }
    void expect_world_end(bool) override
    {
        world_expected_ = true;
    }
    void require_light_targets()
    {
        constexpr MTLTextureUsage usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        if (emissive_ && emissive_.width == frame_extent_.width && emissive_.height == frame_extent_.height &&
            emissive_.sampleCount == quality_.samples)
            return;
        emissive_ = make_target(frame_extent_, color_format_, quality_.samples, usage, MTLStorageModePrivate);
        emissive_resolved_ =
            quality_.samples > 1 ? make_target(frame_extent_, color_format_, 1, usage, MTLStorageModePrivate) : nil;
        const auto reduced = [](std::uint32_t size, std::uint32_t factor) {
            return std::max(1u, (size + factor - 1) / factor);
        };
        const RenderExtent quarter{reduced(frame_extent_.width, 4), reduced(frame_extent_.height, 4)};
        const RenderExtent eighth{reduced(quarter.width, 2), reduced(quarter.height, 2)};
        const RenderExtent sixteenth{reduced(quarter.width, 4), reduced(quarter.height, 4)};
        const std::array<RenderExtent, 5> extents{quarter, eighth, sixteenth, eighth, quarter};
        for (std::size_t i = 0; i < levels_.size(); ++i)
            levels_[i] = make_target(extents[i], level_format, 1, usage, MTLStorageModePrivate);
    }
    // One level of the blur, from `image` and (up) the same-level reduction `extra`.
    void level_pass(std::size_t pipeline, std::size_t level, id<MTLTexture> image, id<MTLTexture> extra)
    {
        id<MTLTexture> target = levels_[level];
        const std::array<float, 8> constants{1.0f / float(target.width),
                                             1.0f / float(target.height),
                                             1.0f / float(image.width),
                                             1.0f / float(image.height),
                                             extra ? 1.0f / float(extra.width) : 0.0f,
                                             extra ? 1.0f / float(extra.height) : 0.0f,
                                             0.0f,
                                             0.0f};
        id<MTLRenderCommandEncoder> e = pass(target, MTLLoadActionDontCare, {}, nil, 0);
        [e setFragmentBytes:constants.data() length:32 atIndex:0];
        [e setFragmentTexture:image atIndex:0];
        [e setFragmentTexture:extra ? extra : image atIndex:1];
        [e setFragmentSamplerState:bilinear_ atIndex:2];
        fullscreen(e, blur_[pipeline]);
    }
    // The lights on black against the frame's depth, blurred into levels_[4].
    void record_bloom(std::span<const RenderLights> lights, const PolygonCanvas &canvas,
                      const PolygonRasterQuality &quality)
    {
        require_light_targets();
        encoder_ = pass(emissive_, MTLLoadActionClear, {0, 0, 0, 0}, depth_, 0.0, MTLLoadActionLoad, MTLStoreActionStore,
                        emissive_resolved_);
        for (const auto &light : lights)
            draw_plan(*light.plan, canvas, light.texture, quality);
        [encoder_ endEncoding];
        encoder_ = nil;
        level_pass(0, 0, emissive_resolved_ ? emissive_resolved_ : emissive_, nil);
        level_pass(1, 1, levels_[0], nil);
        level_pass(1, 2, levels_[1], nil);
        level_pass(2, 3, levels_[2], levels_[1]);
        level_pass(2, 4, levels_[3], levels_[0]);
    }
    // R28: bloom draws the lights and blurs them; FXAA reads the 3D part from world_ and writes every
    // sample of the drawn image, bloom alone adds to it. The frame goes on there with its depth.
    void finish_world(bool fxaa, std::span<const RenderLights> lights, const PolygonCanvas &canvas,
                      const PolygonRasterQuality &quality) override
    {
        @autoreleasepool
        {
            if (!recording_ || !gamma_frame_ || !world_expected_)
                throw RenderError("finish_world without an announced gamma frame");
            [encoder_ endEncoding];
            encoder_ = nil;
            world_finished_ = true;
            id<MTLTexture> drawn = quality_.samples > 1 ? scene_samples_ : scene_;
            const bool bloom = !lights.empty();
            if (bloom)
                record_bloom(lights, canvas, quality);
            if (fxaa)
            {
                if (!world_ || world_.width != frame_extent_.width || world_.height != frame_extent_.height)
                    world_ = make_target(frame_extent_, color_format_, 1,
                                         MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate);
                if (quality_.samples > 1)
                    resolve_into(world_);
                else
                {
                    id<MTLBlitCommandEncoder> blit = [command_ blitCommandEncoder];
                    [blit copyFromTexture:scene_ toTexture:world_];
                    [blit endEncoding];
                }
            }
            if (fxaa || bloom)
            {
                const std::uint32_t index = (fxaa ? 1u : 0u) + (bloom ? 2u : 0u) - 1u;
                auto &state = composite_[{quality_.samples, index}];
                if (!state)
                    state = make_fullscreen(composite_ps_[index], color_format_, quality_.samples, !fxaa);
                id<MTLTexture> glow = bloom ? levels_[4] : world_;
                const float rcp_x = 1.0f / float(frame_extent_.width), rcp_y = 1.0f / float(frame_extent_.height);
                const std::array<float, 8> constants{rcp_x,
                                                     rcp_y,
                                                     rcp_x,
                                                     rcp_y,
                                                     1.0f / float(glow.width),
                                                     1.0f / float(glow.height),
                                                     bloom_strength / 3.0f,
                                                     0.0f};
                id<MTLRenderCommandEncoder> e = pass(drawn, fxaa ? MTLLoadActionDontCare : MTLLoadActionLoad, {}, nil, 0);
                [e setFragmentBytes:constants.data() length:32 atIndex:0];
                [e setFragmentTexture:fxaa ? world_ : glow atIndex:0];
                [e setFragmentTexture:glow atIndex:1];
                [e setFragmentSamplerState:bilinear_ atIndex:2];
                fullscreen(e, state);
            }
            encoder_ = pass(drawn, MTLLoadActionLoad, {}, depth_, 0.0, MTLLoadActionLoad);
        }
    }
    void end_gamma_frame(const SdrGammaRamp &ramp) override
    {
        @autoreleasepool
        {
            if (!recording_ || !gamma_frame_)
                throw RenderError("end_gamma_frame without begin_gamma_frame");
            recording_ = gamma_frame_ = false;
            [encoder_ endEncoding];
            encoder_ = nil;
            if (quality_.samples > 1)
                resolve_into(scene_);
            id<MTLTexture> out = destination_ ? surface(destination_).texture : window_ ? drawable_.texture : target_;
            id<MTLRenderCommandEncoder> e = pass(out, MTLLoadActionDontCare, {}, nil, 0);
            std::array<std::uint32_t, 768> words;
            for (std::size_t i = 0; i < words.size(); ++i)
                words[i] = ramp[i];
            // The Frame cbuffer, as vulkan_backend.cpp: pixel size and the dithered store's full scale.
            std::array<float, 8> frame{1.0f / float(frame_extent_.width), 1.0f / float(frame_extent_.height), 0.0f, 0.0f, 65535.0f,
                                       65535.0f,                         65535.0f,                          1.0f};
            if (quality_.smooth_gradients)
                for (unsigned channel = 0; channel < 3; ++channel)
                    frame[4 + channel] = float(std::clamp<unsigned>(ramp[channel * 256 + 255], 65025u, 65535u));
            [e setFragmentBytes:frame.data() length:32 atIndex:0];
            [e setFragmentBytes:words.data() length:sizeof(words) atIndex:1];
            [e setFragmentTexture:scene_ atIndex:0];
            [e setFragmentSamplerState:bilinear_ atIndex:2];
            const bool fxaa = quality_.fxaa && !world_finished_;
            fullscreen(e, gamma_[(fxaa ? 1u : 0u) + (quality_.smooth_gradients ? 2u : 0u)]);
            world_expected_ = world_finished_ = false;
            if (destination_)
                finish_command();
            else
                present_or_read();
        }
    }
    bool present_surface(RenderSurface shown) override
    {
        @autoreleasepool
        {
            if (recording_)
                throw RenderError("present_surface inside a frame");
            const auto &source = surface(shown);
            if (window_)
            {
                if (!acquire_drawable(source.extent))
                    return false;
            }
            else
                require_target(source.extent);
            begin_command();
            id<MTLBlitCommandEncoder> blit = [command_ blitCommandEncoder];
            [blit copyFromTexture:source.texture toTexture:window_ ? drawable_.texture : target_];
            [blit endEncoding];
            present_or_read();
            return true;
        }
    }
    std::vector<std::uint8_t> read_back() const override
    {
        return pixels_;
    }
    RenderExtent read_back_extent() const override
    {
        return completed_;
    }
    std::vector<std::uint8_t> read_texture(RenderTexture id, std::uint32_t level) override
    {
        if (recording_)
            throw RenderError("read_texture inside a frame");
        const auto &texture = find(id);
        if (level >= texture.facts.levels)
            throw RenderError("texture level out of range");
        const auto w = std::max(texture.facts.width >> level, 1u), h = std::max(texture.facts.height >> level, 1u);
        const std::size_t texel = texture.facts.wide ? 4 : 2;
        std::vector<std::uint8_t> bytes(std::size_t(w) * h * texel);
        [texture.texture getBytes:bytes.data()
                      bytesPerRow:w * texel
                       fromRegion:MTLRegionMake2D(0, 0, w, h)
                      mipmapLevel:level];
        return bytes;
    }
    std::size_t prepare_sampler(const PolygonSamplerDesc &desc) override
    {
        (void)sampler(desc);
        return samplers_.size();
    }
};
} // namespace

std::unique_ptr<IRenderBackend> make_metal_window_backend(SDL_Window *window)
{
    return std::make_unique<MetalBackend>(window);
}
std::unique_ptr<IOffscreenRenderBackend> make_metal_offscreen_backend()
{
    return std::make_unique<MetalBackend>();
}
} // namespace sgn::render
