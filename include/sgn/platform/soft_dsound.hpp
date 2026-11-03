#pragma once
#include <cstdint>
#include <memory>
#include <span>

// NEW, porting macOS/Linux (Fase 3.3): a software DirectSound with the interface shapes of the
// SDK dsound.h subset the source uses (IDirectSound, IDirectSoundBuffer, IDirectSound3DBuffer,
// IDirectSound3DListener, IKsPropertySet). Same method names, argument order and HRESULT codes,
// so code written against DirectSound runs unchanged on top of it. Behaviour follows the
// documented DirectSound semantics (Microsoft DirectSound reference, DirectX 9 SDK): buffer
// creation rules, Lock/Unlock wrap regions, play/write cursors, volume in hundredths of dB,
// pan, frequency, the DirectSound 3D distance, cone and Doppler model, deferred 3D settings.
// It is a software device only, as DirectSound is on Windows Vista and later: no hardware
// buffers and no EAX (IKsPropertySet reports every property unsupported).
// The mixed samples are not bit-identical to any Windows DirectSound: the DirectSound
// documentation does not define the mixer's resampling or 3D panning. Choices made here are
// listed next to each formula in src/platform/soft_dsound.cpp.
//
// Threads: the COM-shaped interfaces are called from one owner thread (as the source does);
// SoftMixer::render may run concurrently on the audio thread. Lock hands out a staging copy
// that Unlock commits under the mixer lock, so the two threads never touch the same bytes.
namespace sgn::platform::dsound
{
using HRESULT = std::int32_t;
using DWORD = std::uint32_t;
using LONG = std::int32_t;
using ULONG = std::uint32_t;
using D3DVALUE = float;

struct GUID
{
    std::uint32_t data1;
    std::uint16_t data2, data3;
    std::uint8_t data4[8];
    friend bool operator==(const GUID &, const GUID &) = default;
};
static_assert(sizeof(GUID) == 16);

inline constexpr GUID IID_IUnknown{0x00000000u, 0x0000u, 0x0000u, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
inline constexpr GUID IID_IDirectSound{0x279afa83u, 0x4981u, 0x11ceu, {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
inline constexpr GUID IID_IDirectSound3DListener{0x279afa84u, 0x4981u, 0x11ceu,
                                                 {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
inline constexpr GUID IID_IDirectSoundBuffer{0x279afa85u, 0x4981u, 0x11ceu,
                                             {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
inline constexpr GUID IID_IDirectSound3DBuffer{0x279afa86u, 0x4981u, 0x11ceu,
                                               {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
inline constexpr GUID IID_IKsPropertySet{0x31efac30u, 0x515cu, 0x11d0u, {0xa9, 0xaa, 0x00, 0xaa, 0x00, 0x61, 0xbe, 0x93}};

// HRESULT values of dsound.h / winerror.h (MAKE_DSHRESULT(code) = 0x88780000 | code).
inline constexpr HRESULT DS_OK = 0;
inline constexpr HRESULT DSERR_ALLOCATED = HRESULT(0x8878000Au);
inline constexpr HRESULT DSERR_CONTROLUNAVAIL = HRESULT(0x8878001Eu);
inline constexpr HRESULT DSERR_INVALIDPARAM = HRESULT(0x80070057u); // E_INVALIDARG
inline constexpr HRESULT DSERR_INVALIDCALL = HRESULT(0x88780032u);
inline constexpr HRESULT DSERR_GENERIC = HRESULT(0x80004005u); // E_FAIL
inline constexpr HRESULT DSERR_PRIOLEVELNEEDED = HRESULT(0x88780046u);
inline constexpr HRESULT DSERR_OUTOFMEMORY = HRESULT(0x8007000Eu);
inline constexpr HRESULT DSERR_BADFORMAT = HRESULT(0x88780064u);
inline constexpr HRESULT DSERR_UNSUPPORTED = HRESULT(0x80004001u); // E_NOTIMPL
inline constexpr HRESULT DSERR_NODRIVER = HRESULT(0x88780078u);
inline constexpr HRESULT DSERR_ALREADYINITIALIZED = HRESULT(0x88780082u);
inline constexpr HRESULT DSERR_NOAGGREGATION = HRESULT(0x80040110u); // CLASS_E_NOAGGREGATION
inline constexpr HRESULT DSERR_NOINTERFACE = HRESULT(0x80004002u); // E_NOINTERFACE
inline constexpr HRESULT E_PROP_ID_UNSUPPORTED = HRESULT(0x80070490u);

inline constexpr DWORD DSSCL_NORMAL = 1, DSSCL_PRIORITY = 2, DSSCL_EXCLUSIVE = 3, DSSCL_WRITEPRIMARY = 4;
inline constexpr DWORD DSBCAPS_PRIMARYBUFFER = 0x1, DSBCAPS_STATIC = 0x2, DSBCAPS_LOCHARDWARE = 0x4,
                       DSBCAPS_LOCSOFTWARE = 0x8, DSBCAPS_CTRL3D = 0x10, DSBCAPS_CTRLFREQUENCY = 0x20,
                       DSBCAPS_CTRLPAN = 0x40, DSBCAPS_CTRLVOLUME = 0x80, DSBCAPS_CTRLPOSITIONNOTIFY = 0x100,
                       DSBCAPS_CTRLFX = 0x200, DSBCAPS_STICKYFOCUS = 0x4000, DSBCAPS_GLOBALFOCUS = 0x8000,
                       DSBCAPS_GETCURRENTPOSITION2 = 0x10000, DSBCAPS_MUTE3DATMAXDISTANCE = 0x20000,
                       DSBCAPS_LOCDEFER = 0x40000;
inline constexpr DWORD DSBPLAY_LOOPING = 0x1;
inline constexpr DWORD DSBSTATUS_PLAYING = 0x1, DSBSTATUS_BUFFERLOST = 0x2, DSBSTATUS_LOOPING = 0x4;
inline constexpr DWORD DSBLOCK_FROMWRITECURSOR = 0x1, DSBLOCK_ENTIREBUFFER = 0x2;
inline constexpr LONG DSBVOLUME_MIN = -10000, DSBVOLUME_MAX = 0, DSBPAN_LEFT = -10000, DSBPAN_CENTER = 0,
                      DSBPAN_RIGHT = 10000;
inline constexpr DWORD DSBFREQUENCY_ORIGINAL = 0, DSBFREQUENCY_MIN = 100, DSBFREQUENCY_MAX = 200000;
inline constexpr DWORD DSBSIZE_MIN = 4, DSBSIZE_MAX = 0x0FFFFFFF;
inline constexpr DWORD DS3DMODE_NORMAL = 0, DS3DMODE_HEADRELATIVE = 1, DS3DMODE_DISABLE = 2;
inline constexpr DWORD DS3D_IMMEDIATE = 0, DS3D_DEFERRED = 1;
inline constexpr DWORD DS3D_MINCONEANGLE = 0, DS3D_MAXCONEANGLE = 360;
inline constexpr float DS3D_DEFAULTMINDISTANCE = 1.0f, DS3D_DEFAULTMAXDISTANCE = 1000000000.0f;
inline constexpr float DS3D_MINROLLOFFFACTOR = 0.0f, DS3D_MAXROLLOFFFACTOR = 10.0f;
inline constexpr float DS3D_MINDOPPLERFACTOR = 0.0f, DS3D_MAXDOPPLERFACTOR = 10.0f;
inline constexpr DWORD DSSPEAKER_STEREO = 4;
inline constexpr DWORD DSCAPS_PRIMARYMONO = 0x1, DSCAPS_PRIMARYSTEREO = 0x2, DSCAPS_PRIMARY8BIT = 0x4,
                       DSCAPS_PRIMARY16BIT = 0x8, DSCAPS_CONTINUOUSRATE = 0x10, DSCAPS_SECONDARYMONO = 0x100,
                       DSCAPS_SECONDARYSTEREO = 0x200, DSCAPS_SECONDARY8BIT = 0x400,
                       DSCAPS_SECONDARY16BIT = 0x800;
inline constexpr DWORD KSPROPERTY_SUPPORT_GET = 1, KSPROPERTY_SUPPORT_SET = 2;
inline constexpr std::uint16_t WAVE_FORMAT_PCM = 1;

#pragma pack(push, 1)
struct WAVEFORMATEX
{
    std::uint16_t wFormatTag, nChannels;
    DWORD nSamplesPerSec, nAvgBytesPerSec;
    std::uint16_t nBlockAlign, wBitsPerSample, cbSize;
};
#pragma pack(pop)
static_assert(sizeof(WAVEFORMATEX) == 18);
struct D3DVECTOR
{
    D3DVALUE x, y, z;
};
struct DSBUFFERDESC
{
    DWORD dwSize, dwFlags, dwBufferBytes, dwReserved;
    WAVEFORMATEX *lpwfxFormat;
    GUID guid3DAlgorithm; // read only when dwSize == sizeof(DSBUFFERDESC)
};
// sizeof(DSBUFFERDESC1), the DirectX 6 layout without guid3DAlgorithm: 20 bytes on 32-bit
// Windows (the source's dwSize), 24 on 64-bit. CreateSoundBuffer accepts it or
// sizeof(DSBUFFERDESC) of the same build, as DirectSound does.
inline constexpr DWORD DSBUFFERDESC1_SIZE = 16 + sizeof(void *);
struct DSCAPS
{
    DWORD dwSize, dwFlags, dwMinSecondarySampleRate, dwMaxSecondarySampleRate, dwPrimaryBuffers,
        dwMaxHwMixingAllBuffers, dwMaxHwMixingStaticBuffers, dwMaxHwMixingStreamingBuffers,
        dwFreeHwMixingAllBuffers, dwFreeHwMixingStaticBuffers, dwFreeHwMixingStreamingBuffers,
        dwMaxHw3DAllBuffers, dwMaxHw3DStaticBuffers, dwMaxHw3DStreamingBuffers, dwFreeHw3DAllBuffers,
        dwFreeHw3DStaticBuffers, dwFreeHw3DStreamingBuffers, dwTotalHwMemBytes, dwFreeHwMemBytes,
        dwMaxContigFreeHwMemBytes, dwUnlockTransferRateHwBuffers, dwPlayCpuOverheadSwBuffers, dwReserved1,
        dwReserved2;
};
static_assert(sizeof(DSCAPS) == 96);
struct DSBCAPS
{
    DWORD dwSize, dwFlags, dwBufferBytes, dwUnlockTransferRate, dwPlayCpuOverhead;
};
struct DS3DBUFFER
{
    DWORD dwSize;
    D3DVECTOR vPosition, vVelocity;
    DWORD dwInsideConeAngle, dwOutsideConeAngle;
    D3DVECTOR vConeOrientation;
    LONG lConeOutsideVolume;
    D3DVALUE flMinDistance, flMaxDistance;
    DWORD dwMode;
};
static_assert(sizeof(DS3DBUFFER) == 64);
struct DS3DLISTENER
{
    DWORD dwSize;
    D3DVECTOR vPosition, vVelocity, vOrientFront, vOrientTop;
    D3DVALUE flDistanceFactor, flRolloffFactor, flDopplerFactor;
};
static_assert(sizeof(DS3DLISTENER) == 64);

struct IUnknown
{
    virtual HRESULT QueryInterface(const GUID &iid, void **object) = 0;
    virtual ULONG AddRef() = 0;
    virtual ULONG Release() = 0;

  protected:
    ~IUnknown() = default;
};
struct IDirectSoundBuffer;
struct IDirectSound : IUnknown
{
    virtual HRESULT CreateSoundBuffer(const DSBUFFERDESC *desc, IDirectSoundBuffer **buffer, IUnknown *outer) = 0;
    virtual HRESULT GetCaps(DSCAPS *caps) = 0;
    virtual HRESULT DuplicateSoundBuffer(IDirectSoundBuffer *original, IDirectSoundBuffer **duplicate) = 0;
    virtual HRESULT SetCooperativeLevel(std::uintptr_t window, DWORD level) = 0;
    virtual HRESULT Compact() = 0;
    virtual HRESULT GetSpeakerConfig(DWORD *config) = 0;
    virtual HRESULT SetSpeakerConfig(DWORD config) = 0;
    virtual HRESULT Initialize(const GUID *device) = 0;

  protected:
    ~IDirectSound() = default;
};
struct IDirectSoundBuffer : IUnknown
{
    virtual HRESULT GetCaps(DSBCAPS *caps) = 0;
    virtual HRESULT GetCurrentPosition(DWORD *play, DWORD *write) = 0;
    virtual HRESULT GetFormat(WAVEFORMATEX *format, DWORD size, DWORD *written) = 0;
    virtual HRESULT GetVolume(LONG *volume) = 0;
    virtual HRESULT GetPan(LONG *pan) = 0;
    virtual HRESULT GetFrequency(DWORD *frequency) = 0;
    virtual HRESULT GetStatus(DWORD *status) = 0;
    virtual HRESULT Initialize(IDirectSound *device, const DSBUFFERDESC *desc) = 0;
    virtual HRESULT Lock(DWORD offset, DWORD bytes, void **first, DWORD *first_bytes, void **second,
                         DWORD *second_bytes, DWORD flags) = 0;
    virtual HRESULT Play(DWORD reserved, DWORD priority, DWORD flags) = 0;
    virtual HRESULT SetCurrentPosition(DWORD position) = 0;
    virtual HRESULT SetFormat(const WAVEFORMATEX *format) = 0;
    virtual HRESULT SetVolume(LONG volume) = 0;
    virtual HRESULT SetPan(LONG pan) = 0;
    virtual HRESULT SetFrequency(DWORD frequency) = 0;
    virtual HRESULT Stop() = 0;
    virtual HRESULT Unlock(void *first, DWORD first_bytes, void *second, DWORD second_bytes) = 0;
    virtual HRESULT Restore() = 0;

  protected:
    ~IDirectSoundBuffer() = default;
};
struct IDirectSound3DBuffer : IUnknown
{
    virtual HRESULT GetAllParameters(DS3DBUFFER *parameters) = 0;
    virtual HRESULT GetConeAngles(DWORD *inside, DWORD *outside) = 0;
    virtual HRESULT GetConeOrientation(D3DVECTOR *orientation) = 0;
    virtual HRESULT GetConeOutsideVolume(LONG *volume) = 0;
    virtual HRESULT GetMaxDistance(D3DVALUE *distance) = 0;
    virtual HRESULT GetMinDistance(D3DVALUE *distance) = 0;
    virtual HRESULT GetMode(DWORD *mode) = 0;
    virtual HRESULT GetPosition(D3DVECTOR *position) = 0;
    virtual HRESULT GetVelocity(D3DVECTOR *velocity) = 0;
    virtual HRESULT SetAllParameters(const DS3DBUFFER *parameters, DWORD apply) = 0;
    virtual HRESULT SetConeAngles(DWORD inside, DWORD outside, DWORD apply) = 0;
    virtual HRESULT SetConeOrientation(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply) = 0;
    virtual HRESULT SetConeOutsideVolume(LONG volume, DWORD apply) = 0;
    virtual HRESULT SetMaxDistance(D3DVALUE distance, DWORD apply) = 0;
    virtual HRESULT SetMinDistance(D3DVALUE distance, DWORD apply) = 0;
    virtual HRESULT SetMode(DWORD mode, DWORD apply) = 0;
    virtual HRESULT SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply) = 0;
    virtual HRESULT SetVelocity(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply) = 0;

  protected:
    ~IDirectSound3DBuffer() = default;
};
struct IDirectSound3DListener : IUnknown
{
    virtual HRESULT GetAllParameters(DS3DLISTENER *parameters) = 0;
    virtual HRESULT GetDistanceFactor(D3DVALUE *factor) = 0;
    virtual HRESULT GetDopplerFactor(D3DVALUE *factor) = 0;
    virtual HRESULT GetOrientation(D3DVECTOR *front, D3DVECTOR *top) = 0;
    virtual HRESULT GetPosition(D3DVECTOR *position) = 0;
    virtual HRESULT GetRolloffFactor(D3DVALUE *factor) = 0;
    virtual HRESULT GetVelocity(D3DVECTOR *velocity) = 0;
    virtual HRESULT SetAllParameters(const DS3DLISTENER *parameters, DWORD apply) = 0;
    virtual HRESULT SetDistanceFactor(D3DVALUE factor, DWORD apply) = 0;
    virtual HRESULT SetDopplerFactor(D3DVALUE factor, DWORD apply) = 0;
    virtual HRESULT SetOrientation(D3DVALUE front_x, D3DVALUE front_y, D3DVALUE front_z, D3DVALUE top_x,
                                   D3DVALUE top_y, D3DVALUE top_z, DWORD apply) = 0;
    virtual HRESULT SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply) = 0;
    virtual HRESULT SetRolloffFactor(D3DVALUE factor, DWORD apply) = 0;
    virtual HRESULT SetVelocity(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply) = 0;
    virtual HRESULT CommitDeferredSettings() = 0;

  protected:
    ~IDirectSound3DListener() = default;
};
struct IKsPropertySet : IUnknown
{
    virtual HRESULT Get(const GUID &set, ULONG id, void *instance, ULONG instance_bytes, void *data,
                        ULONG data_bytes, ULONG *returned) = 0;
    virtual HRESULT Set(const GUID &set, ULONG id, void *instance, ULONG instance_bytes, void *data,
                        ULONG data_bytes) = 0;
    virtual HRESULT QuerySupport(const GUID &set, ULONG id, ULONG *support) = 0;

  protected:
    ~IKsPropertySet() = default;
};

struct SoftDirectSoundConfig
{
    DWORD output_rate = 48000;
    // The write cursor leads the play cursor by this many output frames (converted to the
    // buffer's rate): the part of the buffer the next mixing period may already read.
    DWORD write_lead_frames = 480;
    // A change of volume, pan or 3D gains is ramped linearly over this many output frames
    // (5 ms at 48 kHz) so that it does not click; 0 applies it at once.
    DWORD gain_ramp_frames = 240;
    // Hardware buffers GetCaps reports (all mixing and 3D counts). A software device reports 0,
    // as DirectSound does on Windows Vista and later; nothing else depends on this value.
    DWORD hardware_3d_buffers = 0;
};
// The audio-thread side of one device: interleaved stereo float at output_rate. Stays valid
// after the last IDirectSound reference is released (it then renders silence). As in
// DirectSound, releasing the last device reference frees every buffer of the device: their
// interface pointers must not be used afterwards.
class SoftMixer
{
  public:
    virtual ~SoftMixer() = default;
    virtual DWORD output_rate() const noexcept = 0;
    virtual void render(std::span<float> interleaved_stereo) noexcept = 0;
    virtual std::uint64_t rendered_frames() const noexcept = 0;
};
// DirectSoundCreate(NULL, &device, NULL) for the software device. The caller owns one
// reference to *device; *mixer (optional) is the output side.
HRESULT soft_direct_sound_create(const SoftDirectSoundConfig &config, IDirectSound **device,
                                 std::shared_ptr<SoftMixer> *mixer);
} // namespace sgn::platform::dsound
