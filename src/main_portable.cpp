#include "sgn/host_graphics_menu_model.hpp"
#include "sgn/host_graphics_page.hpp"
#include "sgn/host_graphics_settings.hpp"
#include "sgn/host_frame_trace.hpp"
#include "sgn/host_presentation_presenter.hpp"
#include "sgn/host_wide_layout.hpp"
#include "sgn/platform/discord_presence.hpp"
#include "sgn/platform/host_path.hpp"
#include "sgn/platform/sdl3_runtime.hpp"
#include "sgn/platform/sdl3_source_messages.hpp"
#include "sgn/platform/sdl3_window.hpp"
#include "sgn/render/backend_select.hpp"
#include "sgn/renderer.hpp"
#include "sgn/source_application_core.hpp"
#include "sgn/source_application_literals.hpp"
#include "sgn/source_application_menu_composition.hpp"
#include "sgn/source_application_menu_services.hpp"
#include "sgn/source_application_surfaces_late_bound.hpp"
#include "sgn/source_frontend_initialization.hpp"
#include "sgn/source_host_pacing.hpp"
#include "sgn/source_menu_navigation_binding.hpp"
#include "sgn/source_menu_presentation_backend.hpp"
#include "sgn/source_native_crt.hpp"
#include "sgn/source_save_native_persistence.hpp"
#include <SDL3/SDL.h>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#include <SDL3/SDL_main.h> // NEW, iOS port: main runs inside UIKit's application (SDL_RunApp)
#include "sgn/platform/ios_touch_controls.hpp"
#include "sgn/lan_session.hpp"
#define SGN_MOBILE 1
#endif
#elif defined(__ANDROID__)
#include <SDL3/SDL_main.h> // NEW, Android port: main is SDL_main in libmain.so, started by SDLActivity
#include "sgn/lan_session.hpp"
#include <android/log.h>
#include <fstream>
#include <thread>
#include <unistd.h>
#define SGN_MOBILE 1
#endif
#include <bit>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>

