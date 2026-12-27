#include "net/transport.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>

#include <charconv>
#include <deque>
#include <map>
#include <mutex>

namespace {

constexpr int SOCKET_BUFFER_BYTES = 4 * 1024 * 1024;
constexpr int LARGEST_DATAGRAM = 65536;
constexpr std::size_t MAX_WAITING_PACKETS = 4096;             // for one player inside this program
constexpr DWORD REPORT_RESETS = _WSAIOW(IOC_VENDOR, 12);  // SIO_UDP_CONNRESET, not in every SDK header

struct WindowsSockets {
    WindowsSockets() {
        WSADATA data;
        started = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }
    ~WindowsSockets() {
        if (started) {
            WSACleanup();
        }
    }
    bool started = false;
};

sockaddr_in toSocketAddress(Address address) {
    sockaddr_in result{};
    result.sin_family = AF_INET;
    result.sin_addr.s_addr = htonl(address.ip);
    result.sin_port = htons(address.port);
    return result;
}

Address fromSocketAddress(const sockaddr_in& address) {
    return {ntohl(address.sin_addr.s_addr), ntohs(address.sin_port)};
}

class UdpTransport : public Transport {
public:
    explicit UdpTransport(SOCKET socket) : m_socket(socket), m_buffer(LARGEST_DATAGRAM) {}
    ~UdpTransport() override { closesocket(m_socket); }

    void send(Address to, std::span<const std::uint8_t> packet) override {
        const sockaddr_in target = toSocketAddress(to);
        sendto(m_socket, reinterpret_cast<const char*>(packet.data()), static_cast<int>(packet.size()), 0,
               reinterpret_cast<const sockaddr*>(&target), sizeof(target));
    }

    bool receive(Address& from, Bytes& packet) override {
        sockaddr_in sender{};
        int sender_size = sizeof(sender);
        const int size = recvfrom(m_socket, reinterpret_cast<char*>(m_buffer.data()), LARGEST_DATAGRAM, 0,
                                  reinterpret_cast<sockaddr*>(&sender), &sender_size);
        if (size < 0) {
            return false;
        }
        from = fromSocketAddress(sender);
        packet.assign(m_buffer.begin(), m_buffer.begin() + size);
        return true;
    }

    Address address() const override {
        sockaddr_in own{};
        int size = sizeof(own);
        getsockname(m_socket, reinterpret_cast<sockaddr*>(&own), &size);
        return fromSocketAddress(own);
    }

private:
    SOCKET m_socket;
    Bytes m_buffer;
};

}  // namespace

std::unique_ptr<Transport> openUdp(std::uint16_t port, bool open_to_network) {
    static WindowsSockets s_sockets;
    if (!s_sockets.started) {
        return nullptr;
    }
    const SOCKET handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (handle == INVALID_SOCKET) {
        return nullptr;
    }
    u_long non_blocking = 1;
    ioctlsocket(handle, FIONBIO, &non_blocking);
    // Otherwise one player's closed program makes our next receive fail.
    BOOL report_resets = FALSE;
    DWORD unused = 0;
    WSAIoctl(handle, REPORT_RESETS, &report_resets, sizeof(report_resets), nullptr, 0, &unused, nullptr, nullptr);
    const BOOL may_broadcast = TRUE;  // for GameSearch
    setsockopt(handle, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&may_broadcast), sizeof(may_broadcast));
    const int buffer = SOCKET_BUFFER_BYTES;
    setsockopt(handle, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&buffer), sizeof(buffer));
    setsockopt(handle, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&buffer), sizeof(buffer));

    const sockaddr_in own = toSocketAddress({open_to_network ? INADDR_ANY : INADDR_LOOPBACK, port});
    if (bind(handle, reinterpret_cast<const sockaddr*>(&own), sizeof(own)) != 0) {
        closesocket(handle);
        return nullptr;
    }
    return std::make_unique<UdpTransport>(handle);
}

std::optional<Address> parseAddress(const std::string& text, std::uint16_t default_port) {
    Address result{0, default_port};
    const std::size_t colon = text.find(':');
    if (colon != std::string::npos) {
        const char* end = text.data() + text.size();
        const auto [last, error] = std::from_chars(text.data() + colon + 1, end, result.port);
        if (error != std::errc() || last != end || result.port == 0) {
            return std::nullopt;
        }
    }
    in_addr ip{};
    if (inet_pton(AF_INET, text.substr(0, colon).c_str(), &ip) != 1) {
        return std::nullopt;
    }
    result.ip = ntohl(ip.s_addr);
    return result;
}

