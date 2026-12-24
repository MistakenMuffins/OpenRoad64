#include "net/race_teller.hpp"

#include <cmath>

namespace {

constexpr std::uint32_t MAX_VALUE_NAMES = MAX_SENT_NAMES / 2;  // the rest is for bikes and tracks
// Something that changes every step, such as a sun that moves, is told 10 times a second. The
// first change after a quiet time goes out at once.
constexpr std::uint32_t RETELL_STEPS = STEPS_PER_SECOND / 10;

bool isDue(std::uint32_t told_at, std::uint32_t step) {
    return step - told_at >= RETELL_STEPS;
}

bool isSameStatus(const Rider& a, const Rider& b) {
    return a.control == b.control && a.health == b.health && a.score == b.score && a.finish_step == b.finish_step;
}

// As ==, but "not a number" equals itself, or it would be told again for ever.
bool isSameValue(const SharedValue& a, const SharedValue& b) {
    const double* a_number = std::get_if<double>(&a);
    const double* b_number = std::get_if<double>(&b);
    return a == b || (a_number != nullptr && b_number != nullptr && std::isnan(*a_number) && std::isnan(*b_number));
}

// The scripts' texts have no limit, messages do.
bool canSend(const SharedValue& value) {
    const std::string* text = std::get_if<std::string>(&value);
    return text == nullptr || text->size() <= MAX_SHARED_TEXT;
}

void writeStatus(ByteWriter& message, const Rider& rider) {
    message.writeU8(static_cast<std::uint8_t>(rider.control));
    message.writeF32(rider.health);
    message.writeU32(rider.score);
    message.writeU32(rider.finish_step);
}

}  // namespace

std::uint32_t RaceTeller::numberOf(const TextId& id, const Send& to_all) {
    const auto [found, is_new] = m_name_numbers.emplace(id, static_cast<std::uint32_t>(m_names.size()));
    if (is_new) {
        m_names.push_back(id);
        ByteWriter message = beginMessage(HostMessage::NAME);
        message.writeText(id.text());
        to_all(message);
    }
    return found->second;
}

ByteWriter RaceTeller::raceMessage() const {
    ByteWriter message = beginMessage(HostMessage::RACE);
    message.writeU32(m_race);
    message.writeU32(m_race_began);
    message.writeU8(m_is_running);
    message.writeVar(m_name_numbers.at(m_track));
    return message;
}

ByteWriter RaceTeller::riderMessage(const ToldRider& told) const {
    ByteWriter message = beginMessage(HostMessage::RIDER);
    writeRiderId(message, told.id);
    message.writeVar(m_name_numbers.at(told.rider.bike));
    message.writeText(told.rider.name);
    writeStatus(message, told.rider);
    return message;
}

ByteWriter RaceTeller::skyMessage() const {
    ByteWriter message = beginMessage(HostMessage::SKY);
    message.writeU8(static_cast<std::uint8_t>(m_sky.weather));
    message.writeF32(m_sky.sun_height);
    return message;
}

ByteWriter RaceTeller::valueMessage(const TextId& id, const SharedValue& value) const {
    ByteWriter message = beginMessage(HostMessage::SHARED_VALUE);
    message.writeVar(m_name_numbers.at(id));
    message.writeU8(static_cast<std::uint8_t>(value.index()));
    if (const bool* flag = std::get_if<bool>(&value)) {
        message.writeU8(*flag);
    } else if (const double* number = std::get_if<double>(&value)) {
        message.writeF64(*number);
    } else {
        message.writeText(std::get<std::string>(value));
    }
    return message;
}

void RaceTeller::tellRace(const World& world, std::uint32_t step, const Send& to_all) {
    m_race++;
    m_race_began = step;
    m_is_running = world.is_running;
    m_track = world.track;
    m_riders.clear();
    numberOf(m_track, to_all);
    to_all(raceMessage());
}

void RaceTeller::tellRiders(const World& world, std::uint32_t step, const Send& to_all) {
    if (m_riders.size() < world.riders.slotCount()) {
        m_riders.resize(world.riders.slotCount());
    }
    for (std::uint32_t slot = 0; slot < m_riders.size(); slot++) {
        ToldRider& told = m_riders[slot];
        const RiderId id = world.riders.idAt(slot);
        if (told.id && !(told.id == id)) {
            ByteWriter message = beginMessage(HostMessage::RIDER_REMOVED);
            writeRiderId(message, told.id);
            to_all(message);
            told = {};
        }
        if (!id) {
            continue;
        }
        const Rider& rider = *world.riders.find(id);
        const bool is_new = !told.id;
        const bool is_other = is_new || told.rider.name != rider.name || told.rider.bike != rider.bike;
        if (!(is_other || !isSameStatus(told.rider, rider)) || !(is_new || isDue(told.told_at, step))) {
            continue;
        }
        told = {id, rider, step};
        if (is_other) {
            numberOf(rider.bike, to_all);
            to_all(riderMessage(told));
        } else {
            ByteWriter message = beginMessage(HostMessage::RIDER_STATUS);
            writeRiderId(message, id);
            writeStatus(message, rider);
            to_all(message);
        }
    }
}

void RaceTeller::tellValues(const World& world, std::uint32_t step, const Send& to_all) {
    for (auto told = m_values.begin(); told != m_values.end();) {
        if (world.shared_values.contains(told->first)) {
            ++told;
            continue;
        }
        ByteWriter message = beginMessage(HostMessage::SHARED_VALUE_GONE);
        message.writeVar(m_name_numbers.at(told->first));
        to_all(message);
        told = m_values.erase(told);
    }
    for (const auto& [id, value] : world.shared_values) {
        const auto told = m_values.find(id);
        const bool is_new = told == m_values.end();
        if (!is_new && (isSameValue(told->second.value, value) || !isDue(told->second.told_at, step))) {
            continue;
        }
        if (!canSend(value) || (m_names.size() >= MAX_VALUE_NAMES && !m_name_numbers.contains(id))) {
            LOG_WARNING("net", "{} is too long, or one shared value too many: players don't get it", id.text());
            continue;
        }
        numberOf(id, to_all);
        m_values.insert_or_assign(id, ToldValue{value, step});
        to_all(valueMessage(id, value));
    }
}

void RaceTeller::tellChanges(const World& world, std::uint32_t step, const Send& to_all) {
    tellRiders(world, step, to_all);
    tellValues(world, step, to_all);
    if (!(world.sky == m_sky) && isDue(m_sky_told_at, step)) {
        m_sky = world.sky;
        m_sky_told_at = step;
        to_all(skyMessage());
    }
}

void RaceTeller::tellEverything(const Send& to_one) const {
    to_one(beginMessage(HostMessage::EVERYTHING));
    for (const TextId& id : m_names) {
        ByteWriter message = beginMessage(HostMessage::NAME);
        message.writeText(id.text());
        to_one(message);
    }
    to_one(raceMessage());
    for (const ToldRider& told : m_riders) {
        if (told.id) {
            to_one(riderMessage(told));
        }
    }
    to_one(skyMessage());
    for (const auto& [id, told] : m_values) {
        to_one(valueMessage(id, told.value));
    }
}
