#include "net/host_thread.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <chrono>

#include "game/stand_in_ride.hpp"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace {

constexpr double UPDATE_SECONDS = 0.002;
constexpr double STATUS_SECONDS = 0.1;

double secondsNow() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Windows' ordinary waits last up to 16 ms, a whole step, which would make the race stutter.
class ShortWait {
public:
    ShortWait()
        : m_timer(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {}
    ~ShortWait() {
        if (m_timer != nullptr) {
            CloseHandle(m_timer);
        }
    }
    ShortWait(const ShortWait&) = delete;
    ShortWait& operator=(const ShortWait&) = delete;

    void wait(double seconds) {
        LARGE_INTEGER due;
        due.QuadPart = -static_cast<LONGLONG>(seconds * 1e7);  // negative: from now, in 100 ns
        if (m_timer != nullptr && SetWaitableTimer(m_timer, &due, 0, nullptr, nullptr, FALSE)) {
            WaitForSingleObject(m_timer, INFINITE);
        } else {
            Sleep(1);  // before Windows 10 1803
        }
    }

private:
    HANDLE m_timer;
};

}  // namespace

HostThread::HostThread(std::unique_ptr<Transport> transport, HostSettings settings)
    : m_address(transport->address()),
      m_thread([this, moved_transport = std::move(transport), moved_settings = std::move(settings)]() mutable {
          work(std::move(moved_transport), std::move(moved_settings));
      }) {}

HostThread::~HostThread() {
    {
        const std::lock_guard lock(m_mutex);
        m_is_stopping = true;
    }
    m_thread.join();
}

void HostThread::run(Command command) {
    const std::lock_guard lock(m_mutex);
    if (m_status.state != HostState::ENDED) {
        m_commands.push_back(std::move(command));
    }
}

HostStatus HostThread::status() const {
    const std::lock_guard lock(m_mutex);
    return m_status;
}

void HostThread::publish(const Host& host, std::uint32_t late_updates) {
    HostStatus status{HostState::RUNNING, {}, host.step(), late_updates, host.players()};
    const std::lock_guard lock(m_mutex);
    m_status = std::move(status);
}

void HostThread::work(std::unique_ptr<Transport> transport, HostSettings settings) {
    nameThisThread("host");
    EndReason why;
    const std::unique_ptr<Host> host = Host::start(std::move(transport), std::move(settings), why);
    if (!host) {
        const std::lock_guard lock(m_mutex);
        m_status.state = HostState::ENDED;
        m_status.end_reason = why;
        m_commands.clear();
        return;
    }

    ShortWait pause;
    double last_update = secondsNow();
    double last_status = -1;
    std::uint32_t late_updates = 0;
    std::vector<Command> commands;
    while (true) {
        {
            const std::lock_guard lock(m_mutex);
            if (m_is_stopping) {
                m_status.state = HostState::ENDED;
                m_status.end_reason = {END_HOST_STOPPED, {}};
                break;
            }
            commands.swap(m_commands);
        }
        for (const Command& command : commands) {
            command(*host);
        }
        commands.clear();
        const double now = secondsNow();
        late_updates += now - last_update > 3.0 * STEP_SECONDS;
        last_update = now;
        host->update(now);
        if (now - last_status >= STATUS_SECONDS) {
            publish(*host, late_updates);
            last_status = now;
        }
        pause.wait(UPDATE_SECONDS);
    }
}
