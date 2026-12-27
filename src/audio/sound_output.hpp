// Sends what the mixer makes to the PC's speakers. The device can come and go while it plays: when the headphones are pulled
// out it goes on with the system's default, and back to them when they return. Without any device there is just nothing to
// hear, and time goes by in the mixer all the same.
#pragma once

#include <SDL3/SDL.h>

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "audio/mixer.hpp"

struct OutputChoice {
    std::string device;  // its name; empty: the system's default
    SpeakerSetup speakers = SpeakerSetup::AUTO;
    bool operator==(const OutputChoice&) const = default;
};

struct OutputDevice {
    SDL_AudioDeviceID id = 0;
    std::string name;
    int channels = 0;
};
// The system's default first, without a name, then every one by its name. Empty: there is none. Needs SDL's audio.
std::vector<OutputDevice> outputDevices();

class SoundOutput {
public:
    // The mixer has to stay. Tests give a list of their own, to pull plugs that aren't there.
    explicit SoundOutput(Mixer& mixer, std::function<std::vector<OutputDevice>()> list_devices = outputDevices);
    ~SoundOutput();
    SoundOutput(const SoundOutput&) = delete;
    SoundOutput& operator=(const SoundOutput&) = delete;

    // Often, from the main thread. Opens the device, and opens it anew after a change.
    void update(const OutputChoice& choice, Uint64 now_ns);

    bool isOpen() const { return m_stream != nullptr; }
    // Of what is open.
    const std::string& deviceName() const { return m_device.name; }
    SpeakerSetup setup() const { return m_setup; }

private:
    void open(const OutputDevice& device);
    void close();
    static bool SDLCALL onEvent(void* output, SDL_Event* event);
    static void SDLCALL giveSamples(void* output, SDL_AudioStream* stream, int wanted_bytes, int total_bytes);

    Mixer& m_mixer;
    std::function<std::vector<OutputDevice>()> m_list_devices;
    SDL_AudioStream* m_stream = nullptr;
    OutputDevice m_device;
    OutputChoice m_choice;
    SpeakerSetup m_setup = SpeakerSetup::STEREO;
    std::vector<float> m_samples;               // of the device's thread
    std::atomic<bool> m_devices_changed = false;  // SDL may tell it from any thread
    bool m_has_audio = false;
    bool m_has_warned = false;
    Uint64 m_last_ns = 0;
    Uint64 m_next_try_ns = 0;
};
