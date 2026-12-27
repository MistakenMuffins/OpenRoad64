// Compares our sounds with what the original really sends to the speakers: its machine code runs with its own sound library and
// its sound chip's program (rsp.hpp), all out of the player's ROM. The music player and the lists of sounds are compared, too.
//
// Allowed differences, all measured here:
// - Each of our samples may be up to 0.012 of the loudest beside the original's: the original's chip has the curve between two
//   samples in a table of its own, and works with 16 bits.
// - The original's player goes on 60 times a second, but its chip makes 736 samples each time, which is a bit longer, and it can
//   only change something at quarters of them. So its changes and ends come up to a frame (17 ms) early or late, more and more so
//   for a second, then it starts over. Ours come at once. Here the changes are compared in the first second.
// - Recordings with 44100 samples a second start 3 samples earlier in the original than the others.
// - The original's pitch is up to 0.7 % off for far lower notes, as it only comes close to the powers of 2.
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <numbers>
#include <string>
#include <thread>
#include <vector>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "audio/music.hpp"
#include "audio/sound_lists.hpp"
#include "calls.hpp"
#include "layout.hpp"
#include "race.hpp"
#include "rsp.hpp"

namespace {

constexpr int THREADS = 8;
constexpr float SAMPLE_DIFFERENCE = 0.012f;
constexpr int QUARTER = SOUND_FRAME / 4;
constexpr int STATE_TITLE = 1;

using Samples = std::vector<float>;  // left and right in turn

class OriginalSound {
public:
    // Without music, unless a test wants the original's own player.
    explicit OriginalSound(const OriginalGame& game, bool has_music = false) : m_program(game.program), m_console(game.program, game.rom_path), m_rsp(m_console.cpu), m_memory(m_console, game) {
        Cpu& cpu = m_console.cpu;
        cpu.setHook(address("RR_worldDraw"), [&cpu] { cpu.returnFromHook(0); });
        if (!has_music) {
            cpu.setHook(address("RR_musicUpdate"), [&cpu] { cpu.returnFromHook(0); });
        }
        cpu.setProbe(address("RR_gameFrame"), [&cpu] { cpu.stop(); });
        cpu.setProbe(address("n_alSynSetPitch"), [&cpu, this] { pitch = std::bit_cast<float>(cpu.arg(1)); });
        m_console.on_sound_task = [this](u32 task) { m_rsp.run(task); };
        m_console.on_sound = [this](u32 from, u32 bytes) {
            for (u32 i = 0; i < bytes; i += 2) {
                heard.push_back(static_cast<float>(static_cast<s16>(m_console.cpu.read16(from + i))) / 32768);
            }
        };
        m_console.boot();
        for (int i = 0; i < 400 && m_console.cpu.read32(m_memory.global("g_state")) != STATE_TITLE; i++) {
            m_console.run();
        }
        cpu.setHook(address("RR_stateRequest"), [&cpu] { cpu.returnFromHook(0); });  // no race: that has sounds of its own
        run(5);
        heard.clear();
    }

    void run(int frames) {
        for (int i = 0; i < frames; i++) {
            m_console.run();
        }
    }
    template <typename... Args>
    s32 call(const char* name, Args... args) { return m_console.callInt(name, args...); }
    s32 startEffect(int number, int volume) { return call("MusStartEffect2", number, volume, 128, 0, -1); }
    Cpu& cpu() { return m_console.cpu; }
    u32 address(const char* name) const { return m_program.address(name); }
    u32 global(const char* name) { return m_memory.global(name); }

