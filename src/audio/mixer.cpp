#include "mixer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace {

constexpr int POINT = 32;  // bits behind the point of a voice's position
constexpr std::int64_t ONE = std::int64_t(1) << POINT;
constexpr int NOTES_PER_OCTAVE = 12;

// --- Between the samples ---

// Four samples give one in between. The original's sound chip does it with a curve of this family, and its 64 steps were read
// off the chip's own output: with these two numbers all of them fit (docs/sound.md). It makes sounds a little softer.
constexpr int TAPS = 4;
constexpr int PHASES = 64;
constexpr double CURVE_B = 0.58, CURVE_C = 0.2;

double curve(double x) {
    x = std::abs(x);
    if (x < 1) {
        return ((12 - 9 * CURVE_B - 6 * CURVE_C) * x * x * x + (-18 + 12 * CURVE_B + 6 * CURVE_C) * x * x + (6 - 2 * CURVE_B)) / 6;
    }
    if (x < 2) {
        return ((-CURVE_B - 6 * CURVE_C) * x * x * x + (6 * CURVE_B + 30 * CURVE_C) * x * x + (-12 * CURVE_B - 48 * CURVE_C) * x + (8 * CURVE_B + 24 * CURVE_C)) / 6;
    }
    return 0;
}

using Weights = std::array<std::array<float, TAPS>, PHASES>;

// For samples from -32768 to 32767, so that -1 to 1 comes out.
Weights makeWeights() {
    Weights weights;
    for (int phase = 0; phase < PHASES; phase++) {
        for (int tap = 0; tap < TAPS; tap++) {
            weights[phase][tap] = static_cast<float>(curve(tap - 1 - static_cast<double>(phase) / PHASES) / 32768);
        }
    }
    return weights;
}

const Weights WEIGHTS = makeWeights();

float between(const std::int16_t* samples, std::int64_t position) {
    const std::array<float, TAPS>& weights = WEIGHTS[static_cast<std::size_t>(static_cast<std::uint32_t>(position) >> (POINT - 6))];
    // The curve can go beyond the loudest number there is; the original's chip cuts that off.
    return std::clamp(samples[0] * weights[0] + samples[1] * weights[1] + samples[2] * weights[2] + samples[3] * weights[3], -1.0f, 1.0f);
}
static_assert(PHASES == 1 << 6);

// --- Limiter ---

constexpr int LIMIT_FRAMES = 64;       // it looks at so many at a time
constexpr float LIMIT_RETURN = 0.02f;  // so much of the way back in each of them, about a tenth of a second for all

// --- Ears ---

constexpr float SHADOW_FROM = 1500;  // hertz: higher notes don't get round the head well

// How much of the difference between two samples gets through, so that lower notes than that pass.
float lowPassPart(float hertz) { return 1 - std::exp(-2 * std::numbers::pi_v<float> * hertz / Mixer::RATE); }

int samplesIn(double seconds) { return static_cast<int>(std::lround(std::clamp(seconds, 0.0, 3600.0) * Mixer::RATE)); }

}  // namespace

void Mixer::Ramp::goTo(float wanted, int samples) {
    left = std::max(samples, 1);
    step = (wanted - now) / static_cast<float>(left);
}

// --- What the game calls ---

SoundId Mixer::play(const Sound& sound, const PlayOptions& options) {
    if (sound.recording == nullptr || sound.recording->samples.empty()) {
        return NO_SOUND;
    }
    const std::lock_guard lock(m_mutex);
    Voice voice;
    voice.id = SoundId(++m_last_id);
    voice.recording = sound.recording;
    voice.options = options;
    voice.wait = samplesIn(options.delay);
    voice.left = sound.seconds > 0 && !options.repeats ? samplesIn(sound.seconds) : -1;
    voice.has_direction = options.place.has_value();
    changeStep(voice);
    m_voices.push_back(std::move(voice));
    return m_voices.back().id;
}

std::optional<Mixer::Loop> Mixer::loopOf(const Voice& voice) {
    const Recording& recording = *voice.recording;
    if (recording.hasLoop() && voice.options.loops) {
        return Loop{recording.loop_start, recording.loop_end};
    }
    return voice.options.repeats ? std::optional(Loop{0, static_cast<std::int64_t>(recording.samples.size())}) : std::nullopt;
}

