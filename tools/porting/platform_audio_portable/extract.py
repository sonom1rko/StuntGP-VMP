# Fase 3.3b: estrae il percorso source DirectSound da src/platform_audio.cpp (righe 392..1848) e i
# membri host da src/platform_audio_null.cpp, con gli adattamenti NEW PORT. Uso (dalla root):
#   python3 tools/porting/platform_audio_portable/extract.py <dir>/parts.txt
#   python3 tools/porting/platform_audio_portable/assemble.py <dir>
# Se le righe del percorso source cambiano, aggiornare gli intervalli qui sotto.
import re, sys
src = open('src/platform_audio.cpp', newline='').read().split('\n')
null = open('src/platform_audio_null.cpp', newline='').read().split('\n')
def lines(a, b): return '\n'.join(src[a-1:b])
impl = lines(392, 1646)      # Impl without the XAudio2 Modern backend (123..389)
wrappers = lines(1647, 1848) # public members of the source path
# --- adapt the Impl body ---
impl = impl.replace('Microsoft::WRL::ComPtr', 'ComPtr')
impl = impl.replace('''    const DirectSoundCreateEntry create_entry;
    const SourceAudioListenerQueryReceivingEntry listener_query_receiving;
''', '''    const platform::dsound::SoftDirectSoundConfig device_config;
    std::unique_ptr<platform::SdlRuntime> sdl_audio;   // NEW PORT: SDL audio subsystem of the device
    std::unique_ptr<platform::SdlAudioOutput> output;  // NEW PORT: plays the software mixer
''')
impl = impl.replace('''    std::unique_ptr<Modern> modern_backend;
''', '''    std::unique_ptr<Modern> modern_backend; // NEW PORT: never created (no XAudio2 preview host)
''')
impl = impl.replace('''    Impl(float gain, SourceAudioDefaultDeviceNativeApi api)
        : master_gain(gain), create_entry(api.create), listener_query_receiving(api.listener_query_receiving)
    {
        if (!std::isfinite(gain) || gain < 0 || gain > 1)
            throw std::invalid_argument("audio master gain outside0..1");
        if (!create_entry)
            throw SourceAudioDefaultDeviceError(0x462146u, "462146 missing DirectSoundCreate entry");
    }''', '''    explicit Impl(float gain) : master_gain(gain), device_config(portable_device_config())
    {
        if (!std::isfinite(gain) || gain < 0 || gain > 1)
            throw std::invalid_argument("audio master gain outside0..1");
    }''')
old_prepare = '''        preview_path = true; // Retain admission even if a native constructor fails.
        if (!modern_backend)
            modern_backend = std::make_unique<Modern>(master_gain);'''
assert old_prepare in impl
impl = impl.replace(old_prepare, '''        preview_path = true; // Retain admission even if a native constructor fails.
        // NEW PORT: no XAudio2 preview host; as CreateMasteringVoice without an endpoint.
        throw AudioError(static_cast<AudioResult>(0x80070490u), "create default audio output");''')
old_create = '''        const auto hr = result(create_entry(nullptr, source_device.GetAddressOf(), nullptr));'''
assert old_create in impl
impl = impl.replace(old_create, '''        const auto hr = result(create_portable_device(source_device.GetAddressOf()));''')
# listener QI: only the ordinary SDK branch (the receiving seam is a Windows test hook)
m = re.search(r'        if \(listener_query_receiving\)\n        \{.*?\n        \}\n        else\n        \{\n(.*?)\n        \}\n', impl, re.S)
assert m
body = '\n'.join(l[4:] for l in m.group(1).split('\n'))
impl = impl[:m.start()] + body + '\n' + impl[m.end():]
# Windows-layout assertions of DSBUFFERDESC1 (16 + pointer) do not apply to the portable struct
impl = re.sub(r'\n *static_assert\([^;]*DSBUFFERDESC1[^;]*\);', '', impl)
impl = re.sub(r'\n *static_assert\(offsetof\(DSBUFFERDESC,[^;]*\);', '', impl)
impl = impl.replace('static_cast<DWORD>(sizeof(DSBUFFERDESC1))', 'DSBUFFERDESC1_SIZE')
# --- wrappers: constructors without the Windows native-API seam ---
old_ctor = '''WindowsAudioDevice::WindowsAudioDevice(DeferredAudioConstructionOnly, float master_gain)
    : WindowsAudioDevice(DeferredAudioConstructionOnly{}, master_gain, SourceAudioDefaultDeviceNativeApi{})
{
}
WindowsAudioDevice::WindowsAudioDevice(DeferredAudioConstructionOnly, float master_gain,
                                       const SourceAudioDefaultDeviceNativeApi &api)
    : impl_(std::make_unique<Impl>(master_gain, api))
{
}'''
assert old_ctor in wrappers
wrappers = wrappers.replace(old_ctor, '''WindowsAudioDevice::WindowsAudioDevice(DeferredAudioConstructionOnly, float master_gain)
    : impl_(std::make_unique<Impl>(master_gain))
{
}''')
# --- tail: host (XAudio2) members from the null host, except the two with a source branch ---
start = next(i for i, l in enumerate(null) if l.startswith('// Host (XAudio2) path'))
end = max(i for i, l in enumerate(null) if l.startswith('} // namespace sgn'))
tail = '\n'.join(null[start:end]).rstrip()
def replace_member(text, signature, body):
    i = text.index(signature)
    j = text.index('\n}', i) + 2
    return text[:i] + signature + '\n' + body + text[j:]
tail = replace_member(tail, 'AudioResult WindowsAudioDevice::stop(AudioBufferId)', '''{
    impl_->owner();
    if (impl_->source_path)
        return impl_->stop_source_sample(id);
    no_modern_backend();
}''').replace('AudioResult WindowsAudioDevice::stop(AudioBufferId)', 'AudioResult WindowsAudioDevice::stop(AudioBufferId id)')
tail = replace_member(tail, 'std::uint32_t WindowsAudioDevice::release_device(AudioDeviceId)', '''{
    impl_->owner();
    if (impl_->source_path)
        return impl_->release_source(device);
    no_modern_backend();
}''').replace('std::uint32_t WindowsAudioDevice::release_device(AudioDeviceId)', 'std::uint32_t WindowsAudioDevice::release_device(AudioDeviceId device)')
# the wrappers already define the three property members via modern(); drop the null copies
for sig in ['AudioResult WindowsAudioDevice::query_audio_property(AudioSpatialId, const AudioPropertyGuid &, AudioPropertyId &)',
            'AudioResult WindowsAudioDevice::audio_property_support(AudioPropertyId, const AudioPropertyGuid &, std::uint32_t,',
            'AudioResult WindowsAudioDevice::set_audio_property(AudioPropertyId, const AudioPropertyGuid &, std::uint32_t,']:
    if sig in tail:
        i = tail.index(sig); j = tail.index('\n}', i) + 2
        tail = tail[:i] + tail[j:].lstrip('\n')
open(sys.argv[1], 'w').write('\n'.join(['@@IMPL@@', impl, '@@WRAPPERS@@', wrappers, '@@TAIL@@', tail]))