// NEW, porting macOS/Linux (Fase 4.6): the game's entry point outside Windows, the source-menu path
// of src/main.cpp (wWinMain, App, run_source_menu) on an SDL window. The order of the steps is the
// same: Core before the window, window, window words and surface bridge staged, Composition, the
// terminal route of every outcome. The inspection viewer and the race harness of main.cpp are not
// here. The window owner is the App of main.cpp reduced to what the source path keeps.
namespace
{
using namespace sgn;
struct App
{
    std::filesystem::path root;
    RenderOptions render_options;
    retail::SourceApplicationLiteralData source_application_literals;
    HWND window{};
    std::unique_ptr<Renderer> renderer;
    std::exception_ptr window_failure;
    bool source_callbacks_retired{};
    std::size_t window_callback_depth{};
    std::unique_ptr<retail::SourceApplicationCore> source_application_core;
    struct MenuWindowBinding
    {
        retail::SourceWindowMessageWords words;
        retail::SourceApplicationSurfaceServices &surfaces;
        retail::SourceWindowMessagePlatform &platform;
        retail::SourceApplicationMenuServices *application{};
        retail::SourceMenuNavigationBindingChildren *navigation{};
    };
    std::optional<MenuWindowBinding> binding;
    void rethrow_window_failure() const
    {
        if (window_failure)
            std::rethrow_exception(window_failure);
    }
    void bind_source_menu_window(retail::SourceApplicationMenuServices &application,
                                 retail::SourceMenuNavigationBindingChildren &navigation, std::uint32_t &active,
                                 const std::uint32_t &mode)
    {
        if (!window || source_callbacks_retired || window_callback_depth != 0 || window_failure || !binding ||
            binding->application)
            throw std::logic_error("Full menu attachment requires its live staged window");
        const auto words = navigation.window_message_words(active, mode);
        if (&words.active_61c374 != &binding->words.active_61c374 || &words.mode_61c364 != &binding->words.mode_61c364 ||
            &words.character_62ddfc != &binding->words.character_62ddfc)
            throw std::logic_error("Full menu attachment must retain all three staged source word identities");
        application.require_window_message_binding(navigation, words, binding->surfaces);
        binding->application = &application;
        binding->navigation = &navigation;
    }
    void retire_source_callbacks_for_final_shutdown()
    {
        if (window_callback_depth != 0)
            throw std::logic_error("Menu callbacks must be withdrawn outside native dispatch");
        if (binding)
        {
            binding->application = nullptr;
            binding->navigation = nullptr;
        }
        source_callbacks_retired = true;
    }
    // App::message of main.cpp for the messages the SDL loop produces: 44E6D0 or the full dispatch.
    std::intptr_t message(const retail::SourceWindowMessage &native)
    {
        struct Depth
        {
            std::size_t &depth;
            explicit Depth(std::size_t &d) noexcept : depth(d)
            {
                ++depth;
            }
            ~Depth() noexcept
            {
                --depth;
            }
        } borrowed{window_callback_depth};
        if (!binding || window_failure)
            return 0;
        if (source_callbacks_retired && native.id != platform::WM_DESTROY)
            return binding->platform.default_window_proc(native);
        // A new size reaches the renderer as on Windows: 44E9D0's idle sees the client extent differ,
        // resizes and restores the surface images.
        const auto copy = *binding; // references, never word copies
        const auto result =
            copy.application ? copy.application->dispatch_window_message(native, *copy.navigation,
                                                                         copy.words.active_61c374,
                                                                         copy.words.mode_61c364, copy.platform)
                             : retail::source_window_proc_44e6d0(native, copy.words, copy.surfaces, copy.platform);
        if (native.id == platform::WM_DESTROY)
            window = nullptr; // WM_NCDESTROY of main.cpp: final shutdown finds no window left to destroy
        return result;
    }
};

// NEW HOST (R24) display modes on SDL, at main.cpp's safe point: before every PeekMessage of 44EA60,
// outside a source frame. Borderless and exclusive are both the desktop-sized fullscreen window here;
// Alt+Enter is Controller::toggle. Size changes then follow the path of any resize.
// What Discord shows, from values of the game that are only read here: the screen and, in a race, the
// track. Empty id or the setting off: nothing is shown.
class DiscordStatus
{
    platform::DiscordPresence presence_;
    const retail::RaceSessionState &world_;
    retail::FrontendSourceStorage &frontend_;
    retail::FrontendLanguageStrings strings_;
    std::uint32_t scene_{~0u}, flag_{};
    bool enabled_{};
    std::string script_;
    std::chrono::steady_clock::time_point first_update_{std::chrono::steady_clock::now() + std::chrono::seconds(4)};

    std::string track_name() const
    {
        constexpr std::string_view prefix = "TRACK";
        constexpr std::uint32_t first_name = 440, tracks = 24; // feText_TrackName01..24
        if (!script_.starts_with(prefix))
            return {};
        const auto number = std::strtoul(script_.c_str() + prefix.size(), nullptr, 10);
        if (number < 1 || number > tracks)
            return {};
        const auto id = retail::frontend_language_text_441170(strings_, first_name + std::uint32_t(number) - 1);
        std::string utf8; // the language strings are Latin-1
        for (const auto c : retail::resolve_frontend_language_text(strings_, id))
        {
            if (c == 0)
                break;
            if (c >= 0x80)
                utf8.push_back(char(0xc0 | c >> 6));
            utf8.push_back(c >= 0x80 ? char(0x80 | (c & 0x3f)) : char(c));
        }
        return utf8;
    }

