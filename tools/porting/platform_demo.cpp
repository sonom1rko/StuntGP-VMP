#include "sgn/platform/clock.hpp"
#include "sgn/platform/sdl3_audio_output.hpp"
#include "sgn/platform/sdl3_input.hpp"
#include "sgn/platform/sdl3_runtime.hpp"
#include "sgn/platform/sdl3_window.hpp"
#include "sgn/platform/soft_dsound.hpp"
#include <SDL3/SDL.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

// NEW (porting macOS/Linux, Fase 3.6): a hands-on check of the whole platform layer, not a
// test and not the game (the game also needs the renderer, Fase 4). It opens the game window
// and runs the source window procedure 44E6D0 in the SDL message loop, and shows on screen what
// the game would read: the active word (WM_ACTIVATEAPP), the last character (WM_CHAR), the
// virtual keys down (GetKeyboardState) and the first joystick's DIJOYSTATE. Space plays a sound
// on the software DirectSound, Left/Right move it in 3D around the listener, Escape or closing
// the window quits (WM_CLOSE -> WM_DESTROY -> WM_QUIT). SGN_DEMO_FRAMES=N closes it after N
// frames (for a run without a display: SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy).
using namespace sgn::platform;
namespace ds = sgn::platform::dsound;
namespace
{
struct NoSurfaces final : sgn::retail::SourceApplicationSurfaceServices
{
    sgn::retail::SourceApplicationSurface *surface_61c368() override
    {
        return nullptr;
    }
    sgn::retail::SourceApplicationSurface *surface_61c3a0() override
    {
        return nullptr;
    }
    std::uint32_t resource_count_5d91cc() override
    {
        return 0;
    }
    sgn::retail::SourceApplicationSurface *resource_surface(std::uint32_t, std::uint32_t) override
    {
        return nullptr;
    }
    void window_mode_44e4b0(std::uint32_t mode) override
    {
        std::cout << "44E4B0 window mode " << mode << '\n';
    }
    void reload_materials_42bf00() override {}
};
ds::IDirectSoundBuffer *make_sound(ds::IDirectSound *device)
{
    ds::WAVEFORMATEX f{ds::WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0};
    const ds::DWORD frames = 22050 / 3;
    ds::DSBUFFERDESC desc{ds::DSBUFFERDESC1_SIZE, 0x200F2, frames * 2, 0, &f, {}}; // the game's 3D sample flags
    ds::IDirectSoundBuffer *buffer{};
    if (device->CreateSoundBuffer(&desc, &buffer, nullptr) != ds::DS_OK)
        return nullptr;
    void *p{};
    ds::DWORD n{};
    if (buffer->Lock(0, 0, &p, &n, nullptr, nullptr, ds::DSBLOCK_ENTIREBUFFER) == ds::DS_OK)
    {
        for (ds::DWORD i = 0; i < frames; ++i)
        {
            const double t = double(i) / 22050.0, envelope = 1.0 - double(i) / frames;
            const auto v = std::int16_t(9000 * envelope * std::sin(2 * 3.14159265358979323846 * 660 * t));
            std::memcpy(static_cast<std::uint8_t *>(p) + 2 * i, &v, 2);
        }
        buffer->Unlock(p, n, nullptr, 0);
    }
    return buffer;
}
} // namespace

