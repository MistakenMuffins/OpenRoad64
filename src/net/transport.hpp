// Sending and receiving packets. Everything else in this folder only knows Transport, so the
// Windows sockets can give way to a library, for example one that reaches players behind routers.
#pragma once

#include <compare>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "net/bytes.hpp"

struct Address {
    std::uint32_t ip = 0;  // IPv4: 127.0.0.1 is 0x7F000001. 0 for players inside this program
    std::uint16_t port = 0;
    auto operator<=>(const Address&) const = default;
};

// "192.168.1.5" or "192.168.1.5:7777".
std::optional<Address> parseAddress(const std::string& text, std::uint16_t default_port);
std::string addressText(Address address);
// Of this PC in its own networks, for friends to type. Asks only Windows, nobody outside.
std::vector<Address> ownAddresses();
// What reaches every PC in one of this PC's own networks, for each of them. Without a port.
std::vector<Address> broadcastAddresses();
// Whether it can only be a PC nearby: this one, or one behind the same router.
bool isNearby(Address address);

class Transport {
public:
    virtual ~Transport() = default;
    // A packet that can't be sent is simply lost, as on the way.
    virtual void send(Address to, std::span<const std::uint8_t> packet) = 0;
    // False when nothing is waiting.
    virtual bool receive(Address& from, Bytes& packet) = 0;
    virtual void update(double /*now*/) {}
    virtual Address address() const = 0;
};

// Null if the port can't be opened; port 0 takes any free one. Only this PC can reach it unless
// open_to_network is set, so Windows' firewall doesn't ask the player anything until then.
std::unique_ptr<Transport> openUdp(std::uint16_t port, bool open_to_network);

// For players in the same program as the host: no sockets, so nothing for a firewall to see. Host
// and clients may be on different threads, and may outlive the MemoryNetwork.
class MemoryNetwork {
public:
    MemoryNetwork();
    std::unique_ptr<Transport> open();

    struct Queues;

private:
    std::shared_ptr<Queues> m_queues;
};