  public:
    DiscordStatus(const retail::RaceSessionState &world, retail::FrontendSourceStorage &frontend)
        : presence_(SGN_DISCORD_CLIENT_ID), world_(world), frontend_(frontend), strings_(frontend.language_strings())
    {
    }
    void update()
    {
        const bool enabled = *SGN_DISCORD_CLIENT_ID && host_graphics::current().discord_presence;
        const auto scene = world_.scene_mode;
        const auto flag = frontend_.source_word(0x5e37b8); // the language the menus are in
        // The menus load the player's language in their first moments.
        if (std::chrono::steady_clock::now() < first_update_)
            return;
        std::string script(world_.boot_config.level_script.data());
        if (enabled == enabled_ && scene == scene_ && flag == flag_ && script == script_)
            return;
        enabled_ = enabled;
        scene_ = scene;
        flag_ = flag;
        script_ = std::move(script);
        if (!enabled)
        {
            presence_.set(std::nullopt);
            return;
        }
        const auto &language = host_graphics_menu::language_for_flag(flag);
        const auto text = [](std::u8string_view value) { return std::string(value.begin(), value.end()); };
        // The tables hold UTF-8, which is what Discord reads.
        if (scene == 1)
            presence_.set(platform::DiscordActivity{text(host_graphics_menu::presence_race(language)), track_name()});
        else
            presence_.set(platform::DiscordActivity{text(host_graphics_menu::presence_menu(language)), {}});
    }
};
class DisplayModeMessages final : public retail::SourceApplicationMessages
{
    retail::SourceApplicationMessages &native_;
    SDL_Window *window_;
    const SourceMenuPresentationBackend &presentation_;
    host_graphics::DisplayMode last_fullscreen_{host_graphics::DisplayMode::borderless};
    std::uint64_t revision_seen_{~std::uint64_t{0}};
    bool toggle_held_{};
    DiscordStatus *discord_{};

    void poll()
    {
        if (discord_)
            discord_->update();
        const auto *keys = SDL_GetKeyboardState(nullptr);
        const bool toggle = (SDL_GetModState() & SDL_KMOD_ALT) != 0 && keys[SDL_SCANCODE_RETURN];
        if (toggle && !toggle_held_)
        {
            auto settings = host_graphics::current();
            if (settings.display_mode != host_graphics::DisplayMode::windowed)
            {
                last_fullscreen_ = settings.display_mode;
                settings.display_mode = host_graphics::DisplayMode::windowed;
            }
            else
                settings.display_mode = last_fullscreen_;
            host_graphics::set(settings); // session value; the menus decide what is saved
        }
        toggle_held_ = toggle;
        const auto revision = host_graphics::revision();
        if (revision == revision_seen_)
            return;
        revision_seen_ = revision;
        (void)SDL_SetWindowFullscreen(window_,
                                      host_graphics::current().display_mode != host_graphics::DisplayMode::windowed);
    }

  public:
    DisplayModeMessages(retail::SourceApplicationMessages &native, SDL_Window *window,
                        const SourceMenuPresentationBackend &presentation, DiscordStatus *discord) noexcept
        : native_(native), window_(window), presentation_(presentation), discord_(discord)
    {
    }
    bool peek_removed() override
    {
        if (!presentation_.source_frame_active())
            poll();
        return native_.peek_removed();
    }
    std::uint32_t message_id() const override
    {
        return native_.message_id();
    }
    std::uint32_t source_wparam() const override
    {
        return native_.source_wparam();
    }
    void translate() override
    {
        native_.translate();
    }
    void dispatch() override
    {
        native_.dispatch();
    }
};

// As main.cpp's SourceMenuUnreconstructed: a receiver the source path must never reach.
class SourceMenuUnreconstructed final : public retail::SourceApplicationEntryServices,
                                        public retail::SceneTransitionServices,
                                        public retail::SourceMainMenuRequiredServices
{
    [[noreturn]] static void missing(const char *operation, std::uint32_t identity)
    {
        std::ostringstream message;
        message << "Source menu: unreconstructed " << operation << " (0x" << std::hex << identity << ')';
        throw FormatError(message.str());
    }

  public:
    void show_cursor(bool) override
    {
        missing("unexpected cursor receiver", 0x44ea82);
    }
    std::uint32_t initialize_window_44e890(const retail::SourceApplicationEntryArguments &) override
    {
        missing("unexpected window receiver", 0x44e890);
    }
    void invoke(retail::SourceApplicationCall call) override
    {
        missing("application operation", static_cast<std::uint32_t>(call));
    }
    void perform(retail::SceneOperation call) override
    {
        missing("scene operation", static_cast<std::uint32_t>(call));
    }
    void select_audio_environment(std::uint32_t) override
    {
        missing("audio environment", 0x460af0);
    }
    void initialize_menu_viewport(std::uint32_t) override
    {
        missing("unexpected viewport receiver", 0x424c30);
    }
    void reset_tick_clock() override
    {
        missing("unexpected clock receiver", 0x442100);
    }
    std::uint32_t create_remaining_page(retail::FrontendState &, std::uint32_t, std::uint32_t kind) override
    {
        missing("page factory selector", kind);
    }
    void close_remaining_page(retail::FrontendState &, std::uint32_t, std::uint32_t callback) override
    {
        missing("page close", callback);
    }
    void remaining_page_event(retail::FrontendState &, std::uint32_t, std::uint32_t callback, std::uint32_t,
                              std::uint32_t) override
    {
        missing("page event", callback);
    }
    void run_remaining_mode(retail::FrontendState &, std::uint32_t, std::uint32_t entry) override
    {
        missing("game mode", entry);
    }
};
class SourceMenuStartupFailure final : public retail::SourceDrawStartupFailure
{
    std::string description_;

