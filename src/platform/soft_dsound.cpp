#include "sgn/platform/soft_dsound.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <list>
#include <mutex>
#include <new>
#include <vector>

// NEW, porting macOS/Linux (Fase 3.3): software DirectSound, see the header. Rules that come
// from the DirectSound reference are marked "doc"; choices the documentation leaves open are
// marked "choice" and are listed in docs/PORTING-STATUS.md.
namespace sgn::platform::dsound
{
namespace
{
constexpr double speed_of_sound = 343.5; // choice: X3DAUDIO_SPEED_OF_SOUND, metres per second

struct Spatial
{
    D3DVECTOR position{}, velocity{};
    DWORD inside = DS3D_MAXCONEANGLE, outside = DS3D_MAXCONEANGLE;
    D3DVECTOR cone{0, 0, 1};
    LONG outside_volume = DSBVOLUME_MAX;
    D3DVALUE min_distance = DS3D_DEFAULTMINDISTANCE, max_distance = DS3D_DEFAULTMAXDISTANCE;
    DWORD mode = DS3DMODE_NORMAL;
};
struct ListenerParameters
{
    D3DVECTOR position{}, velocity{}, front{0, 0, 1}, top{0, 1, 0};
    D3DVALUE distance_factor = 1, rolloff_factor = 1, doppler_factor = 1;
};
// Deferred 3D settings (doc): DS3D_DEFERRED changes only the pending copy, DS3D_IMMEDIATE
// changes both, CommitDeferredSettings copies pending to committed.
template <class T> struct Deferrable
{
    T committed{}, pending{};
    bool dirty{};
    template <class F> HRESULT set(DWORD apply, F &&change)
    {
        if (apply == DS3D_IMMEDIATE)
            change(committed);
        else if (apply != DS3D_DEFERRED)
            return DSERR_INVALIDPARAM;
        else
            dirty = true;
        change(pending);
        return DS_OK;
    }
    void commit()
    {
        if (dirty)
            committed = pending;
        dirty = false;
    }
};

// Mixer state of one buffer, read by the audio thread under Core::mutex.
struct Voice
{
    std::shared_ptr<std::vector<std::uint8_t>> data; // shared by DuplicateSoundBuffer (doc)
    WAVEFORMATEX format{};
    DWORD flags{}, frames{};
    DWORD frequency{};
    LONG volume = DSBVOLUME_MAX, pan = DSBPAN_CENTER;
    bool playing{}, looping{};
    std::uint64_t position{}; // frames, 32.32 fixed point
    Deferrable<Spatial> spatial;
    // Channel gains actually applied, moving toward the target set by volume, pan and 3D.
    bool ramp_started{};
    double left{}, right{}, target_left{}, target_right{}, step_left{}, step_right{};
};

double gain(LONG hundredths_db) noexcept
{
    return std::pow(10.0, double(hundredths_db) / 2000.0); // doc: hundredths of a decibel
}
struct Vec
{
    double x, y, z;
};
Vec vec(const D3DVECTOR &v) noexcept
{
    return {v.x, v.y, v.z};
}
Vec operator-(Vec a, Vec b) noexcept
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
double dot(Vec a, Vec b) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
Vec cross(Vec a, Vec b) noexcept
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double length(Vec v) noexcept
{
    return std::sqrt(dot(v, v));
}
bool normalize(Vec &v) noexcept
{
    const double n = length(v);
    if (!(n > 0) || !std::isfinite(n))
        return false;
    v = {v.x / n, v.y / n, v.z / n};
    return true;
}

bool supported_pcm(const WAVEFORMATEX &f) noexcept
{
    return f.wFormatTag == WAVE_FORMAT_PCM && (f.nChannels == 1 || f.nChannels == 2) &&
           (f.wBitsPerSample == 8 || f.wBitsPerSample == 16);
}
bool consistent_pcm(const WAVEFORMATEX &f) noexcept
{
    return f.nSamplesPerSec >= DSBFREQUENCY_MIN && f.nSamplesPerSec <= DSBFREQUENCY_MAX &&
           f.nBlockAlign == f.nChannels * (f.wBitsPerSample / 8) &&
           f.nAvgBytesPerSec == f.nSamplesPerSec * f.nBlockAlign;
}
float sample(const std::uint8_t *frame, unsigned channel, unsigned bits) noexcept
{
    if (bits == 8)
        return (float(frame[channel]) - 128.0f) / 128.0f; // 8-bit PCM is unsigned
    std::int16_t value;
    std::memcpy(&value, frame + channel * 2, 2); // little-endian hosts only (checked below)
    return float(value) / 32768.0f;
}
static_assert(std::endian::native == std::endian::little);

class Buffer;
struct Core final : SoftMixer
{
    const SoftDirectSoundConfig config;
    mutable std::mutex mutex;
    std::vector<Voice *> voices;
    Deferrable<ListenerParameters> listener;
    WAVEFORMATEX primary_format{WAVE_FORMAT_PCM, 2, 22050, 44100, 2, 8, 0}; // doc: default primary format
    LONG master_volume = DSBVOLUME_MAX, master_pan = DSBPAN_CENTER;
    bool device_alive = true;
    std::uint64_t frames{};
    // Owner-thread state.
    DWORD cooperative_level{};
    DWORD speaker_config = DSSPEAKER_STEREO;
    Buffer *primary{};
    std::vector<Buffer *> objects; // every buffer of the device, freed with it

