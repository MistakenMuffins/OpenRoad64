#include "discord/local_pipe.hpp"

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace {

constexpr DWORD LONGEST_WAIT_MS = 1000;

class WindowsPipe : public LocalPipe {
public:
    WindowsPipe(HANDLE pipe, HANDLE done) : m_pipe(pipe), m_done(done) {}
    ~WindowsPipe() override {
        CloseHandle(m_pipe);
        CloseHandle(m_done);
    }
    WindowsPipe(const WindowsPipe&) = delete;
    WindowsPipe& operator=(const WindowsPipe&) = delete;

    bool write(std::string_view bytes) override {
        OVERLAPPED work = newWork();
        const BOOL is_done = WriteFile(m_pipe, bytes.data(), static_cast<DWORD>(bytes.size()), nullptr, &work);
        return finish(work, is_done) == bytes.size();
    }

    bool readWhatIsThere(std::string& bytes) override {
        DWORD size = 0;
        if (!PeekNamedPipe(m_pipe, nullptr, 0, nullptr, &size, nullptr)) {
            return false;
        }
        if (size == 0) {
            return true;
        }
        std::string part(size, '\0');
        OVERLAPPED work = newWork();
        const BOOL is_done = ReadFile(m_pipe, part.data(), size, nullptr, &work);
        part.resize(finish(work, is_done));
        bytes += part;
        return !part.empty();
    }

private:
    OVERLAPPED newWork() const {
        OVERLAPPED work{};
        work.hEvent = m_done;
        return work;
    }

    // How many bytes it was in the end. Windows uses `work` until then, so this never leaves before.
    DWORD finish(OVERLAPPED& work, BOOL is_done) {
        if (!is_done && GetLastError() != ERROR_IO_PENDING) {
            return 0;
        }
        if (WaitForSingleObject(m_done, LONGEST_WAIT_MS) != WAIT_OBJECT_0) {
            CancelIoEx(m_pipe, &work);
        }
        DWORD size = 0;
        return GetOverlappedResult(m_pipe, &work, &size, TRUE) ? size : 0;
    }

    HANDLE m_pipe;
    HANDLE m_done;  // an event
};

}  // namespace

std::unique_ptr<LocalPipe> LocalPipe::open(const std::string& name) {
    // Whoever has made the pipe may learn who we are, but not act in our name.
    constexpr DWORD FLAGS = FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION;
    const HANDLE pipe = CreateFileA(("\\\\.\\pipe\\" + name).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FLAGS, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        return nullptr;
    }
    const HANDLE done = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    if (done == nullptr) {
        CloseHandle(pipe);
        return nullptr;
    }
    return std::make_unique<WindowsPipe>(pipe, done);
}

#else

std::unique_ptr<LocalPipe> LocalPipe::open(const std::string&) { return nullptr; }

#endif
