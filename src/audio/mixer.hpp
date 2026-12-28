// Mixes everything that can be heard into one stream of samples. The game says what sounds, how loud and where; which speakers
// that comes to is worked out here.
//
//     const SoundId engine = mixer.play(sound, {.volume = 100, .place = car.position});
//     mixer.setPitch(engine, -3);
//
// There is no limit to how many play at once. If there are more than can be mixed in time, the least important ones are
// silent, but go on, and come back when there is room.
//
// It knows no device: SoundOutput asks it for samples from a thread of its own, and tests render into memory. Everything can
// be called from any thread.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include "assets/sound.hpp"
#include "loudness.hpp"
#include "speakers.hpp"

// Another one for each sound that is played. NO_SOUND, and those that have ended, can be used too: then nothing happens.
enum class SoundId : std::uint64_t {};
constexpr SoundId NO_SOUND{0};

// What can be stopped together.
enum class SoundGroup : std::uint8_t { EFFECTS, MUSIC };

// The original's (SOUND_PRIORITY_), and one for music. Of two equally important ones the louder one is heard.
constexpr int IMPORTANCE_OTHERS = 50;
constexpr int IMPORTANCE_PLAYER = 100;  // and the police
constexpr int IMPORTANCE_MUSIC = 1000;

struct PlayOptions {
    float volume = VOLUME_NORMAL;  // the original's: see loudness.hpp
    float pitch = 0;               // semitones up or down
    // Where it is. The further away from the nearest listener, the quieter: from `volume` down to nothing at `range` metres.
    // Without a place it is as loud everywhere and comes from the middle, like all sounds of the original. Only then a stereo
    // recording is heard in stereo.
    std::optional<Vec3f> place = {};
    float range = HEARING_RANGE;
    double delay = 0;              // seconds until it starts
    int importance = IMPORTANCE_PLAYER;
    SoundGroup group = SoundGroup::EFFECTS;
    bool loops = true;             // false: a recording with a loop is played to its end
    bool repeats = false;          // until it is stopped: one without a loop goes on at its beginning
};

class Mixer {
public:
    // The original's own rate, so nothing is lost or added; SDL makes the device's out of it.
    static constexpr int RATE = SOUND_RATE;
    // Every start and change of volume takes one frame of the original.
    static constexpr int RAMP = SOUND_FRAME;
    static constexpr double SHORT_FADE = 0.005;  // stops without a click

    explicit Mixer(int most_mixed = 128) : m_most_mixed(most_mixed) {}

    SoundId play(const Sound& sound, const PlayOptions& options = {});
    void stop(SoundId id, double fade = SHORT_FADE);
    void stopAll(SoundGroup group, double fade = SHORT_FADE);
    // In so many seconds all of them that play then, but none that is asked for after this call.
    void stopAllLater(SoundGroup group, double seconds);
    bool isPlaying(SoundId id) const;  // or waits to be started
    int playingCount() const;

    // While it plays.
    void setVolume(SoundId id, float volume);
    void setPitch(SoundId id, float semitones);
    void setPlace(SoundId id, const std::optional<Vec3f>& place);
    void setLoops(SoundId id, bool loops);

    // Those who hear it: with several, everything comes from the middle and is as loud as for the nearest one. None: as far
    // away as can be, unless it has no place.
    void setListeners(std::span<const Listener> listeners);
    // How loud a sound at a place is for the nearest listener, in the original's numbers.
    float volumeAt(float volume, const Vec3f& place, float range = HEARING_RANGE) const;
    void setSpeakers(SpeakerSetup setup);  // not AUTO
    // Of the EFFECTS: at 0.5 they are played half as fast, and so an octave lower.
    void setEffectsSpeed(float speed);
    void setLoudness(float loudness);      // of everything, 0 to 1

    int channels() const;
    // `out` gets frames * channels() samples, usually from -1 to 1.
    void render(float* out, int frames);
    // Without a device: time goes by, unheard.
    void skip(int frames);

    struct Load {
        int mixed = 0, silenced = 0;  // because there was no room for them
    };
    Load load() const;

private:
    static constexpr int EAR_MEMORY = 64;  // samples: longer than a sound needs around the head
    struct Ramp {
        float now = 0, step = 0;
        int left = 0;
        void goTo(float wanted, int samples);
    };
    struct Ear {
        Ramp delay, highs{1};
        float lows = 0;
    };
    struct Voice {
        SoundId id = NO_SOUND;
        std::shared_ptr<const Recording> recording;
        PlayOptions options;
        std::int64_t position = 0;  // in its recording, with 32 bits behind the point
        std::int64_t step = 0;      // for each sample of ours
        std::int64_t wait = 0;      // samples until it starts
        std::int64_t left = -1;     // samples until its time is over; -1: no end
        bool is_ending = false;     // it goes as soon as it has faded out
        bool has_direction = false; // has had a place, so the ears take part
        Ramp fade{1};               // or on its way to 0
        std::array<Ramp, MOST_CHANNELS> gains;
        ChannelGains wanted = {};
        float loudness = 0;         // the loudest it wants to be
        bool is_mixed = false;
        std::array<float, EAR_MEMORY> heard = {};  // its last samples, for the ears
        std::array<Ear, 2> ears;
    };

    Voice* find(SoundId id);
    const Voice* find(SoundId id) const { return const_cast<Mixer*>(this)->find(id); }
    void changeStep(Voice& voice) const;
    // Where it goes back to, and from where; nothing if it is played to its end.
    struct Loop {
        std::int64_t start = 0, end = 0;
    };
    static std::optional<Loop> loopOf(const Voice& voice);
    float nearestDistance(const Vec3f& place) const;
    float volumeOf(const Voice& voice) const;
    void aim(Voice& voice);
    void chooseMixed(int frames);
    void renderPart(float* out, int frames);
    bool goOn(Voice& voice, float* out, int frames);  // false once it has ended
    static void read(const Voice& voice, std::span<const std::int16_t> samples, float* mono, int frames);
    static void fadeOut(Voice& voice, float* mono, int frames);
    void mix(Voice& voice, float* out, int frames);
    void add(Voice& voice, const float* mono, float* out, int frames, int first_channel, int end_channel) const;
    void addToEars(Voice& voice, const float* mono, float* out, int frames) const;
    void limit(float* out, int frames);

    mutable std::mutex m_mutex;
    const int m_most_mixed;
    std::uint64_t m_last_id = 0;
    std::vector<Voice> m_voices;  // in the order of starting, so by ID
    double m_effects_speed = 1;
    std::vector<Voice*> m_order;
    std::vector<Listener> m_listeners;
    SpeakerSetup m_setup = SpeakerSetup::STEREO;
    float m_wanted_loudness = 1;
    Ramp m_loudness{1};
    float m_limit = 1;
    std::vector<float> m_mono, m_right;
    Load m_load;
};