Mixer::Voice* Mixer::find(SoundId id) {
    const auto found = std::ranges::lower_bound(m_voices, id, {}, &Voice::id);
    return found != m_voices.end() && found->id == id && !found->is_ending ? &*found : nullptr;
}

void Mixer::stop(SoundId id, double fade) {
    const std::lock_guard lock(m_mutex);
    if (Voice* const voice = find(id)) {
        voice->is_ending = true;
        voice->fade.goTo(0, samplesIn(fade));
    }
}

void Mixer::stopAll(SoundGroup group, double fade) {
    const std::lock_guard lock(m_mutex);
    for (Voice& voice : m_voices) {
        if (voice.options.group == group && !voice.is_ending) {
            voice.is_ending = true;
            voice.fade.goTo(0, samplesIn(fade));
        }
    }
}

void Mixer::stopAllLater(SoundGroup group, double seconds) {
    const std::lock_guard lock(m_mutex);
    const std::int64_t samples = samplesIn(seconds);
    for (Voice& voice : m_voices) {
        if (voice.options.group == group && !voice.is_ending && voice.wait < samples) {
            const std::int64_t left = samples - voice.wait;
            voice.left = voice.left < 0 ? left : std::min(voice.left, left);
        }
    }
}

bool Mixer::isPlaying(SoundId id) const {
    const std::lock_guard lock(m_mutex);
    return find(id) != nullptr;
}

int Mixer::playingCount() const {
    const std::lock_guard lock(m_mutex);
    return static_cast<int>(std::ranges::count(m_voices, false, &Voice::is_ending));
}

void Mixer::setVolume(SoundId id, float volume) {
    const std::lock_guard lock(m_mutex);
    if (Voice* const voice = find(id)) {
        voice->options.volume = volume;
    }
}

void Mixer::setPitch(SoundId id, float semitones) {
    const std::lock_guard lock(m_mutex);
    if (Voice* const voice = find(id)) {
        voice->options.pitch = semitones;
        changeStep(*voice);
    }
}

void Mixer::setPlace(SoundId id, const std::optional<Vec3f>& place) {
    const std::lock_guard lock(m_mutex);
    if (Voice* const voice = find(id)) {
        voice->options.place = place;
        voice->has_direction |= place.has_value();
    }
}

void Mixer::setLoops(SoundId id, bool loops) {
    const std::lock_guard lock(m_mutex);
    if (Voice* const voice = find(id)) {
        const Recording& recording = *voice->recording;
        if (!loops && recording.hasLoop() && voice->position >> POINT >= recording.loop_end) {
            voice->position -= std::int64_t(recording.loop_end - recording.loop_start) << POINT;  // it had begun again already
        }
        voice->options.loops = loops;
    }
}

void Mixer::setListeners(std::span<const Listener> listeners) {
    const std::lock_guard lock(m_mutex);
    m_listeners.assign(listeners.begin(), listeners.end());
}

float Mixer::volumeAt(float volume, const Vec3f& place, float range) const {
    const std::lock_guard lock(m_mutex);
    return volume * std::max(1 - nearestDistance(place) / range, 0.0f);
}

void Mixer::setSpeakers(SpeakerSetup setup) {
    const std::lock_guard lock(m_mutex);
    m_setup = setup;
}

void Mixer::setEffectsSpeed(float speed) {
    const std::lock_guard lock(m_mutex);
    if (speed == m_effects_speed) {
        return;
    }
    m_effects_speed = speed;
    for (Voice& voice : m_voices) {
        changeStep(voice);
    }
}

void Mixer::setLoudness(float loudness) {
    const std::lock_guard lock(m_mutex);
    if (loudness != m_wanted_loudness) {
        m_wanted_loudness = loudness;
        m_loudness.goTo(loudness, RAMP);
    }
}

int Mixer::channels() const {
    const std::lock_guard lock(m_mutex);
    return channelsOf(m_setup);
}

Mixer::Load Mixer::load() const {
    const std::lock_guard lock(m_mutex);
    return m_load;
}

// --- How loud, and where ---