    explicit Core(const SoftDirectSoundConfig &c) : config(c) {}
    DWORD output_rate() const noexcept override
    {
        return config.output_rate;
    }
    std::uint64_t rendered_frames() const noexcept override
    {
        std::lock_guard lock(mutex);
        return frames;
    }
    // Playback ratio of a voice including the Doppler shift; called under the mutex.
    double doppler(const Voice &v) const noexcept;
    void gains(const Voice &v, double &left, double &right) const noexcept;
    void mix(Voice &v, std::span<float> out) noexcept;
    void render(std::span<float> out) noexcept override
    {
        std::fill(out.begin(), out.end(), 0.0f);
        std::lock_guard lock(mutex);
        frames += out.size() / 2;
        if (!device_alive)
            return;
        for (auto *v : voices)
            if (v->playing)
                mix(*v, out);
        const double master = gain(master_volume);
        const double left = master * (master_pan > 0 ? gain(-master_pan) : 1.0);
        const double right = master * (master_pan < 0 ? gain(master_pan) : 1.0);
        for (std::size_t i = 0; i + 1 < out.size(); i += 2)
        {
            out[i] = std::clamp(float(out[i] * left), -1.0f, 1.0f); // choice: saturate like an integer mix
            out[i + 1] = std::clamp(float(out[i + 1] * right), -1.0f, 1.0f);
        }
    }
    DWORD frequency_lead(const Voice &v) const noexcept
    {
        const double frames_ahead =
            std::ceil(double(config.write_lead_frames) * double(v.frequency) * doppler(v) / config.output_rate);
        return DWORD(std::min<double>(frames_ahead, v.frames));
    }
};

double Core::doppler(const Voice &v) const noexcept
{
    const auto &s = v.spatial.committed;
    const auto &l = listener.committed;
    if (!(v.flags & DSBCAPS_CTRL3D) || s.mode == DS3DMODE_DISABLE || l.doppler_factor == 0)
        return 1.0;
    // Head-relative: positions and velocities are relative to a listener at rest (doc).
    const Vec listener_position = s.mode == DS3DMODE_HEADRELATIVE ? Vec{} : vec(l.position);
    const Vec listener_velocity = s.mode == DS3DMODE_HEADRELATIVE ? Vec{} : vec(l.velocity);
    Vec toward_source = vec(s.position) - listener_position;
    if (!normalize(toward_source))
        return 1.0;
    // Classic Doppler shift: f' = f (c + v_listener) / (c + v_source), velocities projected on
    // the listener-to-source axis, scaled to metres per second by the distance factor (doc:
    // "metres per vector unit") and by the Doppler factor (doc: 1 = real world).
    const double scale = double(l.distance_factor) * double(l.doppler_factor);
    const double limit = speed_of_sound / 2; // choice: keeps the ratio within [1/3, 3]
    const double toward = std::clamp(dot(listener_velocity, toward_source) * scale, -limit, limit);
    const double away = std::clamp(dot(vec(s.velocity), toward_source) * scale, -limit, limit);
    return (speed_of_sound + toward) / (speed_of_sound + away);
}

void Core::gains(const Voice &v, double &left, double &right) const noexcept
{
    const double volume = gain(v.volume);
    const auto &s = v.spatial.committed;
    if (!(v.flags & DSBCAPS_CTRL3D) || s.mode == DS3DMODE_DISABLE)
    {
        // doc: pan attenuates the opposite channel by |pan| hundredths of dB.
        left = volume * (v.pan > 0 ? gain(-v.pan) : 1.0);
        right = volume * (v.pan < 0 ? gain(v.pan) : 1.0);
        return;
    }
    const auto &l = listener.committed;
    const bool relative = s.mode == DS3DMODE_HEADRELATIVE;
    const Vec offset = vec(s.position) - (relative ? Vec{} : vec(l.position));
    const double distance = length(offset);
    // doc: no attenuation inside the minimum distance; beyond it the gain is
    // min / (min + rolloff (d - min)); beyond the maximum distance the attenuation stops
    // growing, or the sound is muted with DSBCAPS_MUTE3DATMAXDISTANCE.
    double attenuation = 1.0;
    const double minimum = s.min_distance, maximum = s.max_distance;
    if (distance > maximum && (v.flags & DSBCAPS_MUTE3DATMAXDISTANCE))
        attenuation = 0.0;
    else
    {
        const double d = std::min(distance, maximum);
        if (d > minimum)
            attenuation = minimum / (minimum + double(l.rolloff_factor) * (d - minimum));
    }
    // doc: sound cones. Full volume inside the inside angle, the outside volume outside the
    // outside angle; choice: linear in hundredths of dB between them.
    if (s.inside != DS3D_MAXCONEANGLE || s.outside != DS3D_MAXCONEANGLE)
    {
        Vec axis = vec(s.cone), toward_listener = Vec{} - offset;
        if (normalize(axis) && normalize(toward_listener))
        {
            const double angle = std::acos(std::clamp(dot(axis, toward_listener), -1.0, 1.0)) * 180.0 / 3.14159265358979323846;
            const double inner = s.inside / 2.0, outer = std::max<double>(s.outside / 2.0, inner);
            double hundredths = 0;
            if (angle >= outer)
                hundredths = s.outside_volume;
            else if (angle > inner)
                hundredths = s.outside_volume * (angle - inner) / (outer - inner);
            attenuation *= gain(LONG(std::lround(hundredths)));
        }
    }
    // choice: stereo position from the azimuth in the listener's frame (x right, y up, z front,
    // left-handed as DirectSound), sine of the azimuth s in [-1, 1], balance law
    // L = min(1, sqrt2 cos t), R = min(1, sqrt2 sin t), t = (s + 1) pi / 4: both 1 straight ahead.
    Vec front = relative ? Vec{0, 0, 1} : vec(l.front), top = relative ? Vec{0, 1, 0} : vec(l.top);
    if (!normalize(front))
        front = {0, 0, 1};
    Vec right_axis = cross(top, front);
    if (!normalize(right_axis))
        right_axis = {1, 0, 0};
    const double x = dot(offset, right_axis), z = dot(offset, front);
    const double horizontal = std::sqrt(x * x + z * z);
    const double sine = horizontal > 0 ? x / horizontal : 0.0;
    const double t = (sine + 1.0) * 3.14159265358979323846 / 4.0;
    left = volume * attenuation * std::min(1.0, std::sqrt(2.0) * std::cos(t));
    right = volume * attenuation * std::min(1.0, std::sqrt(2.0) * std::sin(t));
}

void Core::mix(Voice &v, std::span<float> out) noexcept
{
    double left, right;
    gains(v, left, right);
    // choice: a change of the channel gains reaches its new value linearly in
    // config.gain_ramp_frames output frames instead of jumping at a mixing-period boundary,
    // which would click; a buffer that starts playing starts directly at its gains.
    const DWORD ramp = config.gain_ramp_frames;
    if (!v.ramp_started || ramp == 0)
    {
        v.left = v.target_left = left;
        v.right = v.target_right = right;
        v.step_left = v.step_right = 0;
        v.ramp_started = true;
    }
    else if (left != v.target_left || right != v.target_right)
    {
        v.target_left = left;
        v.target_right = right;
        v.step_left = (left - v.left) / ramp;
        v.step_right = (right - v.right) / ramp;
    }
    const auto approach = [](double &current, double target, double step) {
        if (step == 0)
            return;
        current += step;
        if ((step > 0 && current >= target) || (step < 0 && current <= target))
            current = target;
    };
    // choice: linear interpolation between neighbouring frames, 32.32 fixed-point position.
    const double ratio = double(v.frequency) * doppler(v) / double(config.output_rate);
    const auto step = std::uint64_t(std::llround(ratio * 4294967296.0));
    const std::uint8_t *bytes = v.data->data();
    const unsigned align = v.format.nBlockAlign, bits = v.format.wBitsPerSample;
    const bool stereo = v.format.nChannels == 2;
    const std::uint64_t end = std::uint64_t(v.frames) << 32;
    for (std::size_t i = 0; i + 1 < out.size(); i += 2)
    {
        const auto index = DWORD(v.position >> 32);
        const DWORD next = index + 1 < v.frames ? index + 1 : (v.looping ? 0 : index);
        const float fraction = float(double(v.position & 0xffffffffu) / 4294967296.0);
        const auto *a = bytes + std::size_t(index) * align, *b = bytes + std::size_t(next) * align;
        const float a0 = sample(a, 0, bits), b0 = sample(b, 0, bits);
        const float a1 = stereo ? sample(a, 1, bits) : a0, b1 = stereo ? sample(b, 1, bits) : b0;
        out[i] += float((a0 + (b0 - a0) * fraction) * v.left);
        out[i + 1] += float((a1 + (b1 - a1) * fraction) * v.right);
        approach(v.left, v.target_left, v.step_left);
        approach(v.right, v.target_right, v.step_right);
        if (v.left == v.target_left && v.right == v.target_right)
            v.step_left = v.step_right = 0;
        v.position += step;
        if (v.position >= end)
        {
            if (!v.looping)
            {
                // choice: a finished one-shot buffer stops with its cursor at the start, so Play
                // replays it from the beginning.
                v.playing = false;
                v.position = 0;
                return;
            }
            v.position %= end;
        }
    }
}

class Device;
class Buffer final : public IDirectSoundBuffer
{
    struct LockRecord
    {
        DWORD offset, first, second;
        std::vector<std::uint8_t> staging;
    };
    struct Spatial3D final : IDirectSound3DBuffer
    {
        Buffer &owner;
        explicit Spatial3D(Buffer &b) : owner(b) {}
        HRESULT QueryInterface(const GUID &iid, void **object) override
        {
            return owner.QueryInterface(iid, object);
        }
        ULONG AddRef() override
        {
            return ++owner.refs_3d;
        }
        ULONG Release() override
        {
            return owner.release(owner.refs_3d);
        }
        HRESULT get(void *out, auto &&read)
        {
            if (!out)
                return DSERR_INVALIDPARAM;
            std::lock_guard lock(owner.core->mutex);
            read(owner.voice.spatial.pending);
            return DS_OK;
        }
        HRESULT set(DWORD apply, auto &&change)
        {
            std::lock_guard lock(owner.core->mutex);
            return owner.voice.spatial.set(apply, change);
        }
        HRESULT GetAllParameters(DS3DBUFFER *p) override
        {
            if (p && p->dwSize != sizeof(DS3DBUFFER))
                return DSERR_INVALIDPARAM;
            return get(p, [&](const Spatial &s) {
                *p = {sizeof(DS3DBUFFER), s.position, s.velocity, s.inside, s.outside, s.cone, s.outside_volume,
                      s.min_distance, s.max_distance, s.mode};
            });
        }
        HRESULT GetConeAngles(DWORD *inside, DWORD *outside) override
        {
            if (!inside && !outside)
                return DSERR_INVALIDPARAM;
            std::lock_guard lock(owner.core->mutex);
            if (inside)
                *inside = owner.voice.spatial.pending.inside;
            if (outside)
                *outside = owner.voice.spatial.pending.outside;
            return DS_OK;
        }
        HRESULT GetConeOrientation(D3DVECTOR *o) override
        {
            return get(o, [&](const Spatial &s) { *o = s.cone; });
        }
        HRESULT GetConeOutsideVolume(LONG *o) override
        {
            return get(o, [&](const Spatial &s) { *o = s.outside_volume; });
        }
        HRESULT GetMaxDistance(D3DVALUE *o) override
        {
            return get(o, [&](const Spatial &s) { *o = s.max_distance; });
        }
        HRESULT GetMinDistance(D3DVALUE *o) override
        {
            return get(o, [&](const Spatial &s) { *o = s.min_distance; });
        }
        HRESULT GetMode(DWORD *o) override
        {
            return get(o, [&](const Spatial &s) { *o = s.mode; });
        }
        HRESULT GetPosition(D3DVECTOR *o) override
        {
            return get(o, [&](const Spatial &s) { *o = s.position; });
        }
        HRESULT GetVelocity(D3DVECTOR *o) override
        {
            return get(o, [&](const Spatial &s) { *o = s.velocity; });
        }
        HRESULT SetAllParameters(const DS3DBUFFER *p, DWORD apply) override
        {
            // doc: dwSize, cone angles 0..360, cone volume -10000..0, mode 0..2. Nothing changes
            // when a field is invalid.
            if (!p || p->dwSize != sizeof(DS3DBUFFER) || p->dwInsideConeAngle > DS3D_MAXCONEANGLE ||
                p->dwOutsideConeAngle > DS3D_MAXCONEANGLE || p->lConeOutsideVolume < DSBVOLUME_MIN ||
                p->lConeOutsideVolume > DSBVOLUME_MAX || p->dwMode > DS3DMODE_DISABLE)
                return DSERR_INVALIDPARAM;
            return set(apply, [&](Spatial &s) {
                s = {p->vPosition, p->vVelocity, p->dwInsideConeAngle, p->dwOutsideConeAngle, p->vConeOrientation,
                     p->lConeOutsideVolume, p->flMinDistance, p->flMaxDistance, p->dwMode};
            });
        }
        HRESULT SetConeAngles(DWORD inside, DWORD outside, DWORD apply) override
        {
            if (inside > DS3D_MAXCONEANGLE || outside > DS3D_MAXCONEANGLE)
                return DSERR_INVALIDPARAM;
            return set(apply, [&](Spatial &s) {
                s.inside = inside;
                s.outside = outside;
            });
        }
        HRESULT SetConeOrientation(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply) override
        {
            return set(apply, [&](Spatial &s) { s.cone = {x, y, z}; });
        }
        HRESULT SetConeOutsideVolume(LONG volume, DWORD apply) override
        {
            if (volume < DSBVOLUME_MIN || volume > DSBVOLUME_MAX)
                return DSERR_INVALIDPARAM;
            return set(apply, [&](Spatial &s) { s.outside_volume = volume; });
        }
        HRESULT SetMaxDistance(D3DVALUE d, DWORD apply) override
        {
            return set(apply, [&](Spatial &s) { s.max_distance = d; });
        }
        HRESULT SetMinDistance(D3DVALUE d, DWORD apply) override
        {
            return set(apply, [&](Spatial &s) { s.min_distance = d; });
        }
        HRESULT SetMode(DWORD mode, DWORD apply) override
        {
            if (mode > DS3DMODE_DISABLE)
                return DSERR_INVALIDPARAM;
            return set(apply, [&](Spatial &s) { s.mode = mode; });
        }
        HRESULT SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply) override
        {
            return set(apply, [&](Spatial &s) { s.position = {x, y, z}; });
        }
        HRESULT SetVelocity(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply) override
        {
            return set(apply, [&](Spatial &s) { s.velocity = {x, y, z}; });
        }
    };
    struct Listener final : IDirectSound3DListener
    {
        Buffer &owner;
        explicit Listener(Buffer &b) : owner(b) {}
        HRESULT QueryInterface(const GUID &iid, void **object) override
        {
            return owner.QueryInterface(iid, object);
        }
        ULONG AddRef() override
        {
            return ++owner.refs_listener;
        }
        ULONG Release() override
        {
            return owner.release(owner.refs_listener);
        }
        HRESULT get(void *out, auto &&read)
        {
            if (!out)
                return DSERR_INVALIDPARAM;
            std::lock_guard lock(owner.core->mutex);
            read(owner.core->listener.pending);
            return DS_OK;
        }
        HRESULT set(DWORD apply, auto &&change)
        {
            std::lock_guard lock(owner.core->mutex);
            return owner.core->listener.set(apply, change);
        }
        static bool factors_valid(D3DVALUE distance, D3DVALUE rolloff, D3DVALUE doppler) noexcept
        {
            // doc: DS3D_MIN/MAXDISTANCEFACTOR (FLT_MIN..FLT_MAX), rolloff and Doppler 0..10.
            return distance > 0 && std::isfinite(distance) && rolloff >= DS3D_MINROLLOFFFACTOR &&
                   rolloff <= DS3D_MAXROLLOFFFACTOR && doppler >= DS3D_MINDOPPLERFACTOR &&
                   doppler <= DS3D_MAXDOPPLERFACTOR;
        }
        HRESULT GetAllParameters(DS3DLISTENER *p) override
        {
            if (p && p->dwSize != sizeof(DS3DLISTENER))
                return DSERR_INVALIDPARAM;
            return get(p, [&](const ListenerParameters &l) {
                *p = {sizeof(DS3DLISTENER), l.position, l.velocity, l.front, l.top, l.distance_factor,
                      l.rolloff_factor, l.doppler_factor};
            });
        }
        HRESULT GetDistanceFactor(D3DVALUE *o) override
        {
            return get(o, [&](const ListenerParameters &l) { *o = l.distance_factor; });
        }
        HRESULT GetDopplerFactor(D3DVALUE *o) override
        {
            return get(o, [&](const ListenerParameters &l) { *o = l.doppler_factor; });
        }
        HRESULT GetOrientation(D3DVECTOR *front, D3DVECTOR *top) override
        {
            if (!front || !top)
                return DSERR_INVALIDPARAM;
            return get(front, [&](const ListenerParameters &l) {
                *front = l.front;
                *top = l.top;
            });
        }
        HRESULT GetPosition(D3DVECTOR *o) override
        {
            return get(o, [&](const ListenerParameters &l) { *o = l.position; });
        }
        HRESULT GetRolloffFactor(D3DVALUE *o) override
        {
            return get(o, [&](const ListenerParameters &l) { *o = l.rolloff_factor; });
        }
        HRESULT GetVelocity(D3DVECTOR *o) override
        {
            return get(o, [&](const ListenerParameters &l) { *o = l.velocity; });
        }
        HRESULT SetAllParameters(const DS3DLISTENER *p, DWORD apply) override
        {
            if (!p || p->dwSize != sizeof(DS3DLISTENER) ||
                !factors_valid(p->flDistanceFactor, p->flRolloffFactor, p->flDopplerFactor))
                return DSERR_INVALIDPARAM;
            return set(apply, [&](ListenerParameters &l) {
                l = {p->vPosition, p->vVelocity, p->vOrientFront, p->vOrientTop, p->flDistanceFactor,
                     p->flRolloffFactor, p->flDopplerFactor};
            });
        }
        HRESULT SetDistanceFactor(D3DVALUE f, DWORD apply) override
        {
            if (!factors_valid(f, 0, 0))
                return DSERR_INVALIDPARAM;
            return set(apply, [&](ListenerParameters &l) { l.distance_factor = f; });
        }
        HRESULT SetDopplerFactor(D3DVALUE f, DWORD apply) override
        {
            if (!factors_valid(1, 0, f))
                return DSERR_INVALIDPARAM;
            return set(apply, [&](ListenerParameters &l) { l.doppler_factor = f; });
        }
        HRESULT SetOrientation(D3DVALUE fx, D3DVALUE fy, D3DVALUE fz, D3DVALUE tx, D3DVALUE ty, D3DVALUE tz,
                               DWORD apply) override
        {
            return set(apply, [&](ListenerParameters &l) {
                l.front = {fx, fy, fz};
                l.top = {tx, ty, tz};
            });
        }
        HRESULT SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply) override
        {
            return set(apply, [&](ListenerParameters &l) { l.position = {x, y, z}; });
        }
        HRESULT SetRolloffFactor(D3DVALUE f, DWORD apply) override
        {
            if (!factors_valid(1, f, 0))
                return DSERR_INVALIDPARAM;
            return set(apply, [&](ListenerParameters &l) { l.rolloff_factor = f; });
        }
        HRESULT SetVelocity(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply) override
        {
            return set(apply, [&](ListenerParameters &l) { l.velocity = {x, y, z}; });
        }
        HRESULT CommitDeferredSettings() override
        {
            // doc: commits the listener and every 3D buffer of the device.
            std::lock_guard lock(owner.core->mutex);
            owner.core->listener.commit();
            for (auto *v : owner.core->voices)
                v->spatial.commit();
            return DS_OK;
        }
    };
    struct Properties final : IKsPropertySet
    {
        Buffer &owner;
        explicit Properties(Buffer &b) : owner(b) {}
        HRESULT QueryInterface(const GUID &iid, void **object) override
        {
            return owner.QueryInterface(iid, object);
        }
        ULONG AddRef() override
        {
            return ++owner.refs_properties;
        }
        ULONG Release() override
        {
            return owner.release(owner.refs_properties);
        }
        // No property set is implemented (no EAX), as on a software DirectSound device.
        HRESULT Get(const GUID &, ULONG, void *, ULONG, void *, ULONG, ULONG *returned) override
        {
            if (returned)
                *returned = 0;
            return E_PROP_ID_UNSUPPORTED;
        }
        HRESULT Set(const GUID &, ULONG, void *, ULONG, void *, ULONG) override
        {
            return E_PROP_ID_UNSUPPORTED;
        }
        HRESULT QuerySupport(const GUID &, ULONG, ULONG *support) override
        {
            if (!support)
                return DSERR_INVALIDPARAM;
            *support = 0;
            return E_PROP_ID_UNSUPPORTED;
        }
    };

