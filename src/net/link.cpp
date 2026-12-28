#include "net/link.hpp"

#include <algorithm>
#include <random>

namespace {

constexpr std::uint32_t SEND_WINDOW = 128;  // pieces under way at once
constexpr std::uint32_t RECEIVE_WINDOW = 256;
constexpr std::uint16_t MORE_FOLLOWS = 0x8000;  // in a piece's size
constexpr std::size_t PIECE_START = 6;          // its number and size
constexpr int MAX_PACKETS_PER_FLUSH = 8;
constexpr double MAX_ROUND_TRIP = 2;
constexpr double KEEP_ALIVE_SECONDS = 0.25;

}  // namespace

std::uint64_t randomU64() {
    std::random_device device;
    return static_cast<std::uint64_t>(device()) << 32 | device();
}

ByteWriter beginPacket(PacketKind kind) {
    ByteWriter packet;
    packet.writeU32(PACKET_MARK);
    packet.writeU8(static_cast<std::uint8_t>(kind));
    return packet;
}

bool readPacketStart(ByteReader& reader, PacketKind& kind) {
    const std::uint32_t mark = reader.readU32();
    kind = static_cast<PacketKind>(reader.readU8());
    return reader.isOk() && mark == PACKET_MARK && kind <= PacketKind::GAME;
}

ByteWriter Link::beginData() const {
    ByteWriter packet = beginPacket(PacketKind::DATA);
    packet.writeU64(m_session);
    packet.writeU32(m_next_wanted);
    std::uint32_t later = 0;  // one bit for each of the 32 after the wanted one
    for (const auto& [number, piece] : m_early) {
        const std::uint32_t distance = number - m_next_wanted - 1;
        if (distance < 32) {
            later |= 1u << distance;
        }
    }
    packet.writeVar(later);
    return packet;
}

void Link::sendPacket(const ByteWriter& packet, double now) {
    CHECK(packet.size() <= MAX_PACKET, "packet too large", packet.size());
    m_transport->send(m_address, packet.bytes());
    m_sent.packets++;
    m_sent.bytes += packet.size() + PACKET_OVERHEAD;
    m_last_sent = now;
    m_owes_answer = false;
}

void Link::sendReliable(const ByteWriter& message) {
    CHECK(message.size() <= MAX_MESSAGE, "message too long", message.size());
    std::span<const std::uint8_t> left = message.bytes();
    do {
        const auto piece = left.first(std::min(left.size(), MAX_PIECE));
        left = left.subspan(piece.size());
        m_outgoing.push_back({m_next_number++, !left.empty(), Bytes(piece.begin(), piece.end())});
    } while (!left.empty());
}

void Link::sendBody(const ByteWriter& body, double now) {
    ByteWriter packet = beginData();
    packet.writeU8(0);
    packet.writeBytes(body.bytes());
    sendPacket(packet, now);
}

void Link::flush(double now) {
    const double resend_after = 0.03 + m_round_trip * 1.25;
    std::vector<Outgoing*> due;
    bool is_resending = false;
    for (std::size_t i = 0; i < m_outgoing.size() && i < SEND_WINDOW; i++) {
        Outgoing& piece = m_outgoing[i];
        if (!piece.has_arrived && (piece.times_sent == 0 || now - piece.sent_at >= resend_after)) {
            due.push_back(&piece);
            is_resending |= piece.times_sent > 0;
        }
    }
    if (is_resending && now - m_slowed_at >= m_round_trip) {
        // Perhaps not lost, only slower than we think. Without this, everything on a slow
        // connection would be sent twice, and its real time never measured. Only once in a round trip:
        // where packets get lost all the time, we would soon wait for seconds before we send again.
        m_round_trip = std::min(m_round_trip * 1.25, MAX_ROUND_TRIP);
        m_slowed_at = now;
    }
    std::size_t next = 0;
    for (int i = 0; i < MAX_PACKETS_PER_FLUSH && next < due.size(); i++) {
        ByteWriter packet = beginData();
        ByteWriter pieces;
        std::uint8_t count = 0;
        while (next < due.size() && count < UINT8_MAX &&
               packet.size() + 1 + pieces.size() + PIECE_START + due[next]->bytes.size() <= MAX_PACKET) {
            Outgoing& piece = *due[next++];
            pieces.writeU32(piece.number);
            pieces.writeU16(static_cast<std::uint16_t>(piece.bytes.size() | (piece.has_more ? MORE_FOLLOWS : 0)));
            pieces.writeBytes(piece.bytes);
            m_sent.resent_bytes += piece.times_sent > 0 ? PIECE_START + piece.bytes.size() : 0;
            piece.sent_at = now;
            piece.times_sent++;
            count++;
        }
        packet.writeU8(count);
        packet.writeBytes(pieces.bytes());
        sendPacket(packet, now);
    }
    if (m_owes_answer || now - m_last_sent > KEEP_ALIVE_SECONDS) {
        ByteWriter packet = beginData();
        packet.writeU8(0);
        sendPacket(packet, now);
    }
}