void Mixer::changeStep(Voice& voice) const {
    const double pitch = std::clamp(std::isfinite(voice.options.pitch) ? voice.options.pitch : 0.0f, -60.0f, 60.0f);
    const double speed = voice.options.group == SoundGroup::EFFECTS ? m_effects_speed : 1;
    voice.step = std::llround(static_cast<double>(voice.recording->rate) / RATE * std::exp2(pitch / NOTES_PER_OCTAVE) * speed * static_cast<double>(ONE));
}

// As the original measures it, over the ground only.
float Mixer::nearestDistance(const Vec3f& place) const {
    float nearest = std::numeric_limits<float>::max();
    for (const Listener& listener : m_listeners) {
        nearest = std::min(nearest, RR_vec2Distance(RR_vec3ToVec2(listener.position), RR_vec3ToVec2(place)));
    }
    return nearest;
}

float Mixer::volumeOf(const Voice& voice) const {
    const PlayOptions& options = voice.options;
    return options.place ? options.volume * std::max(1 - nearestDistance(*options.place) / options.range, 0.0f) : options.volume;
}

// Towards what it should be now, within one frame of the original.
void Mixer::aim(Voice& voice) {
    ChannelGains wanted = {};
    const bool has_direction = voice.options.place && m_listeners.size() == 1;
    if (voice.is_mixed) {
        wanted = has_direction ? gainsTowards(m_setup, m_listeners[0], *voice.options.place) : middleGains();
    }
    for (std::size_t i = 0; i < wanted.size(); i++) {
        wanted[i] *= voice.loudness;
        if (wanted[i] != voice.wanted[i]) {
            voice.gains[i].goTo(wanted[i], RAMP);
        }
    }
    voice.wanted = wanted;
    if (m_setup == SpeakerSetup::HEADPHONES && voice.has_direction) {
        const Bearing bearing = has_direction ? bearingOf(m_listeners[0], *voice.options.place) : Bearing{};
        for (int i = 0; i < 2; i++) {
            const EarCue cue = earCue(bearing, i == 0 ? -1 : 1);
            voice.ears[i].delay.goTo(cue.delay * RATE, RAMP);
            voice.ears[i].highs.goTo(cue.highs, RAMP);
        }
    }
}

void Mixer::chooseMixed(int frames) {
    m_order.clear();
    for (Voice& voice : m_voices) {
        voice.loudness = loudnessOf(volumeOf(voice));
        voice.is_mixed = voice.wait < frames && voice.loudness > 0;
        if (voice.is_mixed) {
            m_order.push_back(&voice);
        }
    }
    m_load = {static_cast<int>(m_order.size()), 0};
    if (m_load.mixed <= m_most_mixed) {
        return;
    }
    const auto is_before = [](const Voice* a, const Voice* b) {
        if (a->options.importance != b->options.importance) {
            return a->options.importance > b->options.importance;
        }
        return a->loudness != b->loudness ? a->loudness > b->loudness : a->id < b->id;
    };
    const auto first_silent = m_order.begin() + m_most_mixed;
    std::nth_element(m_order.begin(), first_silent, m_order.end(), is_before);
    std::for_each(first_silent, m_order.end(), [](Voice* voice) { voice->is_mixed = false; });
    m_load = {m_most_mixed, m_load.mixed - m_most_mixed};
}

// --- Mixing ---

void Mixer::render(float* out, int frames) {
    const std::lock_guard lock(m_mutex);
    const int channel_count = channelsOf(m_setup);
    while (frames > 0) {
        const int part = std::min(frames, RAMP);
        renderPart(out, part);
        out += std::ptrdiff_t(part) * channel_count;
        frames -= part;
    }
}

void Mixer::skip(int frames) {
    const std::lock_guard lock(m_mutex);
    std::erase_if(m_voices, [this, frames](Voice& voice) { return !goOn(voice, nullptr, frames); });
}

void Mixer::renderPart(float* out, int frames) {
    const int channel_count = channelsOf(m_setup);
    std::fill_n(out, std::size_t(frames) * channel_count, 0.0f);
    chooseMixed(frames);
    // All voices go into the same samples. Those in a zone with an echo, such as a tunnel, would get some of their own first.
    std::erase_if(m_voices, [&](Voice& voice) {
        if (voice.wait < frames) {
            aim(voice);
        }
        return !goOn(voice, out, frames);
    });
    for (int i = 0; i < frames; i++) {
        for (int channel = 0; channel < channel_count; channel++) {
            *out++ *= m_loudness.now;
        }
        if (m_loudness.left > 0) {
            m_loudness.now = --m_loudness.left > 0 ? m_loudness.now + m_loudness.step : m_wanted_loudness;
        }
    }
    limit(out - std::ptrdiff_t(frames) * channel_count, frames);
}