    std::shared_ptr<Core> core;
    Voice voice;
    const bool is_primary;
    bool primary_playing{};
    ULONG refs_buffer = 1, refs_3d{}, refs_listener{}, refs_properties{};
    Spatial3D spatial_interface{*this};
    Listener listener_interface{*this};
    Properties property_interface{*this};
    std::list<LockRecord> locks;

    ULONG release(ULONG &count)
    {
        if (count == 0)
            return 0; // an extra Release on a released interface: no effect
        const ULONG left = --count;
        if (refs_buffer == 0 && refs_3d == 0 && refs_listener == 0 && refs_properties == 0)
            delete this;
        return left;
    }
    bool controls(DWORD flag) const noexcept
    {
        return (voice.flags & flag) != 0;
    }

  public:
    Buffer(std::shared_ptr<Core> c, Voice v, bool primary) : core(std::move(c)), voice(std::move(v)), is_primary(primary)
    {
        core->objects.push_back(this);
        if (is_primary)
            return;
        std::lock_guard lock(core->mutex);
        core->voices.push_back(&voice);
    }
    ~Buffer()
    {
        std::erase(core->objects, this);
        if (core->primary == this)
            core->primary = nullptr;
        if (is_primary)
            return;
        std::lock_guard lock(core->mutex);
        std::erase(core->voices, &voice);
    }
    const Voice &state() const noexcept
    {
        return voice;
    }
    bool primary() const noexcept
    {
        return is_primary;
    }