std::string addressText(Address address) {
    if (address.ip == 0) {
        return std::format("this program:{}", address.port);
    }
    return std::format("{}.{}.{}.{}:{}", address.ip >> 24, address.ip >> 16 & 255, address.ip >> 8 & 255,
                       address.ip & 255, address.port);
}

std::vector<Address> ownAddresses() {
    std::vector<Address> addresses;
    char name[256] = {};
    addrinfo wanted{};
    wanted.ai_family = AF_INET;
    addrinfo* found = nullptr;
    if (gethostname(name, sizeof(name)) != 0 || getaddrinfo(name, nullptr, &wanted, &found) != 0) {
        return addresses;
    }
    for (const addrinfo* entry = found; entry != nullptr; entry = entry->ai_next) {
        addresses.push_back({fromSocketAddress(*reinterpret_cast<const sockaddr_in*>(entry->ai_addr)).ip, 0});
    }
    freeaddrinfo(found);
    return addresses;
}

std::vector<Address> broadcastAddresses() {
    std::vector<Address> addresses;
    const SOCKET handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (handle == INVALID_SOCKET) {
        return addresses;
    }
    std::vector<INTERFACE_INFO> networks(64);
    DWORD size = 0;
    if (WSAIoctl(handle, SIO_GET_INTERFACE_LIST, nullptr, 0, networks.data(), static_cast<DWORD>(networks.size() * sizeof(INTERFACE_INFO)), &size, nullptr, nullptr) == 0) {
        networks.resize(size / sizeof(INTERFACE_INFO));
        for (const INTERFACE_INFO& network : networks) {
            if ((network.iiFlags & IFF_UP) != 0 && (network.iiFlags & IFF_BROADCAST) != 0) {
                const std::uint32_t mask = ntohl(network.iiNetmask.AddressIn.sin_addr.s_addr);
                addresses.push_back({fromSocketAddress(network.iiAddress.AddressIn).ip | ~mask, 0});
            }
        }
    }
    closesocket(handle);
    return addresses;
}

bool isNearby(Address address) {
    const std::uint32_t first = address.ip >> 24, two = address.ip >> 16;
    return address.ip == 0 || first == 127 || first == 10 || (two >> 4) == 0xAC1 || two == 0xC0A8 || two == 0xA9FE;
}

struct MemoryNetwork::Queues {
    struct Waiting {
        Address from;
        Bytes packet;
    };
    std::mutex mutex;
    std::map<std::uint16_t, std::deque<Waiting>> by_port;
    std::uint16_t next_port = 1;
};

namespace {

class MemoryTransport : public Transport {
public:
    MemoryTransport(std::shared_ptr<MemoryNetwork::Queues> queues, std::uint16_t port)
        : m_queues(std::move(queues)), m_port(port) {}
    ~MemoryTransport() override {
        const std::lock_guard lock(m_queues->mutex);
        m_queues->by_port.erase(m_port);
    }

    void send(Address to, std::span<const std::uint8_t> packet) override {
        const std::lock_guard lock(m_queues->mutex);
        const auto queue = m_queues->by_port.find(to.port);
        // Full if the receiver has stopped reading, such as a program whose window is being dragged.
        if (queue != m_queues->by_port.end() && queue->second.size() < MAX_WAITING_PACKETS) {
            queue->second.push_back({address(), Bytes(packet.begin(), packet.end())});
        }
    }

    bool receive(Address& from, Bytes& packet) override {
        const std::lock_guard lock(m_queues->mutex);
        auto& queue = m_queues->by_port[m_port];
        if (queue.empty()) {
            return false;
        }
        from = queue.front().from;
        packet = std::move(queue.front().packet);
        queue.pop_front();
        return true;
    }

    Address address() const override { return {0, m_port}; }

private:
    std::shared_ptr<MemoryNetwork::Queues> m_queues;
    std::uint16_t m_port;
};

}  // namespace

MemoryNetwork::MemoryNetwork() : m_queues(std::make_shared<Queues>()) {}

std::unique_ptr<Transport> MemoryNetwork::open() {
    const std::lock_guard lock(m_queues->mutex);
    const std::uint16_t port = m_queues->next_port++;
    m_queues->by_port[port];
    return std::make_unique<MemoryTransport>(m_queues, port);
}
