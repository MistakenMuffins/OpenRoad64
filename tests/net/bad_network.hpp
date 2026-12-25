// Networks as they really are: slow, uneven, losing packets, with a narrow way out of the house.
#pragma once

#include <deque>
#include <functional>
#include <map>

#include "game/core/random.hpp"
#include "net/transport.hpp"

struct BadNetworkSettings {
    double delay_ms = 0;   // one way
    double jitter_ms = 0;  // up to this much more or less
    float loss = 0;        // 0 to 1
    float duplicate = 0;
    float reorder = 0;           // chance that a packet is held back another 50 ms
    double bytes_per_second = 0;  // 0: no limit. More than that waits in a line, as in a router
};

// Wraps a MemoryNetwork's transport and spoils what it sends. Put it on both ends for both
// directions. Everyone seems to be at a PC of his own: players in the same program are treated differently.
class BadNetwork : public Transport {
public:
    BadNetwork(std::unique_ptr<Transport> inner, BadNetworkSettings settings, std::uint32_t seed)
        : m_inner(std::move(inner)), m_settings(settings), m_random{seed} {}

    void send(Address to, std::span<const std::uint8_t> packet) override;
    bool receive(Address& from, Bytes& packet) override;
    void update(double now) override;
    Address address() const override { return outside(m_inner->address()); }

    // Pulling the plug: nothing gets in or out until it is switched back.
    void setCut(bool cut) { m_is_cut = cut; }
    // As if this packet had come from there.
    void inject(Address from, Bytes packet) { m_injected.emplace_back(from, std::move(packet)); }
    // Whoever sends from this port seems to be at that address, so that several can be behind one router.
    void setIp(std::uint16_t port, std::uint32_t ip) { m_ips[port] = ip; }
    // Changes packets as they arrive.
    void setTamper(std::function<void(Bytes&)> tamper) { m_tamper = std::move(tamper); }

private:
    struct Held {
        Address to;
        Bytes packet;
    };
    static Address outside(Address inside) { return {0x0A000000u + inside.port, inside.port}; }
    static Address inside(Address outside) { return {0, outside.port}; }
    void hold(Address to, std::span<const std::uint8_t> packet);

    std::unique_ptr<Transport> m_inner;
    BadNetworkSettings m_settings;
    Random m_random;
    std::multimap<double, Held> m_held;  // by the time when each is let go
    std::deque<std::pair<Address, Bytes>> m_injected;
    std::map<std::uint16_t, std::uint32_t> m_ips;
    std::function<void(Bytes&)> m_tamper;
    double m_now = 0;
    double m_line_free_at = 0;
    bool m_is_cut = false;
};