bool Mixer::goOn(Voice& voice, float* out, int frames) {
    if (voice.is_ending && voice.wait > 0) {
        return false;
    }
    const int waited = static_cast<int>(std::min<std::int64_t>(voice.wait, frames));
    voice.wait -= waited;
    frames -= waited;
    if (frames == 0) {
        return true;
    }
    const bool is_over = voice.left >= 0 && voice.left <= frames;
    if (is_over) {
        frames = static_cast<int>(voice.left);
    } else if (voice.left >= 0) {
        voice.left -= frames;
    }
    const bool is_silent = std::ranges::all_of(voice.gains, [](const Ramp& gain) { return gain.now == 0 && gain.left == 0; });
    if (out != nullptr && !is_silent) {
        mix(voice, out + std::ptrdiff_t(waited) * channelsOf(m_setup), frames);
    }
    if (voice.is_ending && (voice.fade.left -= frames) <= 0) {
        return false;
    }
    // On to where the next ones begin.
    const Recording& recording = *voice.recording;
    voice.position += voice.step * frames;
    if (const std::optional<Loop> loop = loopOf(voice)) {
        // Two samples late, so that those before the position are still the ones from the loop's end.
        const std::int64_t length = loop->end - loop->start;
        if (const std::int64_t late = (voice.position >> POINT) - loop->end - 2; late >= 0) {
            voice.position -= (late / length + 1) * length << POINT;
        }
    } else if (voice.position >> POINT > static_cast<std::int64_t>(recording.samples.size())) {
        return false;
    }
    return !is_over;
}

void Mixer::mix(Voice& voice, float* out, int frames) {
    const Recording& recording = *voice.recording;
    m_mono.resize(static_cast<std::size_t>(frames));
    read(voice, recording.samples, m_mono.data(), frames);
    if (recording.right.size() == recording.samples.size()) {
        m_right.resize(m_mono.size());
        read(voice, recording.right, m_right.data(), frames);
        if (!voice.has_direction) {
            const Ramp fade = voice.fade;
            fadeOut(voice, m_mono.data(), frames);
            voice.fade = fade;
            fadeOut(voice, m_right.data(), frames);
            // Whatever has no place is only in the first two speakers, see middleGains().
            add(voice, m_mono.data(), out, frames, 0, 1);
            add(voice, m_right.data(), out, frames, 1, 2);
            return;
        }
        std::ranges::transform(m_mono, m_right, m_mono.begin(), [](float left, float right) { return (left + right) / 2; });
    }
    fadeOut(voice, m_mono.data(), frames);
    if (m_setup == SpeakerSetup::HEADPHONES && voice.has_direction) {
        addToEars(voice, m_mono.data(), out, frames);
    } else {
        add(voice, m_mono.data(), out, frames, 0, channelsOf(m_setup));
    }
}

void Mixer::read(const Voice& voice, std::span<const std::int16_t> samples, float* mono, int frames) {
    const std::optional<Loop> loop = loopOf(voice);
    const std::int64_t end = loop ? loop->end : static_cast<std::int64_t>(samples.size());
    const auto sampleAt = [&](std::int64_t number) -> std::int16_t {
        if (number >= end) {
            if (!loop) {
                return 0;
            }
            number = loop->start + (number - loop->start) % (loop->end - loop->start);
        }
        return number < 0 ? std::int16_t(0) : samples[static_cast<std::size_t>(number)];
    };
    std::int64_t position = voice.position;
    const auto readAll = [&](auto readOne) {
        for (int i = 0; i < frames; i++, position += voice.step) {
            mono[i] = readOne(position >> POINT);
        }
    };
    if ((position >> POINT) >= 1 && ((position + voice.step * frames) >> POINT) + 2 < end) {
        readAll([&](std::int64_t number) { return between(samples.data() + number - 1, position); });
    } else {
        readAll([&](std::int64_t number) {
            const std::int16_t four[TAPS] = {sampleAt(number - 1), sampleAt(number), sampleAt(number + 1), sampleAt(number + 2)};
            return between(four, position);
        });
    }
}

