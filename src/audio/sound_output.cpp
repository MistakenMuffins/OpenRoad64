#include "sound_output.hpp"

#include <algorithm>

#include "debug/log.hpp"

namespace {

constexpr Uint64 TRY_AGAIN_NS = 3 * SDL_NS_PER_SECOND;

int channelsOfDevice(SDL_AudioDeviceID device) {
    SDL_AudioSpec own = {};
    return SDL_GetAudioDeviceFormat(device, &own, nullptr) ? own.channels : 0;
}

}  // namespace

std::vector<OutputDevice> outputDevices() {
    std::vector<OutputDevice> devices;
    int count = 0;
    SDL_AudioDeviceID* const ids = SDL_GetAudioPlaybackDevices(&count);
    if (count > 0) {
        devices.push_back({SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, "", channelsOfDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK)});
    }
    for (int i = 0; i < count; i++) {
        if (const char* const name = SDL_GetAudioDeviceName(ids[i])) {
            devices.push_back({ids[i], name, channelsOfDevice(ids[i])});
        }
    }
    SDL_free(ids);
    return devices;
}

SoundOutput::SoundOutput(Mixer& mixer, std::function<std::vector<OutputDevice>()> list_devices)
    : m_mixer(mixer), m_list_devices(std::move(list_devices)), m_has_audio(SDL_InitSubSystem(SDL_INIT_AUDIO)) {
    if (!m_has_audio) {
        LOG_WARNING("sound", "there is no sound on this PC: {}", SDL_GetError());
    }
    SDL_AddEventWatch(onEvent, this);
}

SoundOutput::~SoundOutput() {
    SDL_RemoveEventWatch(onEvent, this);
    close();
    if (m_has_audio) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
}

bool SDLCALL SoundOutput::onEvent(void* output, SDL_Event* event) {
    if (event->type == SDL_EVENT_AUDIO_DEVICE_ADDED || event->type == SDL_EVENT_AUDIO_DEVICE_REMOVED || event->type == SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED) {
        static_cast<SoundOutput*>(output)->m_devices_changed = true;
    }
    return true;
}

void SDLCALL SoundOutput::giveSamples(void* output, SDL_AudioStream* stream, int wanted_bytes, int) {
    auto& self = *static_cast<SoundOutput*>(output);
    const int channels = channelsOf(self.m_setup);
    const int frames = (wanted_bytes / static_cast<int>(sizeof(float)) + channels - 1) / channels;
    if (frames <= 0) {
        return;
    }
    self.m_samples.resize(static_cast<std::size_t>(frames) * channels);
    self.m_mixer.render(self.m_samples.data(), frames);
    SDL_PutAudioStreamData(stream, self.m_samples.data(), static_cast<int>(self.m_samples.size() * sizeof(float)));
}

void SoundOutput::open(const OutputDevice& device) {
    m_device = device;
    m_setup = knownSetup(m_choice.speakers, device.channels);
    m_mixer.setSpeakers(m_setup);
    const SDL_AudioSpec ours = {SDL_AUDIO_F32, channelsOf(m_setup), Mixer::RATE};
    m_stream = SDL_OpenAudioDeviceStream(device.id, &ours, giveSamples, this);
    if (m_stream == nullptr || !SDL_ResumeAudioStreamDevice(m_stream)) {
        if (!m_has_warned) {
            LOG_WARNING("sound", "no device to play sounds on: {}", SDL_GetError());
        }
        m_has_warned = true;
        close();
        return;
    }
    m_has_warned = false;
    LOG_INFO("sound", "plays {} channels on a device with {}", ours.channels, device.channels);
}

void SoundOutput::close() {
    SDL_DestroyAudioStream(m_stream);  // waits until the device's thread is out of giveSamples()
    m_stream = nullptr;
}

void SoundOutput::update(const OutputChoice& choice, Uint64 now_ns) {
    const Uint64 passed_ns = m_last_ns == 0 ? 0 : now_ns - m_last_ns;
    m_last_ns = now_ns;
    const bool devices_changed = m_devices_changed.exchange(false);
    if (choice != m_choice) {
        close();  // while it is open, a device can have the channels that we wanted instead of its own
        m_next_try_ns = 0;
        m_choice = choice;
    }
    if (m_has_audio && (devices_changed || (m_stream == nullptr && now_ns >= m_next_try_ns))) {
        const std::vector<OutputDevice> devices = m_list_devices();
        // The default one, if there is none of that name: headphones that were pulled out.
        const auto named = std::ranges::find(devices, m_choice.device, &OutputDevice::name);
        const auto wanted = named != devices.end() ? named : devices.begin();
        // Where the default is, SDL itself takes care of: it goes on with another one.
        if (m_stream != nullptr && (devices.empty() || wanted->id != m_device.id || knownSetup(m_choice.speakers, wanted->channels) != m_setup)) {
            close();
        }
        if (m_stream == nullptr && !devices.empty()) {
            open(*wanted);
        }
        m_next_try_ns = now_ns + TRY_AGAIN_NS;
    }
    if (m_stream == nullptr) {
        m_mixer.skip(static_cast<int>(std::min<Uint64>(passed_ns, SDL_NS_PER_SECOND) * Mixer::RATE / SDL_NS_PER_SECOND));
    }
}