    HRESULT QueryInterface(const GUID &iid, void **object) override
    {
        if (!object)
            return DSERR_INVALIDPARAM;
        *object = nullptr;
        if (iid == IID_IUnknown || iid == IID_IDirectSoundBuffer)
        {
            ++refs_buffer;
            *object = static_cast<IDirectSoundBuffer *>(this);
        }
        else if (iid == IID_IDirectSound3DBuffer && !is_primary && controls(DSBCAPS_CTRL3D))
        {
            ++refs_3d;
            *object = static_cast<IDirectSound3DBuffer *>(&spatial_interface);
        }
        else if (iid == IID_IDirectSound3DListener && is_primary && controls(DSBCAPS_CTRL3D))
        {
            ++refs_listener;
            *object = static_cast<IDirectSound3DListener *>(&listener_interface);
        }
        else if (iid == IID_IKsPropertySet && !is_primary)
        {
            ++refs_properties;
            *object = static_cast<IKsPropertySet *>(&property_interface);
        }
        else
            return DSERR_NOINTERFACE;
        return DS_OK;
    }
    ULONG AddRef() override
    {
        return ++refs_buffer;
    }
    ULONG Release() override
    {
        return release(refs_buffer);
    }
    HRESULT GetCaps(DSBCAPS *caps) override
    {
        if (!caps || caps->dwSize != sizeof(DSBCAPS))
            return DSERR_INVALIDPARAM;
        std::lock_guard lock(core->mutex);
        caps->dwFlags = voice.flags | (is_primary ? 0 : DSBCAPS_LOCSOFTWARE);
        // choice: the primary reports a tenth of a second of its format.
        caps->dwBufferBytes = is_primary ? core->primary_format.nAvgBytesPerSec / 10 / core->primary_format.nBlockAlign *
                                               core->primary_format.nBlockAlign
                                         : DWORD(voice.data->size());
        caps->dwUnlockTransferRate = 0;
        caps->dwPlayCpuOverhead = 0;
        return DS_OK;
    }
    HRESULT GetCurrentPosition(DWORD *play, DWORD *write) override
    {
        if (!play && !write)
            return DSERR_INVALIDPARAM;
        std::lock_guard lock(core->mutex);
        DWORD play_frame = 0, write_frame = 0;
        if (!is_primary)
        {
            play_frame = DWORD(voice.position >> 32);
            write_frame = voice.playing ? (play_frame + core->frequency_lead(voice)) % voice.frames : play_frame;
        }
        const DWORD align = is_primary ? core->primary_format.nBlockAlign : voice.format.nBlockAlign;
        if (play)
            *play = play_frame * align;
        if (write)
            *write = write_frame * align;
        return DS_OK;
    }
    HRESULT GetFormat(WAVEFORMATEX *format, DWORD size, DWORD *written) override
    {
        if (!format && !written)
            return DSERR_INVALIDPARAM;
        if (format && size < sizeof(WAVEFORMATEX))
            return DSERR_INVALIDPARAM;
        std::lock_guard lock(core->mutex);
        if (format)
            *format = is_primary ? core->primary_format : voice.format;
        if (written)
            *written = sizeof(WAVEFORMATEX);
        return DS_OK;
    }
    HRESULT GetVolume(LONG *volume) override
    {
        if (!volume)
            return DSERR_INVALIDPARAM;
        if (!controls(DSBCAPS_CTRLVOLUME))
            return DSERR_CONTROLUNAVAIL;
        std::lock_guard lock(core->mutex);
        *volume = is_primary ? core->master_volume : voice.volume;
        return DS_OK;
    }
    HRESULT GetPan(LONG *pan) override
    {
        if (!pan)
            return DSERR_INVALIDPARAM;
        if (!controls(DSBCAPS_CTRLPAN))
            return DSERR_CONTROLUNAVAIL;
        std::lock_guard lock(core->mutex);
        *pan = is_primary ? core->master_pan : voice.pan;
        return DS_OK;
    }
    HRESULT GetFrequency(DWORD *frequency) override
    {
        if (!frequency)
            return DSERR_INVALIDPARAM;
        if (is_primary || !controls(DSBCAPS_CTRLFREQUENCY))
            return DSERR_CONTROLUNAVAIL;
        std::lock_guard lock(core->mutex);
        *frequency = voice.frequency;
        return DS_OK;
    }
    HRESULT GetStatus(DWORD *status) override
    {
        if (!status)
            return DSERR_INVALIDPARAM;
        std::lock_guard lock(core->mutex);
        const bool playing = is_primary ? primary_playing : voice.playing;
        *status = playing ? (DSBSTATUS_PLAYING | (voice.looping ? DSBSTATUS_LOOPING : 0)) : 0;
        return DS_OK;
    }
    HRESULT Initialize(IDirectSound *, const DSBUFFERDESC *) override
    {
        return DSERR_ALREADYINITIALIZED;
    }
    HRESULT Lock(DWORD offset, DWORD bytes, void **first, DWORD *first_bytes, void **second, DWORD *second_bytes,
                 DWORD flags) override
    {
        if (!first || !first_bytes)
            return DSERR_INVALIDPARAM;
        *first = nullptr;
        *first_bytes = 0;
        if (second)
            *second = nullptr;
        if (second_bytes)
            *second_bytes = 0;
        if (is_primary)
            // choice: the primary buffer is never writable here (no DSSCL_WRITEPRIMARY mixing).
            return core->cooperative_level == DSSCL_WRITEPRIMARY ? DSERR_UNSUPPORTED : DSERR_PRIOLEVELNEEDED;
        const auto size = DWORD(voice.data->size());
        if (flags & DSBLOCK_FROMWRITECURSOR)
            (void)GetCurrentPosition(nullptr, &offset);
        if (flags & DSBLOCK_ENTIREBUFFER)
            bytes = size;
        if (offset >= size || bytes == 0 || bytes > size)
            return DSERR_INVALIDPARAM;
        // doc: a lock that runs past the end wraps to the start through the second pointer;
        // without a second pointer only the first region is locked.
        const DWORD head = std::min(bytes, size - offset), tail = second && second_bytes ? bytes - head : 0;
        LockRecord record{offset, head, tail, std::vector<std::uint8_t>(std::size_t(head) + tail)};
        {
            std::lock_guard lock(core->mutex);
            std::memcpy(record.staging.data(), voice.data->data() + offset, head);
            std::memcpy(record.staging.data() + head, voice.data->data(), tail);
        }
        auto &held = locks.emplace_back(std::move(record));
        *first = held.staging.data();
        *first_bytes = head;
        if (tail)
        {
            *second = held.staging.data() + head;
            *second_bytes = tail;
        }
        return DS_OK;
    }
    HRESULT Play(DWORD reserved, DWORD priority, DWORD flags) override
    {
        if (reserved != 0 || (priority != 0 && !controls(DSBCAPS_LOCDEFER)))
            return DSERR_INVALIDPARAM;
        std::lock_guard lock(core->mutex);
        if (is_primary)
        {
            if (!(flags & DSBPLAY_LOOPING)) // doc: the primary buffer must play looping
                return DSERR_INVALIDPARAM;
            primary_playing = true;
            voice.looping = true;
            return DS_OK;
        }
        if (!voice.playing)
            voice.ramp_started = false; // starts at its gains, no fade-in
        voice.playing = true; // doc: a playing buffer only takes the new looping flag
        voice.looping = (flags & DSBPLAY_LOOPING) != 0;
        return DS_OK;
    }
    HRESULT SetCurrentPosition(DWORD position) override
    {
        if (is_primary)
            return DSERR_INVALIDCALL;
        if (position >= voice.data->size())
            return DSERR_INVALIDPARAM;
        std::lock_guard lock(core->mutex);
        voice.position = std::uint64_t(position / voice.format.nBlockAlign) << 32;
        return DS_OK;
    }
    HRESULT SetFormat(const WAVEFORMATEX *format) override
    {
        if (!is_primary)
            return DSERR_INVALIDCALL;
        if (core->cooperative_level < DSSCL_PRIORITY)
            return DSERR_PRIOLEVELNEEDED;
        if (!format || !supported_pcm(*format) || !consistent_pcm(*format))
            return DSERR_INVALIDPARAM;
        std::lock_guard lock(core->mutex);
        core->primary_format = *format;
        core->primary_format.cbSize = 0;
        return DS_OK;
    }
    HRESULT SetVolume(LONG volume) override
    {
        if (!controls(DSBCAPS_CTRLVOLUME))
            return DSERR_CONTROLUNAVAIL;
        if (volume < DSBVOLUME_MIN || volume > DSBVOLUME_MAX)
            return DSERR_INVALIDPARAM;
        std::lock_guard lock(core->mutex);
        (is_primary ? core->master_volume : voice.volume) = volume;
        return DS_OK;
    }
    HRESULT SetPan(LONG pan) override
    {
        if (!controls(DSBCAPS_CTRLPAN))
            return DSERR_CONTROLUNAVAIL;
        if (pan < DSBPAN_LEFT || pan > DSBPAN_RIGHT)
            return DSERR_INVALIDPARAM;
        std::lock_guard lock(core->mutex);
        (is_primary ? core->master_pan : voice.pan) = pan;
        return DS_OK;
    }
    HRESULT SetFrequency(DWORD frequency) override
    {
        if (is_primary || !controls(DSBCAPS_CTRLFREQUENCY))
            return DSERR_CONTROLUNAVAIL;
        if (frequency == DSBFREQUENCY_ORIGINAL)
            frequency = voice.format.nSamplesPerSec;
        if (frequency < DSBFREQUENCY_MIN || frequency > DSBFREQUENCY_MAX)
            return DSERR_INVALIDPARAM;
        std::lock_guard lock(core->mutex);
        voice.frequency = frequency;
        return DS_OK;
    }
    HRESULT Stop() override
    {
        std::lock_guard lock(core->mutex);
        (is_primary ? primary_playing : voice.playing) = false; // doc: the cursor stays where it is
        return DS_OK;
    }
    HRESULT Unlock(void *first, DWORD first_bytes, void *second, DWORD second_bytes) override
    {
        const auto held = std::find_if(locks.begin(), locks.end(),
                                       [&](const LockRecord &l) { return first && l.staging.data() == first; });
        if (held == locks.end() || first_bytes > held->first || second_bytes > held->second ||
            (second_bytes && second != held->staging.data() + held->first))
            return DSERR_INVALIDPARAM;
        {
            std::lock_guard lock(core->mutex);
            std::memcpy(voice.data->data() + held->offset, held->staging.data(), first_bytes);
            std::memcpy(voice.data->data(), held->staging.data() + held->first, second_bytes);
        }
        locks.erase(held);
        return DS_OK;
    }
    HRESULT Restore() override
    {
        return DS_OK; // a software buffer is never lost
    }
};