    Samples heard;
    float pitch = 0;  // the last that it has set

private:
    const Program& m_program;
    Console m_console;
    Rsp m_rsp;
    GameMemory m_memory;
};

struct Comparison {
    float worst = 1;
    int at = 0;     // our sample
    int shift = 0;  // the original's are so much later
};

// The original has 128 steps from left to right, so none is exactly the middle: effects are half a step to the left, songs half
// a step to the right. That is a tenth of a decibel. Ours are in the middle.
struct Sides {
    float left, right;
};
const float HALF_STEP = std::numbers::pi_v<float> / 2 * 0.5f / 127;
const Sides EFFECT_SIDES = {std::cos(std::numbers::pi_v<float> / 4 - HALF_STEP) / MIDDLE, std::sin(std::numbers::pi_v<float> / 4 - HALF_STEP) / MIDDLE};
const Sides SONG_SIDES = {EFFECT_SIDES.right, EFFECT_SIDES.left};

// What was asked for sounds at the same moment on both sides, but the original's has a buffer and a filter's delay before it.
Comparison compare(const Samples& original, const Samples& ours, int samples, const Sides& sides = EFFECT_SIDES) {
    constexpr int EARLIEST = 1286, LATEST = 1298;
    Comparison best;
    for (int shift = EARLIEST; shift <= LATEST; shift++) {
        Comparison now = {0, 0, shift};
        const int count = std::min(samples, static_cast<int>(original.size()) / 2 - shift);
        for (int i = 0; i < count; i++) {
            const float difference = std::max(std::abs(original[(i + shift) * 2] - ours[i * 2] * sides.left), std::abs(original[(i + shift) * 2 + 1] - ours[i * 2 + 1] * sides.right));
            if (difference > now.worst) {
                now.worst = difference;
                now.at = i;
            }
        }
        if (now.worst < best.worst) {
            best = now;
        }
    }
    return best;
}

// So long the original takes for it.
int framesOf(const Sound& sound) { return static_cast<int>(std::ceil(sound.seconds * SOUND_RATE / SOUND_FRAME)); }

// To compare: without the quarter in which the original can be over already.
int lastSample(const Sound& sound, int frames) {
    const int most = frames * SOUND_FRAME;
    return sound.seconds == 0 ? most : std::min(most, static_cast<int>(sound.seconds * SOUND_RATE) - QUARTER - 8);
}

class OurSound {
public:
    Mixer mixer;
    Samples heard;
    void run(int frames) {
        const std::size_t before = heard.size();
        heard.resize(before + std::size_t(frames) * SOUND_FRAME * 2);
        for (int i = 0; i < frames; i++) {
            mixer.render(heard.data() + before + std::size_t(i) * SOUND_FRAME * 2, SOUND_FRAME);
        }
    }
};

void inThreads(int count, const std::function<void(int)>& work) {
    std::atomic<int> next = 0;
    std::vector<std::thread> threads;
    for (int i = 0; i < THREADS; i++) {
        threads.emplace_back([&] {
            for (int number = next++; number < count; number = next++) {
                work(number);
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
}

// Every effect, to its end or for three seconds: the samples, and how long the game thinks that it plays.
void testEffects(const OriginalGame& game, const SoundAssets& assets) {
    constexpr int MOST_FRAMES = 180;
    const int count = static_cast<int>(assets.sounds.size());
    std::vector<Comparison> results(static_cast<std::size_t>(count));
    std::atomic<int> wrong_ends = 0;
    inThreads(count, [&](int number) {
        const Sound& sound = *assets.sounds.find(baseId(AssetKind::SOUND, number));
        const int ends = sound.seconds == 0 ? MOST_FRAMES + 1 : framesOf(sound);
        const int frames = std::min(ends + 3, MOST_FRAMES);
        OriginalSound original(game);
        const s32 handle = original.startEffect(number, 128);
        OurSound ours;
        const SoundId id = ours.mixer.play(sound);
        int original_end = 0;
        for (int frame = 1; frame <= frames; frame++) {
            original.run(1);
            ours.run(1);
            // Ours plays its last sample exactly at the end, the original's looks a frame later.
            original_end = original_end == 0 && original.call("MusHandleAsk", handle) == 0 ? frame : original_end;
        }
        original.run(4);  // what still waits in its buffer
        const bool is_right = frames <= ends ? ours.mixer.isPlaying(id) == (frames < ends) && original_end == 0
                                             : !ours.mixer.isPlaying(id) && std::abs(original_end - ends) <= 2;
        if (!is_right) {
            wrong_ends++;
            std::printf("      sound %d: ends after %d frames, the original's after %d\n", number, ends, original_end);
        }
        // Without the last quarter of a frame, in which the original may be over already.
        results[static_cast<std::size_t>(number)] = compare(original.heard, ours.heard, lastSample(sound, frames));
    });
    int wrong = 0;
    float worst = 0;
    for (int number = 0; number < count; number++) {
        const Comparison& result = results[static_cast<std::size_t>(number)];
        worst = std::max(worst, result.worst);
        if (result.worst > SAMPLE_DIFFERENCE) {
            wrong++;
            std::printf("      sound %d: %.4f beside the original's at sample %d (shift %d)\n", number, result.worst, result.at, result.shift);
        }
    }
    std::printf("      %d sounds, at most %.4f beside the original's\n", count, worst);
    expect(count == 312 && wrong == 0, "every sound comes out of the speakers as the original's");
    expect(wrong_ends == 0, "and plays as long");
}

// The volume while it plays: the engine's sound, which goes on for ever.
void testVolumes(const OriginalGame& game, const SoundAssets& assets) {
    constexpr int CHANGES = 28, PARTS = 10;
    const Sound& sound = *assets.sounds.find(baseId(SOUND_ENGINE_0_RUN));
    std::array<Comparison, PARTS> results;
    inThreads(PARTS, [&](int part) {
        OriginalSound original(game);
        OurSound ours;
        const s32 handle = original.startEffect(SOUND_ENGINE_0_RUN, 19);
        const SoundId id = ours.mixer.play(sound, {.volume = 19});
        for (int i = 0; i < CHANGES; i++) {
            const int volume = (part + i * PARTS) % 256;
            const int now = i % 2 == 0 ? volume : 255 - volume;  // up and down
            original.call("MusHandleSetVolume", handle, now);
            ours.mixer.setVolume(id, static_cast<float>(now) + 0.9f);  // the original cuts off what is behind the point
            original.run(2);
            ours.run(2);
        }
        original.run(4);
        results[static_cast<std::size_t>(part)] = compare(original.heard, ours.heard, 2 * CHANGES * SOUND_FRAME);
    });
    float worst = 0;
    for (const Comparison& result : results) {
        worst = std::max(worst, result.worst);
    }
    std::printf("      volumes: at most %.4f beside the original's\n", worst);
    expect(worst < SAMPLE_DIFFERENCE, "every volume is as loud as the original's, and gets there as fast");
}

void testPitch(const OriginalGame& game) {
    OriginalSound original(game);
    const s32 handle = original.startEffect(SOUND_ENGINE_0_RUN, 128);
    original.run(3);
    float worst = 0;
    for (float semitones = -24; semitones <= 12; semitones += 0.25f) {
        original.call("MusHandleSetFreqOffset", handle, std::bit_cast<u32>(semitones));
        original.run(2);
        // The recording has half of the chip's rate.
        worst = std::max(worst, std::abs(original.pitch / (0.5f * std::exp2(semitones / 12)) - 1));
    }
    std::printf("      pitch: at most %.2f %% off\n", worst * 100);
    expect(worst < 0.007f, "semitones change the pitch as the original's");
}

// Some at once, with different volumes, and one that is stopped.
void testMix(const OriginalGame& game, const SoundAssets& assets) {
    OriginalSound original(game);
    OurSound ours;
    const auto start = [&](SoundNumber number, int volume) {
        original.startEffect(number, volume);
        return ours.mixer.play(*assets.sounds.find(baseId(number)), {.volume = static_cast<float>(volume)});
    };
    const auto run = [&](int frames) {
        original.run(frames);
        ours.run(frames);
    };
    start(SOUND_SKID, 60);
    run(5);
    start(SOUND_ROLL_GRASS, 70);
    run(3);
    start(SOUND_SWING_1, 50);
    start(SOUND_CRY_SPORT_MALE_HARD_1, 70);
    run(30);
    original.call("MusStop", 1, 0);
    ours.mixer.stopAll(SoundGroup::EFFECTS);
    run(10);
    original.run(4);
    const Comparison result = compare(original.heard, ours.heard, 38 * SOUND_FRAME - 8);
    std::printf("      four at once: at most %.4f beside the original's\n", result.worst);
    expect(result.worst < SAMPLE_DIFFERENCE, "four sounds at once are the same mixture");
    const auto silent_from = [](const Samples& samples, int from) { return std::all_of(samples.begin() + std::ptrdiff_t(from) * 2, samples.end(), [](float s) { return s == 0; }); };
    expect(silent_from(original.heard, result.shift + 38 * SOUND_FRAME) && !silent_from(original.heard, result.shift + 37 * SOUND_FRAME) &&
               silent_from(ours.heard, 38 * SOUND_FRAME + static_cast<int>(Mixer::SHORT_FADE * SOUND_RATE) + 2),
           "and end together: the original's at once, ours within 5 milliseconds");
}

// The start of each song, and all of the shortest one.
void testSongs(const OriginalGame& game, const SoundAssets& assets) {
    constexpr int VOLUME = 105;
    std::array<Comparison, 7> results;
    std::atomic<int> wrong_ends = 0;
    inThreads(7, [&](int i) {
        const Sound& sound = *assets.songs.find(baseId(AssetKind::SONG, i + 1));
        OriginalSound original(game);
        OurSound ours;
        const s32 handle = original.call("MusStartSong", original.global(("g_song_data" + std::to_string(i + 1)).c_str()));
        original.call("MusHandleSetVolume", handle, VOLUME);
        ours.mixer.play(sound, {.volume = VOLUME});
        const int ends = framesOf(sound);
        const bool is_whole = i == 6;
        const int frames = is_whole ? ends : 300;
        ours.run(frames);
        int original_end = 0;
        for (int frame = 1; frame <= frames + 8; frame++) {
            original.run(1);
            original_end = original_end == 0 && original.call("MusHandleAsk", handle) == 0 ? frame : original_end;
        }
        wrong_ends += is_whole ? std::abs(original_end - ends) > 2 : original_end != 0;
        if (is_whole) {
            std::printf("      the shortest song: %.1f s, %d frames, the original's %d\n", sound.seconds, ends, original_end);
        }
        results[static_cast<std::size_t>(i)] = compare(original.heard, ours.heard, lastSample(sound, frames), SONG_SIDES);
    });
    float worst = 0;
    for (const Comparison& result : results) {
        worst = std::max(worst, result.worst);
    }
    std::printf("      songs: at most %.4f beside the original's\n", worst);
    expect(worst < SAMPLE_DIFFERENCE, "all seven songs come out of the speakers as the original's");
    expect(wrong_ends == 0, "and are over at the same time");
}

// --- The music player ---

// Lets both players do the same for a while: levels of the game, the player's settings, the pause menu, shuffling.
void testMusicPlayer(const OriginalGame& game, const SoundAssets& assets) {
    OriginalSound original(game, true);
    Cpu& cpu = original.cpu();
    const u32 g_music = original.global("g_music");
    int song_ends = 0;  // songs are minutes long: this ends one by hand
    s32 volume_told = 0;
    int starts = 0;
    u32 data_started = 0;
    cpu.setHook(original.address("MusHandleAsk"), [&] { cpu.returnFromHook(song_ends > 0 ? 0u : 1u); });
    cpu.setHook(original.address("MusStartSong"), [&] {
        starts++;
        song_ends = 0;
        data_started = cpu.arg(0);
        cpu.returnFromHook(77);
    });
    cpu.setHook(original.address("MusHandleSetVolume"), [&] {
        volume_told = static_cast<s32>(cpu.arg(1));
        cpu.returnFromHook(0);
    });
    cpu.setHook(original.address("MusHandleStop"), [&] {
        song_ends = 1;
        cpu.returnFromHook(0);
    });

    Mixer mixer;
    Music music;
    RR_musicInit(music, originalSongs(assets));
    original.call("RR_musicInit", g_music, original.global("g_songs"));
    song_ends = 1;
    const u32 g_state = original.global("g_state");
    struct State {
        int number;
        MusicLevel level;
    };
    // One for each level: the original also notices going from one place to another of the same level.
    constexpr State STATES[] = {{1, MusicLevel::INTRO}, {35, MusicLevel::MENU}, {28, MusicLevel::RACE}, {31, MusicLevel::OFF}};
    music.level = MusicLevel::INTRO;
    Random random{99};
    Random shuffles{1234};
    original.call("RR_randSeed", 1234);
    const auto pick = [&shuffles](int count) { return RR_randI(shuffles, count); };
    const TextId ids[] = {baseId(SONG_1), baseId(SONG_2), baseId(SONG_3), baseId(SONG_4), baseId(SONG_5), baseId(SONG_6), baseId(SONG_7)};
    int differences = 0, updates = 0, quiet = 0;
    const auto both = [&](const char* name, const std::function<void()>& ours) {
        original.call(name);
        ours();
    };
    both("RR_musicPlay", [&] { RR_musicPlay(music); });
    for (int i = 0; i < 20'000; i++) {
        switch (RR_randI(random, 60)) {
            case 0: {
                const State& state = STATES[RR_randI(random, static_cast<int>(std::size(STATES)))];
                cpu.write32(g_state, static_cast<u32>(state.number));
                music.level = state.level;
                break;
            }
            case 1:
                music.race_volume = RR_randI(random, 11);
                cpu.write32(original.global("g_music_volume_race"), static_cast<u32>(music.race_volume));
                break;
            case 2:
                music.menu_volume = RR_randI(random, 11);
                cpu.write32(original.global("g_music_volume_menu"), static_cast<u32>(music.menu_volume));
                break;
            case 3: both("RR_musicFadeOut", [&] { RR_musicFadeOut(music); }); break;
            case 4: both("RR_musicMute", [&] { RR_musicMute(music); }); break;
            case 5:
            case 6: both("RR_musicFadeIn", [&] { RR_musicFadeIn(music); }); break;
            case 7:
                if (music.muted != 0) {  // else the original forgets to tell the library; it never calls it at all
                    both("RR_musicUnmute", [&] { RR_musicUnmute(music); });
                }
                break;
            case 8: both("RR_musicNext", [&] { RR_musicNext(music, mixer); }); break;
            case 9:
                if (i % 2 == 0) {
                    both("RR_musicShuffle", [&] { RR_musicShuffle(music, pick); });
                } else {
                    both("RR_musicShuffleOnce", [&] { RR_musicShuffleOnce(music, pick); });
                }
                break;
            default: break;
        }
        if (RR_randI(random, 500) == 0) {
            both("RR_musicStop", [&] { RR_musicStop(music, mixer); });
            both("RR_musicPlay", [&] { RR_musicPlay(music); });
        }
        const float seconds = 0.016f + RR_randF(random, 0.05f);
        cpu.write32(original.global("g_frame_dt"), std::bit_cast<u32>(seconds));
        original.call("RR_musicUpdate");
        RR_musicUpdate(music, mixer, seconds);
        updates++;
        const float volume = std::bit_cast<float>(cpu.read32(g_music + at::Music::volume.offset));
        const float target = std::bit_cast<float>(cpu.read32(g_music + at::Music::target.offset));
        const u32 first_song = original.global("g_song_data1");
        const TextId& song = ids[(data_started - first_song) / (original.global("g_song_data2") - first_song)];
        quiet += music.volume == 0;
        if (volume != music.volume || target != music.target || currentSong(music)->id != song || volume_told != static_cast<s32>(music.volume * 105)) {
            if (differences++ < 5) {
                std::printf("      update %d: volume %f and %f, target %f and %f, %s and %s\n", i, music.volume, volume, music.target, target, currentSong(music)->id.text().c_str(),
                            song.text().c_str());
            }
        }
    }
    std::printf("      %d updates of the music, %d silent, %d songs started\n", updates, quiet, starts);
    expect(differences == 0 && starts > 100, "the music player does the same as the original's: songs, order, volume");
}

// --- Lists ---

void testLists(const OriginalGame& game) {
    OriginalSound original(game);
    struct Pick {
        const char* name;
        SoundList list;
        s32 argument = 0;
    };
    std::vector<Pick> picks = {{"RR_sfxPickLand", SoundList::LAND},     {"RR_sfxPickCrash", SoundList::CRASH},    {"RR_sfxPickBlow", SoundList::BLOW},
                               {"RR_sfxPickSmack", SoundList::SMACK},   {"RR_sfxPickSpray", SoundList::SPRAY},    {"RR_sfxPickZap", SoundList::ZAP},
                               {"RR_sfxPickSwing", SoundList::SWING},   {"RR_sfxPickWrecked", SoundList::WRECKED}, {"RR_sfxPickBusted", SoundList::BUSTED, 0},
                               {"RR_sfxPickBusted", SoundList::BUSTED_MALE, 1}, {"RR_sfxPickBusted", SoundList::BUSTED_FEMALE, 2},
                               {"RR_sfxPickCopShout", SoundList::SHOUT_COP_MALE, 40}, {"RR_sfxPickCopShout", SoundList::SHOUT_COP_MALE, 41},
                               {"RR_sfxPickCopShout", SoundList::SHOUT_COP_FEMALE, 42}, {"RR_sfxPickCopShout", SoundList::SHOUT_COP_FEMALE, 44}};
    for (int skin = 0; skin < 45; skin++) {
        picks.push_back({"RR_sfxPickCryLight", cryList(voiceOf(skin), Cry::LIGHT), skin});
        picks.push_back({"RR_sfxPickCryHard", cryList(voiceOf(skin), Cry::HARD), skin});
        picks.push_back({"RR_sfxPickCryKo", cryList(voiceOf(skin), Cry::KO), skin});
    }
    int differences = 0;
    SoundPicker picker(4321);
    original.call("RR_randSeed", 4321);
    for (int round = 0; round < 40; round++) {
        for (const Pick& pick : picks) {
            const s32 wanted = original.call(pick.name, pick.argument);
            const PickedSound picked = picker.pick(pick.list, false);
            if (wanted != picked.number || picked.pitch != 0) {
                if (differences++ < 5) {
                    std::printf("      %s(%d): %d, the original's %d\n", pick.name, pick.argument, picked.number, wanted);
                }
            }
        }
    }
    expect(differences == 0, "with the original's choice, all lists give its sounds with the same random numbers");
}

}  // namespace

int main() {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        std::printf("skipped: no ROM\n");
        return 0;
    }
    const SoundAssets assets = convertSounds(readWholeFile(game->rom_path));
    testEffects(*game, assets);
    testVolumes(*game, assets);
    testPitch(*game);
    testMix(*game, assets);
    testSongs(*game, assets);
    testMusicPlayer(*game, assets);
    testLists(*game);
    return finishTest("sound_calls_test");
}