  public:
    const char *describe_error_422690(std::uint32_t code) override
    {
        std::ostringstream text;
        text << "Source menu startup error 0x" << std::hex << code;
        description_ = text.str();
        return description_.c_str();
    }
    [[noreturn]] void exit_44e4a0(const char *description) override
    {
        throw FormatError(description ? description : "Source menu startup failed");
    }
};

#if defined(__APPLE__) && TARGET_OS_IPHONE
// NEW, iOS port: the retail data is in the app bundle (StuntGP.app/data), which is read-only; the game
// folder is the app's Documents/StuntGP, with a link to the bundle's data, so everything the game
// writes (saves, settings) lands in the app's own container.
std::filesystem::path app_bundle_root()
{
    const auto data = platform::executable_path().parent_path() / "data";
    const char *home = std::getenv("HOME");
    if (!home || !std::filesystem::exists(data / "retail/wads"))
        return {};
    const auto root = std::filesystem::path(home) / "Documents/StuntGP";
    std::filesystem::create_directories(root);
    const auto link = root / "data";
    std::error_code ignored;
    if (std::filesystem::read_symlink(link, ignored) != data)
    {
        std::filesystem::remove(link, ignored);
        std::filesystem::create_directory_symlink(data, link);
    }
    return root;
}
#elif defined(__ANDROID__)
// NEW, Android port: what the game writes on stdout and stderr (errors, LAN reports) goes to the
// system log (adb logcat -s StuntGP), one line at a time.
void route_output_to_logcat()
{
    static int pipe_ends[2];
    if (::pipe(pipe_ends) != 0)
        return;
    ::dup2(pipe_ends[1], STDOUT_FILENO);
    ::dup2(pipe_ends[1], STDERR_FILENO);
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    std::thread([] {
        std::string line;
        char buffer[512];
        for (ssize_t n; (n = ::read(pipe_ends[0], buffer, sizeof buffer)) > 0;)
            for (ssize_t i = 0; i < n; ++i)
                if (buffer[i] == '\n')
                {
                    __android_log_write(ANDROID_LOG_INFO, "StuntGP", line.c_str());
                    line.clear();
                }
                else
                    line += buffer[i];
    }).detach();
}
// NEW, Android port: the retail data travels in the APK's assets (data/..., listed in data.list with the
// APK's build id first), but the game reads files: the game folder is the app's internal storage
// (files/StuntGP), and the data is copied there at the first start and after every new APK.
std::filesystem::path app_bundle_root()
{
    const char *internal = SDL_GetAndroidInternalStoragePath();
    if (!internal)
        return {};
    const auto root = std::filesystem::path(internal) / "StuntGP";
    const auto read_asset = [](const std::string &name) {
        std::string bytes;
        if (SDL_IOStream *in = SDL_IOFromFile(name.c_str(), "rb"))
        {
            char buffer[1 << 16];
            for (std::size_t n; (n = SDL_ReadIO(in, buffer, sizeof buffer)) != 0;)
                bytes.append(buffer, n);
            SDL_CloseIO(in);
        }
        return bytes;
    };
    std::istringstream list(read_asset("data.list"));
    std::string build;
    if (!std::getline(list, build) || build.empty())
        return {}; // no data in this APK
    const auto stamp = root / "data/.apk-build";
    {
        std::ifstream old(stamp);
        std::string copied;
        if (std::getline(old, copied) && copied == build && std::filesystem::exists(root / "data/retail/wads"))
            return root;
    }
    SDL_Log("StuntGP: copying the game data out of the APK");
    std::error_code ignored;
    std::filesystem::remove_all(root / "data", ignored);
    for (std::string name; std::getline(list, name);)
    {
        if (name.empty())
            continue;
        const auto target = root / name;
        std::filesystem::create_directories(target.parent_path());
        // In blocks: the music files are tens of megabytes each.
        SDL_IOStream *in = SDL_IOFromFile(name.c_str(), "rb");
        if (!in)
            continue;
        std::ofstream out(target, std::ios::binary);
        char buffer[1 << 16];
        for (std::size_t n; (n = SDL_ReadIO(in, buffer, sizeof buffer)) != 0;)
            out.write(buffer, std::streamsize(n));
        SDL_CloseIO(in);
    }
    std::ofstream(stamp) << build << '\n';
    return root;
}
#elif defined(__APPLE__)
// Inside StuntGP.app the retail data is in Contents/Resources and the app must stay as signed, so the
// game folder is Application Support: everything the game writes lands there, and a link in it leads to
// the data, wherever the app has been moved. Empty when this program is not in an app.
std::filesystem::path app_bundle_root()
{
    const auto program = platform::executable_path();
    const auto data = program.parent_path().parent_path() / "Resources/data";
    const char *home = std::getenv("HOME");
    if (program.parent_path().filename() != "MacOS" || !home || !std::filesystem::exists(data / "retail/wads"))
        return {};
    // Vulkan: the app's own driver, not also one installed on this Mac.
    const auto driver = program.parent_path().parent_path() / "Resources/vulkan/icd.d/MoltenVK_icd.json";
    setenv("VK_DRIVER_FILES", driver.c_str(), 0);
    const auto root = std::filesystem::path(home) / "Library/Application Support/StuntGP";
    std::filesystem::create_directories(root);
    const auto link = root / "data";
    std::error_code ignored;
    if (std::filesystem::read_symlink(link, ignored) != data)
    {
        std::filesystem::remove(link, ignored);
        std::filesystem::create_directory_symlink(data, link);
    }
    return root;
}
#endif
// The game root: SGN_GAME_ROOT, else the app's folder on macOS, else the first folder at or above the
// executable with data/retail/wads.
std::filesystem::path find_root()
{
    if (const char *root = std::getenv("SGN_GAME_ROOT"))
    {
        if (!std::filesystem::exists(std::filesystem::path(root) / "data/retail/wads"))
            throw std::runtime_error("data/retail/wads not found in SGN_GAME_ROOT");
        return root;
    }
#if defined(__APPLE__) || defined(__ANDROID__)
    if (auto root = app_bundle_root(); !root.empty())
        return root;
#endif
    auto path = platform::executable_path().parent_path();
    for (unsigned i = 0; i < 5; ++i)
    {
        if (std::filesystem::exists(path / "data/retail/wads"))
            return path;
        path = path.parent_path();
    }
    throw std::runtime_error("data/retail/wads not found: set SGN_GAME_ROOT to the game folder");
}
// configure_source_menu_graphics of main.cpp. The settings stay as the player chose them, also the
// ones this renderer does not have yet (it ignores those).
void configure_graphics(App &app)
{
    const auto path = host_graphics::default_path(app.root);
    if (!host_graphics::load(path))
        host_graphics_menu::report(app.root, "settings file " + path.string() + " is unreadable; defaults are used");
    host_graphics_menu::begin_session(app.root, host_graphics::current(), {});
    const auto effective = host_graphics::current();
    host_wide::set_original_4x3(effective.original_4x3);
    app.render_options.vsync = effective.vsync;
    app.render_options.requested_samples = 1;
    app.render_options.host_graphics = true;
}
void record_failure(const std::filesystem::path &path, const char *phase, const std::exception_ptr &failure) noexcept
{
    if (!failure)
        return;
    try
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream output(path, std::ios::app);
        output << phase << ": ";
        try
        {
            std::rethrow_exception(failure);
        }
        catch (const retail::SourceHostProcessExit &exit)
        {
            output << "source process exit status=" << exit.status << " forced=" << exit.terminate_process;
        }
        catch (const std::exception &error)
        {
            output << error.what();
            std::cerr << phase << ": " << error.what() << '\n';
        }
        output << '\n';
    }
    catch (...)
    { // Logging cannot replace the retained source outcome.
    }
}
int run_source_menu(App &app, platform::SdlWindow &window, platform::SdlWindowMessageLoop &loop,
                    const retail::SourceApplicationEntryArguments &arguments)
{
    auto &core = *app.source_application_core;
    retail::NativeSourceMenuCrt crt(app.source_application_literals.reference(), core.platform());
    crt.initialize();
    PersistenceFileService files(app.root);
    files.format_card(0); // the install-layout guarantee of main.cpp (R22)
    retail::SourceSaveNativePersistence save(core, crt, files);
    retail::SourceFrontendDataStartupImpl data;
    SourceMenuUnreconstructed remaining;
    platform::SdlSourceApplicationMessages native_messages(loop, app.window_failure);
    auto &paced_world = core.frontend().world();
    const auto paced_words = core.window_words();
    host_presentation::InterpolatingPresenter presenter(core.frontend(), core.presentation(), app.renderer, core.counter(),
                                                        host_presentation::presenter_options(host_graphics::current().interpolation));
    DiscordStatus discord(paced_world, core.frontend().source);
    DisplayModeMessages display_messages(native_messages, window.native(), core.presentation(), &discord);
    retail::SourceHostPacedMessages messages(
        display_messages,
        retail::SourceHostPacingWorld{paced_world.scene_mode, paced_world.tick_clock,
                                      paced_world.source_scheduler.fixed_mode_a,
                                      paced_world.source_scheduler.fixed_mode_b, paced_words.active_61c374,
                                      paced_words.mode_61c364},
        core.counter(), app.renderer, &presenter);
    std::exception_ptr primary, cleanup_error, abandonment_error;
    std::optional<retail::SourceApplicationEntryResult> ordinary;
    const auto log = app.root / "reports/source-menu-session.log";
    const auto retire_callbacks = [&] {
        app.retire_source_callbacks_for_final_shutdown();
        if (app.window_failure)
        {
            if (!primary)
                primary = app.window_failure;
            app.window_failure = {};
        }
    };
    retail::SourceApplicationMenuComposition composition(
        core, crt, remaining, remaining, files, data, save, remaining,
        retail::SourceApplicationHostCallbackState{app.window_callback_depth, app.source_callbacks_retired},
        [&](retail::SourceApplicationMenuServices &application, retail::SourceMainMenuChildren &navigation) {
            auto words = core.window_words();
            app.bind_source_menu_window(application, navigation, words.active_61c374, words.mode_61c364);
        },
        retire_callbacks);
    try
    {
        ordinary = composition.run(arguments, messages);
    }
    catch (...)
    {
        primary = std::current_exception();
    }
    try
    {
        composition.finish_host_lifetime();
    }
    catch (...)
    {
        cleanup_error = std::current_exception();
    }
    if (cleanup_error)
    {
        try
        {
            app.retire_source_callbacks_for_final_shutdown();
            composition.abandon_host_menu_lifetime();
        }
        catch (...)
        {
            abandonment_error = std::current_exception();
        }
    }
    record_failure(log, "source entry", primary);
    record_failure(log, "cleanup", cleanup_error);
    record_failure(log, "terminal adapter retirement", abandonment_error);
    if (primary)
    {
        try
        {
            std::rethrow_exception(primary);
        }
        catch (const retail::SourceHostProcessExit &exit)
        {
            if (cleanup_error || abandonment_error)
                throw FormatError("Source menu exit had an incomplete cleanup; see reports/source-menu-session.log");
            return std::bit_cast<std::int32_t>(exit.status);
        }
    }
    if (cleanup_error)
        std::rethrow_exception(cleanup_error);
    if (abandonment_error)
        std::rethrow_exception(abandonment_error);
    if (!ordinary)
        throw FormatError("Source menu ended without a retained result");
    return ordinary->source_return_word ? std::bit_cast<std::int32_t>(*ordinary->source_return_word) : 0;
}
} // namespace

