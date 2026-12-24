// Runs a Host on a thread of its own, so that a slow or dragged window can't stall the race for the
// others. The rest of the program never touches the Host: it sends commands and reads a status. The
// players at this PC take part through a Client, like everyone else.
//
//     HostThread host(openUdp(7777, true), settings);
//     host.run([](Host& h) { h.world().sky.weather = Weather::RAIN; });
#pragma once

#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "net/host.hpp"

enum class HostState : std::uint8_t { STARTING, RUNNING, ENDED };

struct HostStatus {
    HostState state = HostState::STARTING;
    EndReason end_reason;  // once it is ENDED
    std::uint32_t step = 0;
    std::uint32_t late_updates = 0;  // how often the host itself came more than 3 steps late
    std::vector<ConnectedPlayer> players;
};

class HostThread {
public:
    using Command = std::function<void(Host&)>;

    // Returns at once; loading the mods happens on the thread. Clients may connect right away.
    HostThread(std::unique_ptr<Transport> transport, HostSettings settings);
    // Ends the race for everyone.
    ~HostThread();
    HostThread(const HostThread&) = delete;
    HostThread& operator=(const HostThread&) = delete;

    // Runs it on the host's thread between two steps, in the order given. It must not touch anything
    // that this thread uses. To get something back, copy it out with a mutex or a std::promise.
    // Nothing happens if the host has ended.
    void run(Command command);
    // A copy, a tenth of a second old at most. Never waits for the host's work.
    HostStatus status() const;
    Address address() const { return m_address; }

private:
    void work(std::unique_ptr<Transport> transport, HostSettings settings);
    void publish(const Host& host, std::uint32_t late_updates);

    Address m_address;
    mutable std::mutex m_mutex;  // for all of these
    std::vector<Command> m_commands;
    HostStatus m_status;
    bool m_is_stopping = false;
    std::thread m_thread;  // last, so that it starts when the rest is there
};