void Mixer::fadeOut(Voice& voice, float* mono, int frames) {
    if (voice.is_ending) {
        const int fading = std::min(frames, voice.fade.left);
        for (int i = 0; i < fading; i++) {
            mono[i] *= voice.fade.now;
            voice.fade.now += voice.fade.step;
        }
        std::fill(mono + fading, mono + frames, 0.0f);
    }
}

void Mixer::add(Voice& voice, const float* mono, float* out, int frames, int first_channel, int end_channel) const {
    const int channel_count = channelsOf(m_setup);
    for (int channel = first_channel; channel < end_channel; channel++) {
        Ramp& gain = voice.gains[static_cast<std::size_t>(channel)];
        const int changing = std::min(gain.left, frames);
        float* place = out + channel;
        for (int i = 0; i < changing; i++, place += channel_count) {
            gain.now += gain.step;
            *place += mono[i] * gain.now;
        }
        gain.left -= changing;
        if (changing > 0 && gain.left == 0) {
            gain.now = voice.wanted[static_cast<std::size_t>(channel)];
        }
        if (gain.now != 0) {
            for (int i = changing; i < frames; i++, place += channel_count) {
                *place += mono[i] * gain.now;
            }
        }
    }
}

void Mixer::addToEars(Voice& voice, const float* mono, float* out, int frames) const {
    static const float SHADOW = lowPassPart(SHADOW_FROM);
    // In silence `lows` would become so small that the processor needs ten times as long for it.
    constexpr float NEVER_ZERO = 1e-20f;
    std::array<float, EAR_MEMORY + RAMP> heard;
    std::ranges::copy(voice.heard, heard.begin());
    std::copy_n(mono, frames, heard.begin() + EAR_MEMORY);
    std::array<float, RAMP> at_ear;
    const auto moveOn = [](Ramp& ramp) {
        if (ramp.left > 0) {
            ramp.now += ramp.step;
            ramp.left--;
        }
        return ramp.now;
    };
    for (int side = 0; side < 2; side++) {
        Ear& ear = voice.ears[static_cast<std::size_t>(side)];
        for (int i = 0; i < frames; i++) {
            const float place = static_cast<float>(EAR_MEMORY + i) - std::clamp(moveOn(ear.delay), 0.0f, EAR_MEMORY - 2.0f);
            const auto number = static_cast<std::size_t>(place);
            const float sample = std::lerp(heard[number], heard[std::min(number + 1, heard.size() - 1)], place - static_cast<float>(number));
            ear.lows += SHADOW * (sample - ear.lows) + NEVER_ZERO;
            at_ear[static_cast<std::size_t>(i)] = ear.lows + moveOn(ear.highs) * (sample - ear.lows);
        }
        Ramp& gain = voice.gains[static_cast<std::size_t>(side)];
        for (int i = 0; i < frames; i++) {
            out[i * 2 + side] += at_ear[static_cast<std::size_t>(i)] * moveOn(gain);
        }
    }
    std::copy_n(heard.begin() + frames, EAR_MEMORY, voice.heard.begin());
}

// Where the original would be cut off at the loudest number there is, which crackles, this turns everything down for a moment.
void Mixer::limit(float* out, int frames) {
    const int channel_count = channelsOf(m_setup);
    for (int first = 0; first < frames; first += LIMIT_FRAMES) {
        const int count = std::min(LIMIT_FRAMES, frames - first) * channel_count;
        float highest = 0;
        for (int i = 0; i < count; i++) {
            highest = std::max(highest, std::abs(out[i]));
        }
        const float before = m_limit;
        const float most = highest > 1 ? 1 / highest : 1;
        m_limit = std::min(most, m_limit + (1 - m_limit) * LIMIT_RETURN);
        if (m_limit > 0.9999f && highest <= 1) {
            m_limit = 1;
        }
        if (before != 1 || m_limit != 1) {
            for (int i = 0; i < count; i++) {
                const float part = static_cast<float>(i / channel_count + 1) * static_cast<float>(channel_count) / static_cast<float>(count);
                out[i] = std::clamp(out[i] * std::lerp(before, m_limit, part), -1.0f, 1.0f);
            }
        }
        out += count;
    }
}