int main(int argc, char **argv)
{
    try
    {
#if defined(__ANDROID__)
        route_output_to_logcat();
#endif
        App app;
        app.root = find_root();
        std::filesystem::current_path(app.root); // the source's relative paths start in the game folder
        std::string command_line;
        for (int i = 1; i < argc; ++i)
            command_line += (i > 1 ? " " : "") + std::string(argv[i]);
        sgn::host_wide::configure({});
        configure_graphics(app);
#if SGN_MOBILE
        // NEW, iOS and Android ports: the game is landscape only (Info.plist, AndroidManifest.xml too).
        SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
#endif
        platform::SdlRuntime video(SDL_INIT_VIDEO | SDL_INIT_AUDIO);
        SourceMenuStartupFailure startup_failure;
        // Core stages before the window, with the slot the window fills next.
        constexpr PolygonSubmissionCaptureLimits limits{{{20000, 32u * 1024u * 1024u}, 30000}, 16};
        static int instance_marker;
        const auto instance = reinterpret_cast<HINSTANCE>(&instance_marker);
        app.source_application_core = std::make_unique<retail::SourceApplicationCore>(
            app.source_application_literals, app.root / "data/retail", retail::NewHostNativeWindowBorrow{instance, app.window},
            app.renderer, app.window_failure, app.render_options, limits, startup_failure, std::nullopt);
        platform::SdlWindow window("StuntGP", 1280, 960,
                                  render::window_flags() | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
        SDL_RaiseWindow(window.native()); // the focus event starts the passes (active word 61C374)
        platform::SdlWindowMessageLoop loop(window);
#if SGN_MOBILE
        {
            // NEW, iOS port: UIKit gives the window its focus while SDL creates it, before this loop
            // translates events; the focus event that starts the passes is sent again for the loop
            // (Android likewise: its window exists before the loop).
            SDL_Event focus{};
            focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
            focus.window.windowID = SDL_GetWindowID(window.native());
            SDL_PushEvent(&focus);
#if defined(__APPLE__)
            platform::ios::install_touch_controls(window.native()); // NEW, iOS port: on-screen controls
#endif
            // NEW: iOS and Android suspend the app in the background; in a LAN race the host is told at once.
            SDL_AddEventWatch(
                [](void *, SDL_Event *event) {
                    if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND)
                        lan::session().set_background(true);
                    else if (event->type == SDL_EVENT_WILL_ENTER_FOREGROUND)
                        lan::session().set_background(false);
                    return true;
                },
                nullptr);
        }
#endif
        app.binding.emplace(App::MenuWindowBinding{app.source_application_core->window_words(),
                                                   app.source_application_core->surface_bridge(), loop});
        app.window = reinterpret_cast<HWND>(window.token());
        loop.set_procedure([&](const retail::SourceWindowMessage &message) {
            try
            {
                return app.message(message);
            }
            catch (...)
            {
                if (!app.window_failure)
                    app.window_failure = std::current_exception();
                return std::intptr_t{};
            }
        });
        const auto result = run_source_menu(app, window, loop,
                                            {reinterpret_cast<std::uintptr_t>(instance), 0, 1, command_line.c_str()});
        app.rethrow_window_failure();
        app.binding.reset();
        app.source_application_core.reset(); // source GPU/input borrowers before Renderer
        app.renderer.reset();
#if SGN_MOBILE
        // NEW, iOS port: once main returns, UIKit keeps the app running on a black screen;
        // EXIT in the main menu closes it as on the desktop. Android keeps the process (and its
        // static state) for the next start: it ends here too.
        std::exit(result);
#endif
        return result;
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
