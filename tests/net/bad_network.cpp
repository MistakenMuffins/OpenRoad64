#include "bad_network.hpp"

#include <algorithm>

void BadNetwork::send(Address to, std::span<const std::uint8_t> packet) {
    if (m_is_cut || RR_rand01(m_random) < m_settings.loss) {
        return;
    }
    hold(to, packet);
    if (RR_rand01(m_random) < m_settings.duplicate) {
        hold(to, packet);
    }
}

bool BadNetwork::receive(Address& from, Bytes& packet) {
    if (!m_injected.empty()) {
        from = m_injected.front().first;
        packet = std::move(m_injected.front().second);
        m_injected.pop_front();
        return true;
    }
    while (m_inner->receive(from, packet)) {
        if (!m_is_cut) {
            const auto ip = m_ips.find(from.port);
            from = ip != m_ips.end() ? Address{ip->second, from.port} : outside(from);
            if (m_tamper) {
                m_tamper(packet);
            }
            return true;
        }
    }
    return false;
}

void BadNetwork::hold(Address to, std::span<const std::uint8_t> packet) {
    double wait = (m_settings.delay_ms + m_settings.jitter_ms * (2.0 * RR_rand01(m_random) - 1.0)) / 1000;
    if (RR_rand01(m_random) < m_settings.reorder) {
        wait += 0.05;
    }
    if (m_settings.bytes_per_second > 0) {
        m_line_free_at = std::max(m_line_free_at, m_now) + static_cast<double>(packet.size()) / m_settings.bytes_per_second;
        wait += m_line_free_at - m_now;
    }
    if (wait <= 0) {
        m_inner->send(inside(to), packet);
        return;
    }
    m_held.emplace(m_now + wait, Held{to, Bytes(packet.begin(), packet.end())});
}

void BadNetwork::update(double now) {
    m_now = now;
    m_inner->update(now);
    while (!m_held.empty() && m_held.begin()->first <= now) {
        const Held& held = m_held.begin()->second;
        m_inner->send(inside(held.to), held.packet);
        m_held.erase(m_held.begin());
    }
}
