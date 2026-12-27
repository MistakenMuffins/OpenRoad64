// The device behind the mixer, with SDL's dummy: it asks for samples as a real one does, and nobody hears them. The plugs that
// are pulled are those of a made-up list.
#include <SDL3/SDL.h>

#include <chrono>
#include <cmath>
#include <functional>
#include <thread>

#include "../check_test.hpp"
#include "audio/sound_output.hpp"

namespace {

Sound longTone() {
    auto recording = std::make_shared<Recording>();
    recording->rate = SOUND_RATE;
    for (int i = 0; i < SOUND_RATE; i++) {
        recording->samples.push_back(static_cast<std::int16_t>(8000 * std::sin(i * 0.05)));
    }
    return {recording, 1};
}

bool waitFor(const std::function<bool()>& happens, SoundOutput& output, const OutputChoice& choice) {
    for (int i = 0; i < 400; i++) {
        if (happens()) {
            return true;
        }
        output.update(choice, SDL_GetTicksNS());
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

void tellAboutDevices(Uint32 type) {
    SDL_Event event = {};
    event.type = type;
    SDL_PushEvent(&event);
}

void testDevice() {
    Mixer mixer;
    std::vector<OutputDevice> plugged;
    SoundOutput output(mixer, [&] { return plugged; });
    OutputChoice choice;

    // None at all: the sound ends in its time.
    SoundId id = mixer.play(longTone());
    const Uint64 start = SDL_GetTicksNS();
    output.update(choice, start);
    output.update(choice, start + SDL_NS_PER_SECOND / 2);
    expect(!output.isOpen() && mixer.isPlaying(id), "without a device nothing opens");
    output.update(choice, start + SDL_NS_PER_SECOND);
    output.update(choice, start + SDL_NS_PER_SECOND * 11 / 10);
    expect(!mixer.isPlaying(id), "but the time goes by all the same");

    const std::vector<OutputDevice> real = outputDevices();
    expect(real.size() >= 2 && real[0].id == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK && real[0].channels > 0 && !real[1].name.empty(), "SDL's devices are listed, the default one first");
    const OutputDevice speakers = {SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, "", 6};
    const OutputDevice headphones = {real.back().id, "Headphones", 2};

    plugged = {speakers};
    tellAboutDevices(SDL_EVENT_AUDIO_DEVICE_ADDED);
    id = mixer.play(longTone());
    expect(waitFor([&] { return output.isOpen(); }, output, choice) && output.setup() == SpeakerSetup::SURROUND_5_1 && mixer.channels() == 6, "a device that comes is used, with all of its speakers");
    expect(waitFor([&] { return !mixer.isPlaying(id); }, output, choice), "it asks for the samples: the sound plays to its end");

    plugged = {speakers, headphones};
    tellAboutDevices(SDL_EVENT_AUDIO_DEVICE_ADDED);
    choice.device = "Headphones";
    output.update(choice, SDL_GetTicksNS());
    expect(output.isOpen() && output.deviceName() == "Headphones" && output.setup() == SpeakerSetup::STEREO, "the player's choice takes effect at once");

    id = mixer.play(longTone());
    plugged = {speakers};
    tellAboutDevices(SDL_EVENT_AUDIO_DEVICE_REMOVED);
    output.update(choice, SDL_GetTicksNS());
    expect(output.isOpen() && output.deviceName().empty() && output.setup() == SpeakerSetup::SURROUND_5_1 && mixer.isPlaying(id), "headphones pulled out: it goes on with the default");
    plugged = {speakers, headphones};
    tellAboutDevices(SDL_EVENT_AUDIO_DEVICE_ADDED);
    output.update(choice, SDL_GetTicksNS());
    expect(output.deviceName() == "Headphones", "and back when they are there again");

    plugged.clear();
    tellAboutDevices(SDL_EVENT_AUDIO_DEVICE_REMOVED);
    output.update(choice, SDL_GetTicksNS());
    expect(!output.isOpen(), "the last one is pulled out");
    plugged = {speakers};
    tellAboutDevices(SDL_EVENT_AUDIO_DEVICE_ADDED);
    output.update(choice, SDL_GetTicksNS());
    expect(output.isOpen(), "and a new one comes");

    for (const SpeakerSetup setup : {SpeakerSetup::STEREO, SpeakerSetup::HEADPHONES, SpeakerSetup::SURROUND_5_1, SpeakerSetup::SURROUND_7_1}) {
        choice.speakers = setup;
        output.update(choice, SDL_GetTicksNS());
        if (!output.isOpen() || output.setup() != setup || mixer.channels() != channelsOf(setup)) {
            expect(false, "every choice of speakers opens");
        }
    }
    // Often in a row, while sounds start on another thread.
    std::atomic<bool> goes_on = true;
    std::thread game([&] {
        while (goes_on) {
            mixer.setPitch(mixer.play(longTone(), {.volume = 20}), 3);
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
    });
    for (int i = 0; i < 40; i++) {
        choice.speakers = static_cast<SpeakerSetup>(i % SPEAKER_SETUP_COUNT);
        output.update(choice, SDL_GetTicksNS());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    goes_on = false;
    game.join();
    expect(output.isOpen(), "changes in a row don't disturb it");
}

}  // namespace

int main() {
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SDL_Init(SDL_INIT_EVENTS);
    testDevice();
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "there_is_no_such_driver");
    {
        Mixer mixer;
        SoundOutput output(mixer);
        const SoundId id = mixer.play(longTone());
        output.update({}, 1);
        for (int i = 1; i < 30; i++) {
            output.update({}, 1 + i * SDL_NS_PER_SECOND / 20);
        }
        expect(!output.isOpen() && !mixer.isPlaying(id), "no sound on this PC at all is fine too");
    }
    SDL_Quit();
    return finishTest("sound_output_test");
}
