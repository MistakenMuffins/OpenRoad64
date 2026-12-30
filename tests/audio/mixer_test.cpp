// The mixer with made-up sounds: clicks, volumes, places, importance, what it costs. The original's own sounds are in
// sound_rom_test.cpp and tests/original/sound_calls_test.cpp.
#include "audio/mixer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <set>
#include <vector>

#include "../check_test.hpp"
#include "audio/music.hpp"
#include "audio/sound_lists.hpp"

namespace {

constexpr float PI = std::numbers::pi_v<float>;
constexpr int SECOND = Mixer::RATE;

// A sine: `turns` whole ones in `length` samples, so its end fits its beginning.
Sound makeTone(int length, int turns, bool loops, double seconds = 0, int rate = SOUND_RATE) {
    auto recording = std::make_shared<Recording>();
    recording->rate = rate;
    for (int i = 0; i < length; i++) {
        recording->samples.push_back(static_cast<std::int16_t>(std::lround(16000 * std::sin(2 * std::numbers::pi * turns * i / length))));
    }
    if (loops) {
        recording->loop_end = static_cast<std::uint32_t>(length);
    }
    return {recording, seconds};
}

struct Rendered {
    std::vector<float> samples;
    int channels = 2;
    int frames() const { return static_cast<int>(samples.size()) / channels; }
    float at(int frame, int channel) const { return samples[static_cast<std::size_t>(frame * channels + channel)]; }
    float highest(int from, int to, int channel) const {
        float highest = 0;
        for (int i = from; i < to; i++) {
            highest = std::max(highest, std::abs(at(i, channel)));
        }
        return highest;
    }
    double strength(int from, int to, int channel) const {
        double sum = 0;
        for (int i = from; i < to; i++) {
            sum += double(at(i, channel)) * at(i, channel);
        }
        return std::sqrt(sum / std::max(to - from, 1));
    }
    // A sine never bends more than its height times its angle squared. A click does.
    float sharpestBend() const {
        float sharpest = 0;
        for (int i = 2; i < frames(); i++) {
            sharpest = std::max(sharpest, std::abs(at(i, 0) - 2 * at(i - 1, 0) + at(i - 2, 0)));
        }
        return sharpest;
    }
};

Rendered render(Mixer& mixer, int frames, int at_a_time = 512) {
    Rendered out;
    out.channels = mixer.channels();
    out.samples.resize(static_cast<std::size_t>(frames) * out.channels);
    for (int done = 0; done < frames; done += at_a_time) {
        mixer.render(out.samples.data() + std::ptrdiff_t(done) * out.channels, std::min(at_a_time, frames - done));
    }
    return out;
}
void append(Rendered& out, const Rendered& more) { out.samples.insert(out.samples.end(), more.samples.begin(), more.samples.end()); }

void testLevels() {
    Mixer mixer;
    mixer.play(makeTone(1000, 10, true), {.volume = VOLUME_FULL});
    const Rendered full = render(mixer, SECOND / 2);
    expect(std::abs(full.highest(5000, 20000, 0) - 16000.0f / 32768 * MIDDLE) < 0.003f && full.at(9999, 0) == full.at(9999, 1), "at full volume the recording comes out, half its strength on each side");
    expect(loudnessOf(0) == 0 && loudnessOf(1000) == loudnessOf(VOLUME_FULL) && std::abs(loudnessOf(66) - 0.25f) < 0.005f, "half the volume is a quarter of the height, and there is a loudest one");
    Mixer again;
    again.play(makeTone(1000, 10, true), {.volume = VOLUME_FULL});
    const Rendered parts = render(again, SECOND / 2, 97);
    float worst = 0;
    for (std::size_t i = 0; i < parts.samples.size(); i++) {
        worst = std::max(worst, std::abs(parts.samples[i] - full.samples[i]));
    }
    expect(worst < 1e-5f, "however many samples the device wants at a time");
}

void testClicks() {
    // 441 Hz: bends by at most 0.49 * 0.0628^2.
    const float smooth = 16000.0f / 32768 * MIDDLE * (2 * PI * 0.01f) * (2 * PI * 0.01f);
    Mixer mixer;
    const SoundId id = mixer.play(makeTone(1000, 10, true), {.volume = VOLUME_FULL});
    Rendered out = render(mixer, 4321);
    for (const float volume : {20.0f, 132.0f, 0.0f, 70.0f}) {
        mixer.setVolume(id, volume);
        append(out, render(mixer, 1111));
    }
    mixer.setPitch(id, 5);
    append(out, render(mixer, 700));
    mixer.setPitch(id, 0);
    append(out, render(mixer, 700));
    mixer.setLoudness(0);
    append(out, render(mixer, 1500));
    expect(out.highest(out.frames() - 700, out.frames(), 0) == 0, "the player's own volume at 0 is silence");
    mixer.setLoudness(1);
    append(out, render(mixer, 1500));
    mixer.stop(id);
    append(out, render(mixer, 1000));
    std::printf("      bends by at most %.5f; the tone alone by %.5f\n", out.sharpestBend(), smooth);
    // The volume glides, which adds a little, and a pitch of 5 semitones bends 1.8 times as much.
    expect(out.sharpestBend() < smooth * 2.6f, "no click where a sound starts, loops, changes, or is stopped");
    expect(!mixer.isPlaying(id) && mixer.playingCount() == 0 && out.highest(out.frames() - 700, out.frames(), 0) == 0, "a stopped one is gone");

    // The same loop at an odd pitch, and with an odd length: 40 times round.
    Mixer odd;
    odd.play(makeTone(777, 7, true), {.volume = VOLUME_FULL, .pitch = -3.3f});
    const Rendered loop = render(odd, 777 * 48);
    expect(loop.sharpestBend() < smooth * 1.05f, "a loop goes round without a click at any pitch");
}

void testTimes() {
    Mixer mixer;
    const SoundId later = mixer.play(makeTone(1000, 10, false), {.volume = VOLUME_FULL, .delay = 0.1});
    const Rendered out = render(mixer, 8000);
    expect(out.highest(0, 4410, 0) == 0 && out.highest(4411, 4700, 0) > 0, "a sound can start later, to the sample");
    expect(out.highest(5412, 8000, 0) == 0 && !mixer.isPlaying(later), "it ends with its recording");

    const SoundId timed = mixer.play(makeTone(1000, 10, true, 0.05));
    render(mixer, 2204);
    const bool is_still_there = mixer.isPlaying(timed);
    render(mixer, 2);
    expect(is_still_there && !mixer.isPlaying(timed), "or when its time is over");

    const SoundId looping = mixer.play(makeTone(1000, 10, true));
    render(mixer, 2500);
    mixer.setLoops(looping, false);
    render(mixer, 490);
    const bool plays_to_the_end = mixer.isPlaying(looping);
    render(mixer, 30);
    expect(plays_to_the_end && !mixer.isPlaying(looping), "a loop can be let go: it plays to its end");

    const SoundId unheard = mixer.play(makeTone(1000, 10, false), {.volume = 0});
    mixer.skip(999);
    const bool goes_on = mixer.isPlaying(unheard);
    mixer.skip(5);
    expect(goes_on && !mixer.isPlaying(unheard), "without a device sounds end in their time");

    const SoundId fading = mixer.play(makeTone(1000, 10, true), {.volume = VOLUME_FULL});
    render(mixer, 2000);
    mixer.stop(fading, 0.5);
    const Rendered fade = render(mixer, SECOND);
    expect(std::abs(fade.highest(SECOND / 4 - 200, SECOND / 4 + 200, 0) / fade.highest(0, 200, 0) - 0.5f) < 0.03f && fade.highest(SECOND / 2 + 1, SECOND, 0) == 0, "stopping can take a while");

    mixer.play(makeTone(1000, 10, true), {.group = SoundGroup::MUSIC});
    mixer.play(makeTone(1000, 10, true));
    mixer.play(makeTone(1000, 10, true), {.delay = 5});
    mixer.stopAll(SoundGroup::EFFECTS);
    render(mixer, 1000);
    expect(mixer.playingCount() == 1, "all effects can be stopped at once, also those that wait; music stays");
    const SoundId now = mixer.play(makeTone(1000, 10, true)), soon = mixer.play(makeTone(1000, 10, true), {.delay = 0.1}), much_later = mixer.play(makeTone(1000, 10, true), {.delay = 1});
    mixer.stopAllLater(SoundGroup::EFFECTS, 0.5);
    const SoundId after = mixer.play(makeTone(1000, 10, true));
    render(mixer, Mixer::RATE / 4);
    const bool go_on = mixer.isPlaying(now) && mixer.isPlaying(soon);
    render(mixer, Mixer::RATE / 2);
    expect(go_on && !mixer.isPlaying(now) && !mixer.isPlaying(soon), "all effects can be stopped a little later");
    expect(mixer.isPlaying(after) && mixer.isPlaying(much_later), "but not what came after that, or begins later still");
    mixer.stopAll(SoundGroup::EFFECTS);
    render(mixer, 1000);
    expect(mixer.play({}) == NO_SOUND, "a sound without a recording is none");
    mixer.stop(NO_SOUND);
    mixer.setPitch(fading, 3);
    mixer.setPitch(mixer.play(makeTone(1000, 10, true)), std::nanf(""));
    render(mixer, 100);
}

void testImportance() {
    Mixer mixer(4);
    const Sound tone = makeTone(1000, 10, true);
    std::vector<SoundId> ids;
    for (int i = 0; i < 10; i++) {
        ids.push_back(mixer.play(tone, {.volume = 20.0f + static_cast<float>(i), .importance = IMPORTANCE_OTHERS}));
    }
    const SoundId quiet_but_important = mixer.play(tone, {.volume = 19, .importance = IMPORTANCE_PLAYER});
    const SoundId silent = mixer.play(tone, {.volume = 0, .importance = IMPORTANCE_MUSIC});
    const Rendered crowded = render(mixer, 4000);
    float expected = loudnessOf(19);
    for (const int volume : {27, 28, 29}) {
        expected += loudnessOf(static_cast<float>(volume));
    }
    const float height = 16000.0f / 32768 * MIDDLE;
    expect(std::abs(crowded.highest(2000, 4000, 0) - expected * height) < 0.02f * expected && mixer.load().mixed == 4 && mixer.load().silenced == 7,
           "with room for 4: the most important one and the 3 loudest");
    expect(mixer.playingCount() == 12 && mixer.isPlaying(ids[0]), "the others go on unheard");
    for (int i = 1; i < 10; i++) {
        mixer.stop(ids[static_cast<std::size_t>(i)]);
    }
    mixer.stop(quiet_but_important);
    mixer.stop(silent);
    render(mixer, 1000);
    expect(std::abs(render(mixer, 2000).highest(0, 2000, 0) - loudnessOf(20) * height) < 0.0005f, "and come back when there is room");
}

void testPlaces() {
    const Sound tone = makeTone(1000, 10, true);
    const auto strengths = [&](SpeakerSetup setup, const Vec3f& place, std::vector<Listener> listeners = {{{100, 200, 5}, {0, 1, 0}}}) {
        Mixer mixer;
        mixer.setSpeakers(setup);
        mixer.setListeners(listeners);
        mixer.play(tone, {.volume = VOLUME_FULL, .place = place, .range = 1e9f});
        const Rendered out = render(mixer, 8000);
        std::vector<double> all;
        for (int channel = 0; channel < out.channels; channel++) {
            all.push_back(out.strength(3000, 8000, channel));
        }
        return all;
    };
    const Vec3f AHEAD = {100, 250, 5}, RIGHT = {150, 200, 5}, LEFT = {50, 200, 5}, BEHIND = {100, 150, 5}, HERE = {100, 200, 5};
    const auto stereo = strengths(SpeakerSetup::STEREO, RIGHT);
    const auto stereo_left = strengths(SpeakerSetup::STEREO, LEFT);
    expect(stereo[1] > stereo[0] * 3 && stereo_left[0] > stereo_left[1] * 3 && stereo[0] > 0, "stereo: what is on the right comes from there");
    const auto total = [](const std::vector<double>& all) {
        double sum = 0;
        for (const double one : all) {
            sum += one * one;
        }
        return std::sqrt(sum);
    };
    const double middle = total(strengths(SpeakerSetup::STEREO, HERE));
    bool is_even = true;
    for (const SpeakerSetup setup : {SpeakerSetup::STEREO, SpeakerSetup::SURROUND_5_1, SpeakerSetup::SURROUND_7_1}) {
        for (int turn = 0; turn < 36; turn++) {
            const float angle = static_cast<float>(turn) * PI / 18;
            for (const float distance : {0.5f, 3.0f, 60.0f}) {
                is_even &= std::abs(total(strengths(setup, {100 + distance * std::sin(angle), 200 + distance * std::cos(angle), 5})) / middle - 1) < 0.02;
            }
        }
    }
    expect(is_even, "all round the listener it stays equally loud, with any speakers");
    const auto front = strengths(SpeakerSetup::SURROUND_7_1, AHEAD);
    const auto right = strengths(SpeakerSetup::SURROUND_7_1, RIGHT);
    const auto rear = strengths(SpeakerSetup::SURROUND_7_1, BEHIND);
    expect(front[2] > 0.99 * middle && right[7] > 0.99 * middle && rear[4] > 0.6 * middle && std::abs(rear[4] - rear[5]) < 1e-6 && rear[0] < 0.01 && front[3] == 0,
           "7.1: ahead from the centre, the right from the side, behind from both rear ones, nothing for the bass");
    const auto rear_5_1 = strengths(SpeakerSetup::SURROUND_5_1, BEHIND);
    expect(rear_5_1.size() == 6 && rear_5_1[4] > 0.6 * middle && std::abs(rear_5_1[4] - rear_5_1[5]) < 1e-6, "5.1: behind from both rear ones");
    const auto split = strengths(SpeakerSetup::STEREO, RIGHT, {{{100, 200, 5}}, {{300, 200, 5}}});
    expect(split[0] == split[1] && split[0] > 0, "split screen: from the middle");
    const auto split_7_1 = strengths(SpeakerSetup::SURROUND_7_1, RIGHT, {{{100, 200, 5}}, {{300, 200, 5}}});
    expect(split_7_1[0] == split_7_1[1] && split_7_1[2] == 0 && split_7_1[7] == 0, "from the two front ones, whatever speakers there are");

    // Moves and turns: no click.
    Mixer mixer;
    mixer.setListeners(std::vector<Listener>{{{0, 0, 0}, {0, 1, 0}}});
    const SoundId id = mixer.play(tone, {.volume = VOLUME_FULL, .place = Vec3f{-100, 1, 0}});
    Rendered out;
    for (int i = 0; i < 200; i++) {
        mixer.setPlace(id, Vec3f{-100.0f + static_cast<float>(i), 1, 0});
        append(out, render(mixer, 735));
    }
    const float smooth = 16000.0f / 32768 * (2 * PI * 0.01f) * (2 * PI * 0.01f);
    expect(out.sharpestBend() < smooth * 1.2f, "what drives by doesn't click");
    expect(out.strength(735 * 4, 735 * 6, 0) < out.strength(735 * 90, 735 * 95, 0) / 5, "and is louder when it is near");

    // A broken race online can have somebody anywhere.
    constexpr float FAR = std::numeric_limits<float>::max(), NOWHERE = std::numeric_limits<float>::infinity();
    int broken = 0;
    for (const SpeakerSetup setup : {SpeakerSetup::STEREO, SpeakerSetup::HEADPHONES, SpeakerSetup::SURROUND_5_1, SpeakerSetup::SURROUND_7_1}) {
        Mixer lost;
        lost.setSpeakers(setup);
        const SoundId lost_id = lost.play(tone, {.volume = VOLUME_FULL, .place = Vec3f{10, 0, 0}});
        for (const Vec3f& place : {Vec3f{FAR, -FAR, 0}, Vec3f{NOWHERE, 1, 0}, Vec3f{std::nanf(""), 0, 0}}) {
            for (const Vec3f& listener : {Vec3f{-FAR, FAR, FAR}, Vec3f{0, NOWHERE, 0}, Vec3f{0, 0, 0}}) {
                lost.setListeners(std::vector<Listener>{{{0, 0, 0}, {0, 1, 0}}});
                lost.setPlace(lost_id, Vec3f{10, 0, 0});
                render(lost, 1000);  // loud, so that it has to fade
                lost.setListeners(std::vector<Listener>{{listener, {0, 1, 0}}});
                lost.setPlace(lost_id, place);
                const Rendered heard = render(lost, 1000);
                broken += static_cast<int>(std::ranges::count_if(heard.samples, [](float sample) { return !(std::abs(sample) <= 1); }));
            }
        }
        lost.setPlace(lost_id, Vec3f{10, 0, 0});
        const Rendered near_again = render(lost, 2000);
        double strength = 0;
        for (int channel = 0; channel < near_again.channels; channel++) {
            strength += near_again.strength(1000, 2000, channel);
        }
        broken += strength > 0.1 ? 0 : 1;
    }
    expect(broken == 0, "a place that is none does no harm");

    mixer.setListeners(std::vector<Listener>{{{0, 0, 0}}, {{100, 0, 0}}});
    expect(mixer.volumeAt(130, {13, 0, 700}) == 130 * 0.9f && mixer.volumeAt(130, {90, 0, 0}) > 119 && mixer.volumeAt(130, {0, 200, 0}) == 0,
           "the distance is over the ground, to the nearest listener, and nothing is heard from 130 metres on");
}

// Which ear hears a noise first, and which one its high notes.
void testHeadphones() {
    auto recording = std::make_shared<Recording>();
    recording->rate = SOUND_RATE;
    std::uint32_t random = 1;
    for (int i = 0; i < 20000; i++) {
        random = random * 1664525 + 1013904223;
        recording->samples.push_back(static_cast<std::int16_t>((random >> 18) - 8192));
    }
    const auto listen = [&](const Vec3f& place) {
        Mixer mixer;
        mixer.setSpeakers(SpeakerSetup::HEADPHONES);
        mixer.setListeners(std::vector<Listener>{{{0, 0, 0}, {0, 1, 0}}});
        mixer.play({recording, 0}, {.volume = VOLUME_FULL, .place = place});
        return render(mixer, 16000);
    };
    // How many samples the left ear is later.
    const auto delay = [](const Rendered& out) {
        double best = 0;
        int best_shift = 0;
        for (int shift = -60; shift <= 60; shift++) {
            double sum = 0;
            for (int i = 3000; i < 15000; i++) {
                sum += double(out.at(i + shift, 0)) * out.at(i, 1);
            }
            if (sum > best) {
                best = sum;
                best_shift = shift;
            }
        }
        return best_shift;
    };
    const auto highs = [](const Rendered& out, int ear) {
        double sum = 0;
        for (int i = 3000; i < 15000; i++) {
            sum += std::abs(out.at(i, ear) - out.at(i - 1, ear));
        }
        return sum / out.strength(3000, 15000, ear);
    };
    const Rendered right = listen({20, 0, 0}), left = listen({-20, 0, 0}), ahead = listen({0, 20, 0}), behind = listen({0, -20, 0});
    std::printf("      headphones: the left ear is %d samples late for the right, %d for the left, %d ahead\n", delay(right), delay(left), delay(ahead));
    expect(delay(right) >= 25 && delay(right) <= 32 && delay(left) == -delay(right) && delay(ahead) == 0, "0.65 milliseconds round the head, and none from ahead");
    expect(right.strength(3000, 15000, 1) > right.strength(3000, 15000, 0) * 1.3 && highs(right, 1) > highs(right, 0) * 1.3, "the far ear hears it softer and duller");
    expect(highs(behind, 0) < highs(ahead, 0) * 0.95, "behind is duller than ahead");
}

void testLimit() {
    Mixer mixer;
    for (int i = 0; i < 12; i++) {
        mixer.play(makeTone(1000, 10, true), {.volume = VOLUME_FULL});
    }
    const Rendered out = render(mixer, SECOND);
    const float highest = out.highest(0, SECOND, 0);
    int flat = 0;
    for (int i = 5001; i < SECOND; i++) {
        flat += out.at(i, 0) == out.at(i - 1, 0) && std::abs(out.at(i, 0)) > 0.99f;
    }
    expect(highest <= 1 && highest > 0.9f && flat == 0, "too much at once is turned down, not cut off");
    mixer.stopAll(SoundGroup::EFFECTS);
    render(mixer, SECOND);
    mixer.play(makeTone(1000, 10, true), {.volume = VOLUME_FULL});
    expect(std::abs(render(mixer, SECOND).highest(SECOND / 2, SECOND, 0) - 16000.0f / 32768 * MIDDLE) < 0.003f, "and it comes back afterwards");
}

// By so little that it could be taken for nothing.
void testHardlyTooLoud() {
    constexpr float A_LITTLE = 1.00005f;
    const Sound tone = makeTone(1000, 10, true);
    const auto highestAt = [&](float loudness) {
        Mixer mixer;
        mixer.setLoudness(loudness);
        render(mixer, SECOND);
        mixer.play(tone, {.volume = VOLUME_FULL});
        return render(mixer, SECOND).highest(0, SECOND, 0);
    };
    const float usual = highestAt(1);
    const float highest = highestAt(A_LITTLE / usual);
    std::printf("      %.6f loud where it would be %.6f\n", highest, A_LITTLE);
    expect(usual > 0 && usual < 1 && highest <= 1 && highest > 0.99f, "not even a little too much gets through");
}

// So much of one processor it takes to mix 200 sounds.
void testCost() {
    using Clock = std::chrono::steady_clock;
    for (const auto& [setup, name] : {std::pair(SpeakerSetup::STEREO, "stereo"), std::pair(SpeakerSetup::HEADPHONES, "headphones"), std::pair(SpeakerSetup::SURROUND_7_1, "7.1")}) {
        Mixer mixer(200);
        mixer.setSpeakers(setup);
        mixer.setListeners(std::vector<Listener>{{{0, 0, 0}, {0, 1, 0}}});
        std::vector<SoundId> ids;
        const Sound tone = makeTone(20000, 300, true, 0, 22050);
        for (int i = 0; i < 200; i++) {
            ids.push_back(mixer.play(tone, {.volume = 60, .pitch = static_cast<float>(i % 24) - 12, .place = Vec3f{static_cast<float>(i % 50), 10, 0}}));
        }
        double best = 1e9;
        std::vector<float> out(512 * 8);
        for (int round = 0; round < 5; round++) {
            const Clock::time_point start = Clock::now();
            for (int block = 0; block < 86; block++) {
                for (int i = 0; i < 200; i++) {
                    mixer.setPlace(ids[static_cast<std::size_t>(i)], Vec3f{static_cast<float>((i + block) % 50), 10, 0});
                }
                mixer.render(out.data(), 512);
            }
            best = std::min(best, std::chrono::duration<double>(Clock::now() - start).count());
        }
        std::printf("      200 moving sounds, %s: %.1f %% of one processor\n", name, best * 100 / (86.0 * 512 / SECOND));
        expect(mixer.load().mixed == 200 && best < 0.25 * 86 * 512 / SECOND, "200 sounds cost little");
    }
}

// Numbers close to 0 are slow. A recording that ends in silence must not cost more than one that doesn't.
void testSilenceCost() {
    using Clock = std::chrono::steady_clock;
    const auto cost = [](bool is_silent) {
        Sound sound = makeTone(100, 1, false, 0, 22050);
        Recording recording = *sound.recording;
        for (int i = 0; i < 3 * 22050; i++) {
            recording.samples.push_back(is_silent ? std::int16_t(0) : recording.samples[static_cast<std::size_t>(i)]);
        }
        sound.recording = std::make_shared<Recording>(recording);
        double best = 1e9;
        for (int round = 0; round < 3; round++) {
            Mixer mixer(100);
            mixer.setSpeakers(SpeakerSetup::HEADPHONES);
            mixer.setListeners(std::vector<Listener>{{{0, 0, 0}, {0, 1, 0}}});
            for (int i = 0; i < 100; i++) {
                mixer.play(sound, {.volume = 60, .place = Vec3f{static_cast<float>(i % 50), 10, 0}});
            }
            const Clock::time_point start = Clock::now();
            render(mixer, 2 * SECOND);
            best = std::min(best, std::chrono::duration<double>(Clock::now() - start).count());
        }
        return best;
    };
    const double tone = cost(false), silence = cost(true);
    std::printf("      100 sounds in headphones: %.1f %% of one processor, in silence %.1f %%\n", tone * 50, silence * 50);
    expect(silence < tone * 2.5, "silence costs no more than sound");
}

void testLists() {
    SoundPicker picker(7);
    bool never_twice = true, is_inside = true;
    float lowest = 0, highest = 0;
    for (int i = 0; i < static_cast<int>(SoundList::COUNT); i++) {
        const auto list = static_cast<SoundList>(i);
        std::set<SoundNumber> heard;
        SoundNumber last = SoundNumber(-1);
        for (int round = 0; round < 600; round++) {
            const PickedSound picked = picker.pick(list, true);
            never_twice &= picked.number != last;
            last = picked.number;
            heard.insert(last);
            lowest = std::min(lowest, picked.pitch);
            highest = std::max(highest, picked.pitch);
        }
        const auto all = soundsOf(list);
        is_inside &= heard == std::set<SoundNumber>(all.begin(), all.end());
    }
    expect(never_twice && is_inside, "with variety: never the same twice in a row, and all of the list's own");
    std::printf("      pitch from %.2f to %.2f semitones\n", lowest, highest);
    expect(lowest < -0.7f && highest > 0.7f && lowest >= -0.8f && highest <= 0.8001f, "a little higher or lower each time");
    bool same = false;
    for (int round = 0; round < 100; round++) {
        const PickedSound a = picker.pick(SoundList::BLOW, false), b = picker.pick(SoundList::BLOW, false);
        same |= a.number == b.number;
        never_twice &= a.pitch == 0;
    }
    expect(same && never_twice, "without it: as the original does it");
}

void testMusic() {
    const auto song = [](const char* name) { return Song{*TextId::parse(name), makeTone(SECOND / 10, 100, false)}; };
    Mixer mixer;
    Music music;
    std::vector<std::string> played;
    const auto run = [&](int updates) {
        for (int i = 0; i < updates; i++) {
            const SoundId before = music.handle;
            RR_musicUpdate(music, mixer, 0.0166f);
            if (music.handle != before) {
                played.push_back(currentSong(music)->id.text());
            }
            render(mixer, 735);
        }
    };
    RR_musicPlay(music);
    run(3);
    expect(music.handle == NO_SOUND && currentSong(music) == nullptr, "no songs: nothing happens");
    RR_musicInit(music, {song("mod:a"), song("mod:b"), song("mod:c")});
    music.level = MusicLevel::INTRO;
    RR_musicPlay(music);
    run(40);
    expect(played.size() >= 5 && played[0] == "mod:a" && played[1] == "mod:b" && played[2] == "mod:c" && played[3] == "mod:a", "songs of any number, one after the other");
    played.clear();
    chooseSong(music, mixer, song("mod:boss"));
    run(30);
    expect(played.size() >= 3 && std::ranges::count(played, "mod:boss") == std::ssize(played), "one song can be asked for: it plays over and over");
    chooseSong(music, mixer, song("mod:boss"));
    const SoundId handle = music.handle;
    RR_musicUpdate(music, mixer, 0);
    expect(music.handle == handle, "asking again doesn't start it again");
    chooseSong(music, mixer, std::nullopt);
    played.clear();
    run(10);
    expect(!played.empty() && played[0] != "mod:boss", "and then the list goes on");
    const auto skipped = [&](int direction) {
        const std::size_t before = music.current;
        skipSong(music, mixer, direction);
        RR_musicUpdate(music, mixer, 0);
        return (music.current + 3 - before) % 3;
    };
    expect(skipped(1) == 1 && skipped(1) == 1 && skipped(-1) == 2 && skipped(-1) == 2 && skipped(-1) == 2, "one can go on to the next song, and back to the one before");
    // Pressed twice while the next one is still being read.
    std::string asked;
    music.songs = {{*TextId::parse("mod:x"), {}}, {*TextId::parse("mod:y"), {}}, {*TextId::parse("mod:z"), {}}};
    music.read = [&](const TextId& id, Sound&) { return asked = id.text(), SongState::NOT_YET; };
    music.current = 0;
    skipSong(music, mixer, 1);
    RR_musicUpdate(music, mixer, 0);
    skipSong(music, mixer, 1);
    RR_musicUpdate(music, mixer, 0);
    expect(asked == "mod:z", "also while it is still read");
}

// A mod's recording with two channels: in stereo without a place, and from its place with one.
void testStereo() {
    auto recording = std::make_shared<Recording>(*makeTone(SECOND, 440, false).recording);
    recording->right.assign(recording->samples.size(), 0);
    const Sound sound = {recording};
    for (const SpeakerSetup setup : {SpeakerSetup::STEREO, SpeakerSetup::HEADPHONES, SpeakerSetup::SURROUND_5_1, SpeakerSetup::SURROUND_7_1}) {
        Mixer mixer;
        mixer.setSpeakers(setup);
        mixer.setListeners(std::vector<Listener>{{{0, 0, 0}, {1, 0, 0}}});
        const SoundId id = mixer.play(sound);
        const Rendered plain = render(mixer, SECOND / 4);
        bool is_only_left = plain.strength(0, plain.frames(), 0) > 0.1;
        for (int channel = 1; channel < plain.channels; channel++) {
            is_only_left &= plain.highest(0, plain.frames(), channel) == 0;
        }
        expect(is_only_left, "what is only on the left of a recording comes from the front left");
        mixer.stop(id);
        render(mixer, SECOND / 10);
        mixer.play(sound, {.place = Vec3f{0, -10, 0}});  // on the right
        const Rendered placed = render(mixer, SECOND / 4);
        std::vector<double> strengths;
        for (int channel = 0; channel < placed.channels; channel++) {
            strengths.push_back(placed.strength(SECOND / 10, placed.frames(), channel));
        }
        const auto loudest = std::ranges::max_element(strengths) - strengths.begin();
        const int wanted = setup == SpeakerSetup::SURROUND_7_1 ? 7 : setup == SpeakerSetup::SURROUND_5_1 ? 5 : 1;
        expect(loudest == wanted && strengths[0] < strengths[static_cast<std::size_t>(wanted)], "with a place it comes from there");
    }
    Mixer mixer;
    const SoundId id = mixer.play(makeTone(1000, 10, false), {.repeats = true});
    const Rendered out = render(mixer, SECOND);
    expect(mixer.isPlaying(id) && out.strength(SECOND / 2, SECOND, 0) > 0.1 && out.sharpestBend() < 0.02f, "one without a loop can go on at its beginning, without a click");
}

void testAddedSounds() {
    AddedSounds added;
    const TextId crash = soundGroupId(SoundList::CRASH), own = *TextId::parse("mod:horns"), horn = *TextId::parse("mod:sound_horn"), rare = *TextId::parse("mod:sound_rare");
    added.add(crash, horn, static_cast<float>(soundsOf(SoundList::CRASH).size()));
    added.add(own, rare, 1);
    added.add(own, horn, 3);
    SoundPicker plain(5), with(5);
    with.useAdded(&added);
    bool is_same = true;
    int own_count = 0, rare_count = 0;
    for (int i = 0; i < 4000; i++) {
        is_same &= plain.pick(SoundList::BLOW, true).number == with.pick(SoundList::BLOW, true).number;
    }
    for (int i = 0; i < 4000; i++) {
        const TextId* const picked = added.find(with.pick(SoundList::CRASH, false).number);
        own_count += picked != nullptr && *picked == horn ? 1 : 0;
        rare_count += *added.find(*with.pick(own)) == rare ? 1 : 0;
    }
    expect(is_same, "a group that nobody adds to is picked from as before");
    expect(std::abs(own_count - 2000) < 200 && std::abs(rare_count - 1000) < 150, "added sounds come as often as they weigh");
    expect(!with.pick(*TextId::parse("mod:nothing")), "and nothing comes of a group that isn't there");
}

void testSongsOfMods() {
    Mixer mixer;
    Music music;
    const auto id = [](const char* name) { return *TextId::parse(name); };
    int asked = 0;
    RR_musicInit(music, {{id("base:song_1"), makeTone(1000, 10, false)}, {id("base:song_2"), makeTone(1000, 10, false)}});
    music.read = [&](const TextId& song, Sound& sound) {
        asked++;
        if (song == id("mod:song_broken")) {
            return SongState::BROKEN;
        }
        sound = makeTone(1000, 10, false);
        return asked % 3 == 0 ? SongState::READY : SongState::NOT_YET;
    };
    music.level = MusicLevel::MENU;
    RR_musicPlay(music);
    RR_musicUpdate(music, mixer, 0);
    changeSongs(music, mixer, {{id("base:song_1"), makeTone(1000, 10, false)}, {id("base:song_2"), makeTone(1000, 10, false)}, {id("mod:song_new"), {}}, {id("mod:song_broken"), {}}},
                [](int) { return 0; });
    expect(mixer.isPlaying(music.handle) && currentSong(music)->id == id("base:song_1"), "the song goes on when others are added");
    std::vector<std::string> heard;
    SoundId last = NO_SOUND;
    for (int i = 0; i < 400; i++) {
        RR_musicUpdate(music, mixer, 0.01f);
        if (music.handle != last) {
            heard.push_back(currentSong(music)->id.text());
            last = music.handle;
        }
        mixer.skip(300);
    }
    const std::vector<std::string> wanted = {"base:song_1", "base:song_2", "mod:song_new", "base:song_1", "base:song_2", "mod:song_new"};
    expect(heard.size() > wanted.size() && std::equal(wanted.begin(), wanted.end(), heard.begin()) && music.songs.size() == 3, "they play in turn, and a broken one is left out");
    chooseSong(music, mixer, Song{id("mod:song_broken"), {}});
    for (int i = 0; i < 10; i++) {
        mixer.skip(2000);
        RR_musicUpdate(music, mixer, 0.01f);
    }
    expect(!music.wanted && mixer.isPlaying(music.handle), "a broken one that is wanted too");
    changeSongs(music, mixer, {{id("base:song_2"), makeTone(1000, 10, false)}}, [](int) { return 0; });
    expect(music.songs.size() == 1 && music.current == 0, "and they can go again");

    // One that is wanted is read once, however often it repeats.
    asked = 2;
    chooseSong(music, mixer, Song{id("mod:song_new"), {}});
    last = NO_SOUND;
    int times = 0;
    for (int i = 0; i < 200; i++) {
        RR_musicUpdate(music, mixer, 0.01f);
        times += music.handle != last ? 1 : 0;
        last = music.handle;
        mixer.skip(300);
    }
    expect(asked == 3 && times > 2, "a wanted one begins again without being read again");

    Music waiting;
    RR_musicInit(waiting, {{id("base:song_1"), makeTone(1000, 10, false)}, {id("base:song_2"), makeTone(1000, 10, false)}});
    changeSongs(waiting, mixer, {{id("base:song_1"), makeTone(1000, 10, false)}, {id("base:song_2"), makeTone(1000, 10, false)}, {id("mod:song_new"), {}}}, [](int) { return 0; });
    RR_musicPlay(waiting);
    RR_musicUpdate(waiting, mixer, 0);
    expect(currentSong(waiting)->id == id("base:song_1"), "the first song stays the first, also if a mod's came before any was played");
}

}  // namespace

int main() {
    testStereo();
    testAddedSounds();
    testSongsOfMods();
    testLevels();
    testClicks();
    testTimes();
    testImportance();
    testPlaces();
    testHeadphones();
    testLimit();
    testHardlyTooLoud();
    testLists();
    testMusic();
    testCost();
    testSilenceCost();
    return finishTest("mixer_test");
}