void Link::sendBye(ByeReason reason) {
    ByteWriter packet = beginPacket(PacketKind::BYE);
    packet.writeU64(m_session);
    packet.writeU8(static_cast<std::uint8_t>(reason));
    // Nobody confirms it, so it goes out a few times. If all are lost, the timeout does the job.
    for (int i = 0; i < 3; i++) {
        m_transport->send(m_address, packet.bytes());
    }
}

void Link::noteRoundTrip(double seconds) {
    seconds = std::clamp(seconds, 0.0, MAX_ROUND_TRIP);
    m_round_trip = m_is_measured ? std::lerp(m_round_trip, seconds, 0.125) : seconds;
    m_is_measured = true;
}

void Link::readArrived(std::uint32_t next_wanted, std::uint32_t later, double now) {
    if (next_wanted > m_next_number) {
        return;  // claims pieces that we never sent
    }
    for (Outgoing& piece : m_outgoing) {
        if (piece.number > next_wanted + 32) {
            break;
        }
        const std::uint32_t distance = piece.number - next_wanted - 1;
        const bool has_arrived = piece.number < next_wanted || (distance < 32 && (later >> distance & 1) != 0);
        if (has_arrived && !piece.has_arrived) {
            piece.has_arrived = true;
            if (piece.times_sent == 1) {  // after sending again, it isn't clear which one was answered
                noteRoundTrip(now - piece.sent_at);
            }
        }
    }
    while (!m_outgoing.empty() && m_outgoing.front().has_arrived) {
        m_outgoing.pop_front();
    }
}

bool Link::receive(ByteReader& reader, double now, std::vector<Bytes>& messages,
                   std::span<const std::uint8_t>& body) {
    const std::uint32_t next_wanted = reader.readU32();
    const std::uint32_t later = reader.readVar();
    const int count = reader.readU8();
    for (int i = 0; i < count; i++) {
        const std::uint32_t number = reader.readU32();
        const std::uint16_t size = reader.readU16();
        const std::size_t length = size & ~MORE_FOLLOWS;
        const auto bytes = reader.readBytes(length);
        if (!reader.isOk() || length > MAX_PIECE) {
            return false;
        }
        m_owes_answer = true;
        // Unsigned: for an old piece this wraps round to a huge distance, so it is skipped too.
        if (number - m_next_wanted < RECEIVE_WINDOW) {
            m_early.try_emplace(number, Incoming{(size & MORE_FOLLOWS) != 0, Bytes(bytes.begin(), bytes.end())});
        }
    }
    if (!reader.isOk()) {
        return false;
    }
    readArrived(next_wanted, later, now);
    for (auto next = m_early.find(m_next_wanted); next != m_early.end(); next = m_early.find(m_next_wanted)) {
        const Incoming& piece = next->second;
        // Ours are never longer. From anyone else, the part that is too much is dropped, and what
        // is left isn't a message that makes sense.
        if (m_joined.size() + piece.bytes.size() <= m_longest_message) {
            m_joined.insert(m_joined.end(), piece.bytes.begin(), piece.bytes.end());
        }
        if (!piece.has_more) {
            messages.push_back(std::move(m_joined));
            m_joined.clear();
        }
        m_early.erase(next);
        m_next_wanted++;
    }
    body = reader.readRest();
    return true;
}
