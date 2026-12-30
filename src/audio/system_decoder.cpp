#include "audio/system_decoder.hpp"

#ifdef _WIN32

#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <format>

namespace {

using Microsoft::WRL::ComPtr;

// Media Foundation. Some editions of Windows come without it, so the program mustn't need it to start.
struct MediaFoundation {
    decltype(&MFStartup) startup = nullptr;
    decltype(&MFShutdown) shutdown = nullptr;
    decltype(&MFCreateMediaType) createMediaType = nullptr;
    decltype(&MFCreateSourceReaderFromURL) createReader = nullptr;

    MediaFoundation() {
        const HMODULE platform = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const HMODULE readers = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (platform != nullptr && readers != nullptr) {
            startup = reinterpret_cast<decltype(startup)>(reinterpret_cast<void*>(GetProcAddress(platform, "MFStartup")));
            shutdown = reinterpret_cast<decltype(shutdown)>(reinterpret_cast<void*>(GetProcAddress(platform, "MFShutdown")));
            createMediaType = reinterpret_cast<decltype(createMediaType)>(reinterpret_cast<void*>(GetProcAddress(platform, "MFCreateMediaType")));
            createReader = reinterpret_cast<decltype(createReader)>(reinterpret_cast<void*>(GetProcAddress(readers, "MFCreateSourceReaderFromURL")));
        }
    }
    bool isThere() const { return startup != nullptr && shutdown != nullptr && createMediaType != nullptr && createReader != nullptr; }
};

// While this thread uses it.
class InUse {
public:
    explicit InUse(const MediaFoundation& media) : m_media(media), m_has_com(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))), m_has_started(SUCCEEDED(media.startup(MF_VERSION, MFSTARTUP_LITE))) {}
    ~InUse() {
        if (m_has_started) {
            m_media.shutdown();
        }
        if (m_has_com) {
            CoUninitialize();
        }
    }
    InUse(const InUse&) = delete;
    InUse& operator=(const InUse&) = delete;
    bool isReady() const { return m_has_started; }

private:
    const MediaFoundation& m_media;
    bool m_has_com, m_has_started;
};

constexpr auto SOUND = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);

bool readShape(IMFSourceReader& reader, DecodedSound& sound) {
    ComPtr<IMFMediaType> type;
    UINT32 channels = 0, rate = 0;
    if (FAILED(reader.GetCurrentMediaType(SOUND, &type)) || FAILED(type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) ||
        FAILED(type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)) || channels == 0 || rate == 0) {
        return false;
    }
    sound.channels = static_cast<int>(channels);
    sound.rate = static_cast<int>(rate);
    return true;
}

HRESULT openSound(const MediaFoundation& media, const std::filesystem::path& path, ComPtr<IMFSourceReader>& reader) {
    HRESULT result = media.createReader(path.c_str(), nullptr, &reader);
    ComPtr<IMFMediaType> wanted;
    const auto then = [&result](HRESULT next) { result = FAILED(result) ? result : next; };
    if (SUCCEEDED(result)) {
        then(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE));
        then(reader->SetStreamSelection(SOUND, TRUE));
        then(media.createMediaType(&wanted));
    }
    if (SUCCEEDED(result)) {
        then(wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
        then(wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM));
        then(wanted->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
        then(reader->SetCurrentMediaType(SOUND, nullptr, wanted.Get()));
    }
    return result;
}

}  // namespace

std::optional<DecodedSound> readWithSystem(const std::filesystem::path& path, double most_seconds, std::string& problem, const std::atomic<bool>* stop) {
    static const MediaFoundation s_media;
    if (!s_media.isThere()) {
        problem = "this Windows has no Media Foundation, so only .ogg and .wav work";
        return std::nullopt;
    }
    const InUse in_use(s_media);
    if (!in_use.isReady()) {
        problem = "Media Foundation doesn't start";
        return std::nullopt;
    }
    ComPtr<IMFSourceReader> reader;
    DecodedSound sound;
    if (const HRESULT result = openSound(s_media, path, reader); FAILED(result) || !readShape(*reader.Get(), sound)) {
        problem = std::format("Windows can't read it ({:08x})", static_cast<unsigned long>(result));
        return std::nullopt;
    }
    while (stop == nullptr || !*stop) {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(SOUND, 0, nullptr, &flags, nullptr, &sample)) || (flags & MF_SOURCE_READERF_ERROR) != 0) {
            break;  // a damaged end: what came before it is still a song
        }
        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0) {
            const int channels = sound.channels, rate = sound.rate;
            if (!readShape(*reader.Get(), sound) || (!sound.samples.empty() && (channels != sound.channels || rate != sound.rate))) {
                problem = "it changes its shape on the way";
                return std::nullopt;
            }
        }
        ComPtr<IMFMediaBuffer> buffer;
        BYTE* data = nullptr;
        DWORD size = 0;
        if (sample != nullptr && SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer)) && SUCCEEDED(buffer->Lock(&data, nullptr, &size))) {
            const auto* const samples = reinterpret_cast<const std::int16_t*>(data);
            sound.samples.insert(sound.samples.end(), samples, samples + size / sizeof(std::int16_t));
            buffer->Unlock();
        }
        if (static_cast<double>(sound.samples.size()) > most_seconds * sound.rate * sound.channels) {
            problem = "it lasts too long";
            return std::nullopt;
        }
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) {
            break;
        }
    }
    if (sound.samples.empty() || (stop != nullptr && *stop)) {
        problem = "there is nothing in it";
        return std::nullopt;
    }
    return sound;
}

#else

std::optional<DecodedSound> readWithSystem(const std::filesystem::path&, double, std::string& problem, const std::atomic<bool>*) {
    problem = "only .ogg and .wav work on this system";
    return std::nullopt;
}

#endif
