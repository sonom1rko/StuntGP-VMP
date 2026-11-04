#pragma once
#include "sgn/render/render_backend.hpp"
#include <memory>

struct SDL_Window;

// NEW, porting macOS/Linux (Fase 4.7): the Metal backend, on Apple GPUs, beside Vulkan. Same plan,
// same shaders: the HLSL of host_shader_text.hpp reaches Metal as SPIR-V translated to MSL by
// SPIRV-Cross at build time, and the frame runs the same passes as vulkan_backend.cpp.
//
// Metal against Vulkan, as seen from this file. A Vulkan frame is explicit: image layouts and
// barriers, fences and semaphores, memory types, descriptor sets, a queue of work that outlives the
// objects it uses unless the program says otherwise. Metal tracks hazards between passes itself,
// retains what a command buffer uses until it finishes, and binds resources by index on an encoder:
// no barrier, no layout, no descriptor set, no deferred destruction appear here. What Metal asks in
// return is a pipeline per attachment format and sample count, a depth state object apart from the
// pipeline, and no sampler LOD bias. Clip space is D3D's (Y up, depth 0..1), so the viewport needs no
// negative height.
namespace sgn::render
{
// Renders into an SDL window created with SDL_WINDOW_METAL.
std::unique_ptr<IRenderBackend> make_metal_window_backend(SDL_Window *);
// Renders into a texture of its own and reads each frame back.
std::unique_ptr<IOffscreenRenderBackend> make_metal_offscreen_backend();
} // namespace sgn::render