int main()
{
    try
    {
        SdlRuntime sdl(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK);
        SdlWindow window("StuntGP - prova dello strato piattaforma", 800, 600);
        SDL_Renderer *renderer = SDL_CreateRenderer(window.native(), nullptr);
        SdlWindowMessageLoop loop(window);
        NoSurfaces surfaces;
        std::uint32_t active = 0, mode = 0;
        std::uint8_t character = 0;
        std::string typed;
        loop.set_procedure([&](const sgn::retail::SourceWindowMessage &message) {
            return sgn::retail::source_window_proc_44e6d0(message, {active, mode, character}, surfaces, loop);
        });

        ds::IDirectSound *device{};
        std::shared_ptr<ds::SoftMixer> mixer;
        ds::soft_direct_sound_create({48000, 480, 240, 32}, &device, &mixer);
        SdlAudioOutput output(mixer);
        ds::IDirectSoundBuffer *sound = make_sound(device);
        void *spatial_object{};
        sound->QueryInterface(ds::IID_IDirectSound3DBuffer, &spatial_object);
        auto *spatial = static_cast<ds::IDirectSound3DBuffer *>(spatial_object);
        spatial->SetMinDistance(5, ds::DS3D_IMMEDIATE);
        float angle = 0;

        SdlMenuKeyboardAcquisition keyboard;
        SdlMenuDirectInputStartup joysticks;
        std::cout << "SDL audio: " << output.driver() << ", video: " << SDL_GetCurrentVideoDriver()
                  << ", joysticks: " << joysticks.registry().device_count << '\n';
        std::array<std::uint8_t, 256> keys{}, previous{};
        const char *frames_text = std::getenv("SGN_DEMO_FRAMES");
        long frames_left = frames_text ? std::strtol(frames_text, nullptr, 10) : -1;
        while (loop.pump())
        {
            if (frames_left >= 0 && frames_left-- == 0)
                loop.dispatch({window.token(), WM_CLOSE, 0, 0});
            // The game consumes 62DDFC once per frame; keep a visible history here.
            if (character)
            {
                typed += char(character);
                if (typed.size() > 40)
                    typed.erase(0, typed.size() - 40);
                character = 0;
            }
            keyboard.acquire_45ec00(keys);
            const auto pressed = [&](std::uint8_t vk) { return (keys[vk] & 0x80) && !(previous[vk] & 0x80); };
            if (pressed(0x1B)) // VK_ESCAPE: as the window's close button
                loop.dispatch({window.token(), WM_CLOSE, 0, 0});
            if (pressed(0x20)) // VK_SPACE
            {
                sound->SetCurrentPosition(0);
                sound->Play(0, 0, 0);
            }
            if (keys[0x25] & 0x80) // VK_LEFT
                angle -= 0.05f;
            if (keys[0x27] & 0x80) // VK_RIGHT
                angle += 0.05f;
            spatial->SetPosition(10 * std::sin(angle), 0, 10 * std::cos(angle), ds::DS3D_IMMEDIATE);
            previous = keys;
            if (!window.native())
                break;

            std::string down;
            for (int vk = 1; vk < 256; ++vk)
                if (keys[std::size_t(vk)] & 0x80)
                {
                    char hex[8];
                    std::snprintf(hex, sizeof hex, "%02X ", vk);
                    down += hex;
                }
            std::string joystick = "nessun joystick", buttons;
            if (joysticks.registry().device_count)
            {
                auto *pad = joysticks.registry().devices[0];
                (void)pad->poll_42454e();
                std::array<std::byte, 80> state{};
                if (pad->get_state_42455a(state) != DI_OK)
                    (void)pad->acquire_424564();
                else
                {
                    // lX lY (-5000..5000), lZ lRx lRy lRz and the two sliders (0..65535): analog
                    // triggers are axes, not buttons.
                    static constexpr const char *names[8]{"X", "Y", "Z", "Rx", "Ry", "Rz", "S0", "S1"};
                    joystick.clear();
                    for (std::size_t axis = 0; axis < 8; ++axis)
                    {
                        std::int32_t value;
                        std::memcpy(&value, state.data() + 4 * axis, 4);
                        joystick += std::string(names[axis]) + " " + std::to_string(value) + "  ";
                    }
                    for (int b = 0; b < 32; ++b)
                        if (state[48 + std::size_t(b)] == std::byte{0x80})
                            buttons += std::to_string(b) + " ";
                }
            }
            SDL_SetRenderDrawColor(renderer, active ? 20 : 60, 30, active ? 60 : 20, 255);
            SDL_RenderClear(renderer);
            SDL_SetRenderDrawColor(renderer, 230, 230, 230, 255);
            SDL_RenderDebugText(renderer, 16, 16, "StuntGP - strato piattaforma (Fase 3)");
            SDL_RenderDebugText(renderer, 16, 40, ("WM_ACTIVATEAPP: attiva = " + std::to_string(active)).c_str());
            SDL_RenderDebugText(renderer, 16, 56, ("WM_CHAR digitati: " + typed).c_str());
            SDL_RenderDebugText(renderer, 16, 72, ("GetKeyboardState, VK premuti: " + down).c_str());
            SDL_RenderDebugText(renderer, 16, 88, ("DIJOYSTATE assi: " + joystick).c_str());
            SDL_RenderDebugText(renderer, 16, 104, ("DIJOYSTATE bottoni: " + buttons).c_str());
            SDL_RenderDebugText(renderer, 16, 136, "Spazio: suono 3D   Sinistra/Destra: gira il suono   Esc: esci");
            SDL_RenderPresent(renderer);
            sleep_until_ns(monotonic_ns() + 16'000'000u);
        }
        spatial->Release();
        sound->Release();
        device->Release();
        if (window.native()) // destroying the window (WM_CLOSE) already destroyed its renderer
            SDL_DestroyRenderer(renderer);
        std::cout << "WM_QUIT: fine\n";
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