class Device final : public IDirectSound
{
    std::shared_ptr<Core> core;
    ULONG refs = 1;

  public:
    explicit Device(std::shared_ptr<Core> c) : core(std::move(c)) {}
    HRESULT QueryInterface(const GUID &iid, void **object) override
    {
        if (!object)
            return DSERR_INVALIDPARAM;
        *object = nullptr;
        if (iid != IID_IUnknown && iid != IID_IDirectSound)
            return DSERR_NOINTERFACE;
        ++refs;
        *object = static_cast<IDirectSound *>(this);
        return DS_OK;
    }
    ULONG AddRef() override
    {
        return ++refs;
    }
    ULONG Release() override
    {
        if (refs == 0)
            return 0;
        if (--refs != 0)
            return refs;
        // doc: DirectSound frees the device's buffers with the device; the mixer then renders silence.
        {
            std::lock_guard lock(core->mutex);
            core->device_alive = false;
        }
        const auto objects = core->objects;
        for (auto *object : objects)
            delete object;
        delete this;
        return 0;
    }
    HRESULT CreateSoundBuffer(const DSBUFFERDESC *desc, IDirectSoundBuffer **out, IUnknown *outer) override
    {
        if (!desc || !out)
            return DSERR_INVALIDPARAM;
        *out = nullptr;
        if (outer)
            return DSERR_NOAGGREGATION;
        if (desc->dwSize != DSBUFFERDESC1_SIZE && desc->dwSize != sizeof(DSBUFFERDESC))
            return DSERR_INVALIDPARAM;
        const DWORD flags = desc->dwFlags;
        if (flags & DSBCAPS_PRIMARYBUFFER)
        {
            if (desc->dwBufferBytes != 0 || desc->lpwfxFormat ||
                (flags & (DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_CTRLFX | DSBCAPS_STATIC)))
                return DSERR_INVALIDPARAM;
            if (core->primary) // one primary buffer per device
            {
                core->primary->AddRef();
                *out = core->primary;
                return DS_OK;
            }
            Voice v;
            v.flags = flags;
            auto *buffer = new (std::nothrow) Buffer(core, std::move(v), true);
            if (!buffer)
                return DSERR_OUTOFMEMORY;
            core->primary = buffer;
            *out = buffer;
            return DS_OK;
        }
        if (!desc->lpwfxFormat)
            return DSERR_INVALIDPARAM;
        const WAVEFORMATEX &format = *desc->lpwfxFormat;
        if (!supported_pcm(format))
            return DSERR_BADFORMAT;
        if (!consistent_pcm(format) || desc->dwBufferBytes < DSBSIZE_MIN || desc->dwBufferBytes > DSBSIZE_MAX ||
            desc->dwBufferBytes < format.nBlockAlign || (flags & DSBCAPS_CTRLFX) ||
            ((flags & DSBCAPS_CTRL3D) && format.nChannels != 1)) // doc: 3D buffers are mono
            return DSERR_INVALIDPARAM;
        Voice v;
        try
        {
            // choice: a new buffer holds silence.
            v.data = std::make_shared<std::vector<std::uint8_t>>(desc->dwBufferBytes,
                                                                 format.wBitsPerSample == 8 ? 0x80 : 0x00);
        }
        catch (const std::bad_alloc &)
        {
            return DSERR_OUTOFMEMORY;
        }
        v.format = format;
        v.format.cbSize = 0;
        v.flags = flags;
        v.frames = desc->dwBufferBytes / format.nBlockAlign;
        v.frequency = format.nSamplesPerSec;
        auto *buffer = new (std::nothrow) Buffer(core, std::move(v), false);
        if (!buffer)
            return DSERR_OUTOFMEMORY;
        *out = buffer;
        return DS_OK;
    }
    HRESULT GetCaps(DSCAPS *caps) override
    {
        if (!caps || caps->dwSize != sizeof(DSCAPS))
            return DSERR_INVALIDPARAM;
        // A software-only device: no hardware mixing buffers or memory.
        *caps = DSCAPS{};
        caps->dwSize = sizeof(DSCAPS);
        caps->dwFlags = DSCAPS_PRIMARYMONO | DSCAPS_PRIMARYSTEREO | DSCAPS_PRIMARY8BIT | DSCAPS_PRIMARY16BIT |
                        DSCAPS_CONTINUOUSRATE | DSCAPS_SECONDARYMONO | DSCAPS_SECONDARYSTEREO |
                        DSCAPS_SECONDARY8BIT | DSCAPS_SECONDARY16BIT;
        caps->dwMinSecondarySampleRate = DSBFREQUENCY_MIN;
        caps->dwMaxSecondarySampleRate = DSBFREQUENCY_MAX;
        caps->dwPrimaryBuffers = 1;
        const DWORD hardware = core->config.hardware_3d_buffers;
        caps->dwMaxHwMixingAllBuffers = caps->dwMaxHwMixingStaticBuffers = caps->dwMaxHwMixingStreamingBuffers = hardware;
        caps->dwFreeHwMixingAllBuffers = caps->dwFreeHwMixingStaticBuffers = caps->dwFreeHwMixingStreamingBuffers =
            hardware;
        caps->dwMaxHw3DAllBuffers = caps->dwMaxHw3DStaticBuffers = caps->dwMaxHw3DStreamingBuffers = hardware;
        caps->dwFreeHw3DAllBuffers = caps->dwFreeHw3DStaticBuffers = caps->dwFreeHw3DStreamingBuffers = hardware;
        return DS_OK;
    }
    HRESULT DuplicateSoundBuffer(IDirectSoundBuffer *original, IDirectSoundBuffer **out) override
    {
        if (!original || !out)
            return DSERR_INVALIDPARAM;
        *out = nullptr;
        auto *source = static_cast<Buffer *>(original);
        if (source->primary())
            return DSERR_INVALIDCALL;
        // doc: the duplicate shares the audio memory and starts with the original's
        // parameters, stopped at the start of the buffer.
        Voice v;
        {
            std::lock_guard lock(core->mutex);
            v = source->state();
        }
        v.playing = v.looping = false;
        v.position = 0;
        v.ramp_started = false;
        v.spatial.pending = v.spatial.committed;
        v.spatial.dirty = false;
        auto *buffer = new (std::nothrow) Buffer(core, std::move(v), false);
        if (!buffer)
            return DSERR_OUTOFMEMORY;
        *out = buffer;
        return DS_OK;
    }
    HRESULT SetCooperativeLevel(std::uintptr_t, DWORD level) override
    {
        if (level < DSSCL_NORMAL || level > DSSCL_WRITEPRIMARY)
            return DSERR_INVALIDPARAM;
        core->cooperative_level = level;
        return DS_OK;
    }
    HRESULT Compact() override
    {
        return core->cooperative_level < DSSCL_PRIORITY ? DSERR_PRIOLEVELNEEDED : DS_OK;
    }
    HRESULT GetSpeakerConfig(DWORD *config) override
    {
        if (!config)
            return DSERR_INVALIDPARAM;
        *config = core->speaker_config;
        return DS_OK;
    }
    HRESULT SetSpeakerConfig(DWORD config) override
    {
        core->speaker_config = config;
        return DS_OK;
    }
    HRESULT Initialize(const GUID *) override
    {
        return DSERR_ALREADYINITIALIZED;
    }
};
} // namespace

HRESULT soft_direct_sound_create(const SoftDirectSoundConfig &config, IDirectSound **device,
                                 std::shared_ptr<SoftMixer> *mixer)
{
    if (!device || config.output_rate == 0)
        return DSERR_INVALIDPARAM;
    *device = nullptr;
    try
    {
        auto core = std::make_shared<Core>(config);
        *device = new Device(core);
        if (mixer)
            *mixer = std::move(core);
    }
    catch (const std::bad_alloc &)
    {
        return DSERR_OUTOFMEMORY;
    }
    return DS_OK;
}
} // namespace sgn::platform::dsound
