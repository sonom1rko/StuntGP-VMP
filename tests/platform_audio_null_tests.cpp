#include "sgn/source_audio_default_device.hpp"
#include "sgn/race_session.hpp"
#include <atomic>
#include <iostream>
#include <thread>

// NEW (porting macOS/Linux): the no-output audio host of platform_audio_null.cpp.
// It must answer as a Windows machine without audio hardware, so the recovered
// 462146 stage takes its own DirectSoundCreate failure path.
using namespace sgn;using namespace sgn::retail;
namespace {
constexpr AudioResult dserr_nodriver=static_cast<AudioResult>(0x88780078u);
unsigned checks{};
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);++checks;}
template<class Error,class F>void rejects(F&& call,const char* message){
    try{call();}catch(const Error&){++checks;return;}
    throw std::runtime_error(message);
}
}
int main(){try{
    {
        WindowsAudioDevice device(DeferredAudioConstructionOnly{},1.0f);
        require(!device.host_backend_ready()&&device.source_device_identity()==0,"constructed owner has no backend");
        AudioDeviceId id{};
        require(device.create_source_default_device(id)==dserr_nodriver&&id.value==0&&device.source_device_identity()==0,
            "DirectSoundCreate without driver: DSERR_NODRIVER and a null interface");
        rejects<SourceAudioDefaultDeviceError>([&]{AudioDeviceId again{};(void)device.create_source_default_device(again);},"second 462146 accepted");
        rejects<SourceAudioDefaultDeviceError>([&]{device.prepare_host_backend();},"source owner admitted modern backend");
        rejects<SourceAudioDefaultDeviceError>([&]{(void)device.set_source_cooperative_level(id,0,3);},"cooperative level without interface");
    }
    {
        WindowsAudioDevice device(DeferredAudioConstructionOnly{},1.0f);
        bool endpoint{};
        try{device.prepare_host_backend();}catch(const AudioError& error){endpoint=error.result==static_cast<AudioResult>(0x80070490u);}
        require(endpoint&&!device.host_backend_ready(),"mastering voice without endpoint must fail as on Windows");
        rejects<SourceAudioDefaultDeviceError>([&]{AudioDeviceId id{};(void)device.create_source_default_device(id);},"source creation after preview attempt");
        rejects<SourceAudioDefaultDeviceError>([&]{(void)device.health();},"modern backend invented");
        std::atomic<bool> foreign{};
        std::thread other([&]{try{(void)device.host_backend_ready();}catch(const SourceAudioDefaultDeviceError&){foreign=true;}});other.join();
        require(foreign,"foreign thread reached the audio owner");
    }
    rejects<std::invalid_argument>([]{WindowsAudioDevice device(DeferredAudioConstructionOnly{},1.5f);},"master gain outside 0..1");
    {
        auto platform=std::make_shared<RaceSessionPlatform>(SourceColdConstructionOnly{},
            std::filesystem::path("__unused_null_audio_root__"),0.0f);
        auto& world=platform->state();
        world.audio_initialization.enumeration.cursor_word=0x11000111;
        world.audio_maintenance.listener.value=0x44000444;
        const auto enumeration=world.audio_initialization.enumeration;
        const auto listener=world.audio_maintenance.listener;
        const auto result=create_session_source_audio_default_device_462146({},*platform);
        require(std::holds_alternative<SourceAudioDefaultDeviceFailure>(result)&&
            std::get<SourceAudioDefaultDeviceFailure>(result).result==dserr_nodriver,"462146 must take its source failure path");
        require(world.audio_initialization.device.value==0,"null interface published as a nonzero token");
        require(world.audio_initialization.enumeration.cursor_word==enumeration.cursor_word&&world.audio_maintenance.listener==listener,
            "failure path changed the enumeration/listener prefix");
        const auto ready=platform->host_readiness();
        require(!ready.audio_device&&!ready.audio_stream,"failure path prepared a host backend");
        rejects<FormatError>([&]{(void)platform->audio_device();},"audio device available without backend");
    }
    std::cout<<"{\"passed\":true,\"checks\":"<<checks<<",\"source_failure_path\":\"462146 DSERR_NODRIVER\"}\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
