// One connection between a host and a client.
//
// Every packet: PACKET_MARK u32, PacketKind u8, then by kind
//   HELLO      protocol u16, client's salt u64, session u64 (0 at first), rejoin key u64, players u8
//   CHALLENGE  client's salt u64, session u64
//   REFUSED    client's salt u64, RefusedReason u8
//   BYE        session u64, ByeReason u8
//   DATA       session u64, what has arrived, reliable messages, then one body: input or steps
//   FIND       protocol u16, number u64, then nothing up to FIND_BYTES: see game_search.hpp
//   GAME       protocol u16, the FIND's number u64, the game's own number u64, the host's name, players var, GameFlags u8, track
//
// Bodies are never sent again: whoever sends them repeats what the other side may lack. Everything else that must
// arrive is a reliable message, sent again until the other side has it, and handed over in order.
#pragma once

#include <deque>
#include <map>

#include "net/transport.hpp"

constexpr std::uint32_t PACKET_MARK = 0x34365252;  // "RR64"
constexpr std::uint16_t PROTOCOL_VERSION = 36;
constexpr std::size_t MAX_PACKET = 1200;       // fits every normal network without being split on the way
constexpr std::size_t PACKET_OVERHEAD = 28;    // IP and UDP headers, counted in TrafficCount
constexpr std::size_t MAX_PIECE = 1024;        // of a reliable message in one packet
constexpr std::size_t MAX_MESSAGE = 1024 * 1024 + 256;  // a reliable message; longer ones could fill our memory
constexpr std::size_t MAX_CLIENT_MESSAGE = 16 * 1024;   // the same for one from a client
constexpr double TIMEOUT_SECONDS = 5;

enum class PacketKind : std::uint8_t { HELLO, CHALLENGE, REFUSED, BYE, DATA, FIND, GAME };
enum class RefusedReason : std::uint8_t { OTHER_VERSION, FULL, REMOVED };
enum class ByeReason : std::uint8_t {
    LEFT,
    DROPPED,  // the other side stopped answering
    OTHER_CONTENT,  // its bikes or tracks are others
    REMOVED,  // by the player who hosts
};
enum class BodyKind : std::uint8_t { NOTHING, INPUT, STEPS };

struct TrafficCount {
    std::uint64_t packets = 0;
    std::uint64_t bytes = 0;         // with PACKET_OVERHEAD
    std::uint64_t resent_bytes = 0;  // of those, reliable messages that went out again
};

// Nobody can guess it: for sessions, keys and questions. The race has its own random numbers, World::random.
std::uint64_t randomU64();

ByteWriter beginPacket(PacketKind kind);
// False if it isn't one of our packets.
bool readPacketStart(ByteReader& reader, PacketKind& kind);

class Link {
public:
    // Longer messages than that aren't taken.
    Link(Transport& transport, Address address, std::uint64_t session, std::size_t longest_message = MAX_MESSAGE)
        : m_transport(&transport), m_address(address), m_session(session), m_longest_message(longest_message) {}

    // At most MAX_MESSAGE bytes.
    void sendReliable(const ByteWriter& message);
    void sendBody(const ByteWriter& body, double now);
    // Sends reliable messages that are new or overdue, and says what has arrived.
    void flush(double now);
    void sendBye(ByeReason reason);

    // Reads a DATA packet after its session. Adds the messages that are now in order; `body` points
    // into the packet. False if the packet is damaged.
    bool receive(ByteReader& reader, double now, std::vector<Bytes>& messages, std::span<const std::uint8_t>& body);

    Address address() const { return m_address; }
    std::uint64_t session() const { return m_session; }
    // Pieces of messages that haven't arrived yet, as far as we know.
    std::size_t backlog() const { return m_outgoing.size(); }
    // The client also measures with every input that the host confirms.
    void noteRoundTrip(double seconds);
    double roundTrip() const { return m_round_trip; }
    const TrafficCount& sent() const { return m_sent; }

private:
    struct Outgoing {
        std::uint32_t number;
        bool has_more;  // the message goes on in the next piece
        Bytes bytes;
        double sent_at = -1;
        int times_sent = 0;
        bool has_arrived = false;
    };
    struct Incoming {
        bool has_more;
        Bytes bytes;
    };
    ByteWriter beginData() const;
    void sendPacket(const ByteWriter& packet, double now);
    void readArrived(std::uint32_t next_wanted, std::uint32_t later, double now);

    Transport* m_transport;
    Address m_address;
    std::uint64_t m_session;
    std::size_t m_longest_message;
    std::deque<Outgoing> m_outgoing;
    std::uint32_t m_next_number = 0;
    std::uint32_t m_next_wanted = 0;
    std::map<std::uint32_t, Incoming> m_early;  // arrived before one that they must follow
    Bytes m_joined;                             // the pieces so far of a long message
    bool m_owes_answer = false;
    double m_last_sent = -1;
    double m_round_trip = 0.2;  // a guess until the first answer
    bool m_is_measured = false;
    double m_slowed_at = -1;  // when m_round_trip last grew without being measured
    TrafficCount m_sent;
};
