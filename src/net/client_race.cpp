#include "net/client_race.hpp"

#include <algorithm>
#include <cmath>

#include "game/race/race_step.hpp"
#include "game/things/seats.hpp"

namespace {

constexpr std::uint32_t MAX_STEP = 1u << 30;  // over a year; keeps sums of steps from wrapping round
constexpr double OWN_LEAD_SECONDS = 0.04;     // how early input should reach the host; a second copy is on its way by then
constexpr double CLOCK_JUMP_SECONDS = 0.4;
constexpr double CLOCK_GAIN = 0.05;           // the clock runs at most this much fast or slow
constexpr std::size_t INPUTS_PER_PACKET = 10;
constexpr std::uint32_t MOST_NEWS_AHEAD = 4 * INPUT_HISTORY;  // steps; a host that is right stays below
constexpr double SAME_EVENT_SECONDS = 0.4;    // a crash that the host sees a little earlier or later is the same crash
constexpr float KEPT_PER_SECOND = 0.0008f;    // of a correction: half of it is gone after a tenth of a second
constexpr float FASTEST_GLIDE = 300;          // metres a second, as in rider_sight.hpp: beyond that it is a cut
constexpr float COUNTED_CORRECTION = 0.05f;

Quat inverse(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }

// The others only make sense once they are confirmed: a rider can't finish, or be out, and then not.
bool canBeTakenBack(RideEventKind kind) {
    return kind != RideEventKind::FINISH && kind != RideEventKind::DRAMATIC_FINISH && kind != RideEventKind::WRECKED && kind != RideEventKind::BUSTED;
}

}  // namespace

void ClockSamples::add(double sample) {
    m_samples[m_count % m_samples.size()] = sample;
    m_count++;
}

double ClockSamples::nearlyLowest() const {
    std::array<double, 64> sorted = m_samples;
    const std::size_t count = std::min(m_count, sorted.size());
    std::sort(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(count));
    return sorted[count / 24];  // skips the two worst of 64
}

void SteeredClock::steer(double target, double elapsed) {
    const double difference = target - offset;
    if (!is_started || std::abs(difference) > CLOCK_JUMP_SECONDS) {
        offset = target;
        is_started = true;
        return;
    }
    const double most = CLOCK_GAIN * elapsed;
    offset += std::clamp(difference, -most, most);
}

// --- What the host tells ---

bool ClientRace::receiveWhole(ByteReader& reader) {
    Whole whole;
    whole.step = reader.readU32();
    whole.parts = reader.readVar();
    if (!readInputChanges(reader, whole.inputs) || !reader.isFinished() || whole.step > MAX_STEP || whole.parts == 0) {
        return false;
    }
    m_whole = std::move(whole);
    m_news.erase(m_news.begin(), m_news.upper_bound(m_whole->step));
    for (auto& [step, news] : m_news) {
        news.changes.clear();  // they changed what we no longer have
    }
    m_has_world = false;
    m_stats.whole_worlds++;
    return true;
}

bool ClientRace::receiveChanges(ByteReader& reader) {
    const std::uint32_t before_step = reader.readU32();
    while (reader.isOk() && reader.left() > 0) {
        const std::uint32_t size = reader.readVar();
        ByteReader change(reader.readBytes(size));
        if (!reader.isOk() || !takeChange(before_step, change)) {
            return false;
        }
    }
    return reader.isOk();
}

bool ClientRace::takeChange(std::uint32_t before_step, ByteReader& reader) {
    const std::optional<PartKey> key = readPartKey(reader);
    const auto bytes = reader.readRest();
    if (!key || !reader.isOk() || before_step > MAX_STEP) {
        return false;
    }
    Change change = {*key, Bytes(bytes.begin(), bytes.end())};
    if (m_whole && m_whole->changes.size() < m_whole->parts) {
        if (before_step != m_whole->step + 1) {
            return false;
        }
        m_whole->changes.push_back(std::move(change));
        return true;
    }
    const std::uint32_t done = m_whole ? m_whole->step : m_confirmed_step;
    if ((m_has_world || m_whole) && before_step > done && before_step <= done + MOST_NEWS_AHEAD) {
        m_news[before_step].changes.push_back(std::move(change));
    }
    return true;  // else it is for a World that went wrong; a new one is on its way
}

std::optional<double> ClientRace::receiveSteps(ByteReader& reader, double now) {
    const StepsStart start = readStepsStart(reader);
    if (!reader.isOk() || start.newest_step == 0 || start.newest_step > MAX_STEP) {
        return std::nullopt;
    }
    std::optional<double> round_trip;
    if (start.newest_step > m_newest_news) {
        m_newest_news = start.newest_step;
        const OwnStep& echoed = ownStep(start.newest_input);
        if (start.newest_input > m_newest_echo && echoed.step == start.newest_input) {
            m_newest_echo = start.newest_input;
            if (m_samples.isEmpty()) {
                m_clock.is_started = false;  // until now it was a guess
            }
            m_samples.add(start.input_lead * stepSeconds() - echoed.clock_offset);
            // The input waited at the host from when it came until it sent this.
            const double waited = start.newest_step - (start.newest_input - static_cast<double>(start.input_lead));
            round_trip = std::max(now - echoed.at - waited * stepSeconds(), 0.0);
        }
    }
    while (reader.left() > 0) {
        const StepPiece piece = readStepPiece(reader);
        if (!reader.isOk() || piece.step > start.newest_step || piece.pieces == 0 || piece.pieces > MAX_STEP_PIECES ||
            piece.piece >= piece.pieces || piece.bytes.size() > STEP_PIECE_BYTES || piece.bytes.empty()) {
            return round_trip;
        }
        const std::uint32_t done = m_has_world || !m_whole ? m_confirmed_step : m_whole->step;
        if (piece.step <= done || piece.step > done + INPUT_HISTORY || (!m_has_world && !m_whole)) {
            continue;
        }
        News& news = m_news[piece.step];
        if (news.pieces.empty()) {
            news.pieces.resize(piece.pieces);
            news.missing = piece.pieces;
        }
        if (piece.piece < news.pieces.size() && news.pieces[piece.piece].empty()) {
            news.pieces[piece.piece].assign(piece.bytes.begin(), piece.bytes.end());
            news.missing--;
        }
    }
    return round_trip;
}

// --- The confirmed World ---

void ClientRace::startOver(const char* why) {
    LOG_WARNING("net", "lost the race at step {}: {}", m_confirmed_step, why);
    m_stats.disagreements++;
    m_asks_whole = true;
    m_has_world = false;
    m_news.clear();
}

// False as long as something is missing, or if it makes no sense.
bool ClientRace::takeWhole() {
    if (!m_whole || m_whole->changes.size() < m_whole->parts) {
        return false;
    }
    const Whole whole = std::move(*m_whole);
    m_whole.reset();
    // Only what is there is told, not what has gone.
    m_confirmed.riders.clear();
    m_confirmed.vehicles.clear();
    m_confirmed.people.clear();
    m_confirmed.objects.clear();
    m_confirmed.shared_values.clear();
    m_light_delay.clear();
    for (const Change& change : whole.changes) {
        const std::optional<Bytes> part = applyChange({}, change.bytes);
        if (!part || !setPart(m_confirmed, change.key, *part)) {
            startOver("a part of the World makes no sense");
            return false;
        }
    }
    if (!isWhole(m_confirmed, m_map)) {
        startOver("the World makes no sense");
        return false;
    }
    m_confirmed_step = whole.step;
    m_confirmed_inputs = whole.inputs;
    m_has_world = true;
    m_is_assumed_right = false;
    m_is_fresh = true;
    noteRace();
    return true;
}

// The same race began at the same step, also after a new whole World.
void ClientRace::noteRace() {
    const std::uint32_t began = m_confirmed_step - m_confirmed.step;
    if (m_confirmed.is_running && (m_race_number == 0 || began != m_race_began)) {
        m_race_number++;
        m_race_began = began;
        m_light_delay.clear();
        m_reported.clear();
        if (m_watcher != nullptr) {
            m_watcher->raceBegins();
        }
    }
}

// Exactly what the host did in this step: see Host::step(). False if it can't be done.
bool ClientRace::confirmStep(News& news) {
    Bytes packed;
    for (const Bytes& piece : news.pieces) {
        packed.insert(packed.end(), piece.begin(), piece.end());
    }
    const std::optional<StepNews> told = readStep(packed, m_confirmed_inputs);
    if (!told) {
        startOver("a step makes no sense");
        return false;
    }
    // A World that just came whole has the changes before its first step already.
    if (!m_is_fresh && news.changes.size() < told->changes) {
        return false;  // still on their way
    }
    const bool was_fresh = std::exchange(m_is_fresh, false);
    for (const Change& change : news.changes) {
        const std::optional<Bytes> part = applyChange(partOf(m_confirmed, change.key), change.bytes);
        if (!part || !setPart(m_confirmed, change.key, *part)) {
            startOver("a change makes no sense");
            return false;
        }
    }
    if (!news.changes.empty()) {
        m_is_assumed_right = false;
        if (!isWhole(m_confirmed, m_map)) {
            startOver("the changed World makes no sense");
            return false;
        }
        noteRace();
    }
    if (told->checksum && *told->checksum != checksumOf(partsOf(m_confirmed))) {
        startOver("this PC got other results than the host");
        return false;
    }

    m_confirmed_step++;
    m_confirmed_inputs = told->inputs;
    OwnStep& own = ownStep(m_confirmed_step);
    m_is_assumed_right = m_is_assumed_right && own.step == m_confirmed_step && own.assumed == told->inputs;
    if (own.step == m_confirmed_step) {
        own.assumed = told->inputs;
    }
    if (m_confirmed.is_running) {
        if (m_watcher != nullptr) {
            std::vector<PartKey> changed;
            std::ranges::transform(news.changes, std::back_inserter(changed), &Change::key);
            m_watcher->beginStep(m_confirmed, m_confirmed_inputs, changed, was_fresh);
        }
        std::vector<RideEvent> events;
        stepRace(m_confirmed, m_map, m_confirmed_inputs, events);
        if (m_watcher != nullptr) {
            m_watcher->endStep(events);
        }
        reportConfirmed(events);
        m_light_delay.confirm(m_confirmed_step, m_confirmed, m_step);
    }
    m_stats.steps_confirmed++;
    return true;
}

bool ClientRace::wasReported(const RideEvent& event, std::uint32_t step) const {
    const auto window = static_cast<std::uint32_t>(SAME_EVENT_SECONDS / stepSeconds());
    return std::ranges::any_of(m_reported, [&](const Reported& reported) {
        return reported.kind == event.kind && reported.rider == event.rider && reported.vehicle == event.vehicle && step <= reported.step + window && reported.step <= step + window;
    });
}

void ClientRace::reportConfirmed(std::span<const RideEvent> events) {
    for (const RideEvent& event : events) {
        if (!isOwn(event, m_confirmed) || !canBeTakenBack(event.kind) || !wasReported(event, m_confirmed_step)) {
            m_waiting_events.push_back(event);
        }
    }
}

// --- The shown World ---

bool ClientRace::isOwn(const Rider& rider) const {
    return rider.player != 0 && std::ranges::find(m_players, rider.player) != m_players.end();
}

bool ClientRace::isOwn(const RideEvent& event, const World& world) const {
    const Rider* const rider = world.riders.find(event.rider ? event.rider : driverOf(world, event.vehicle));
    return rider != nullptr && isOwn(*rider);
}

std::vector<RiderId> ClientRace::localRiders() const {
    std::vector<RiderId> riders(m_players.size());
    for (const auto [id, rider] : m_shown.riders) {
        const auto player = std::ranges::find(m_players, rider.player) - m_players.begin();
        if (rider.player != 0 && player < std::ssize(m_players)) {
            riders[static_cast<std::size_t>(player)] = id;
        }
    }
    return riders;
}

// The others go on as they last did. A step of our own that never was counts as the one before, as for the host.
std::vector<RiderInput> ClientRace::assumedInputs(std::uint32_t step) {
    std::vector<RiderInput> inputs = step == m_confirmed_step + 1 ? m_confirmed_inputs : ownStep(step - 1).assumed;
    inputs.resize(m_shown.riders.slotCount());
    const OwnStep& own = ownStep(step);
    for (const auto [id, rider] : m_shown.riders) {
        if (rider.control == RiderControl::COMPUTER) {
            inputs[id.index] = {};
        } else if (own.step == step && isOwn(rider)) {
            const auto player = static_cast<std::size_t>(std::ranges::find(m_players, rider.player) - m_players.begin());
            inputs[id.index] = player < own.players.size() ? own.players[player] : RiderInput{};
        }
    }
    return inputs;
}

// The confirmed World, and the steps from there on again.
void ClientRace::rerun() {
    const World before = std::exchange(m_shown, m_confirmed);
    std::vector<RideEvent> unused;
    for (std::uint32_t step = m_confirmed_step + 1; step <= m_step; step++) {
        std::vector<RiderInput> inputs = assumedInputs(step);
        OwnStep& own = ownStep(step);
        if (own.step != step) {
            own = {};  // skipped
            own.step = step;
            own.players.assign(m_players.size(), {});
            for (const auto [id, rider] : m_shown.riders) {
                if (isOwn(rider)) {
                    own.players[static_cast<std::size_t>(std::ranges::find(m_players, rider.player) - m_players.begin())] = inputs[id.index];
                }
            }
        }
        own.assumed = std::move(inputs);
        if (m_shown.is_running) {
            unused.clear();
            stepRace(m_shown, m_map, own.assumed, unused);
        }
        m_stats.steps_again++;
    }
    m_is_assumed_right = true;
    m_stats.reruns++;
    glide(before);
}

// Whoever is somewhere else now is shown where he was, for the moment.
void ClientRace::glide(const World& before) {
    std::vector<RiderCorrection> corrections;
    if (before.is_running && m_shown.is_running && before.step == m_shown.step) {
        for (const auto [id, rider] : m_shown.riders) {
            const Rider* const old = before.riders.find(id);
            if (old == nullptr || !old->is_active || !rider.is_active) {
                continue;
            }
            const auto found = std::ranges::find(m_corrections, id, &RiderCorrection::id);
            const RiderCorrection shown = found != m_corrections.end() ? *found : RiderCorrection{id};
            const auto away = [](const Vec3f& old_place, const Vec3f& correction, const Vec3f& place) {
                return RR_vec3Sub(RR_vec3Add(old_place, correction), place);
            };
            const auto turn_away = [](const Quat& old_turn, const Quat& correction, const Quat& turn) {
                return RR_quatNormalize(RR_quatMul(RR_quatMul(correction, old_turn), inverse(turn)));
            };
            RiderCorrection correction;
            correction.id = id;
            correction.bike_place = away(old->machine.draw_rear_pos, shown.bike_place, rider.machine.draw_rear_pos);
            correction.rider_place = away(old->body.draw_pos, shown.rider_place, rider.body.draw_pos);
            // One who was put back on the road, or wasn't after all, is there at once.
            const bool has_changed_seat = !(old->seat.vehicle == rider.seat.vehicle && old->seat.object == rider.seat.object);
            const bool is_cut = old->machine.tumbling != rider.machine.tumbling &&
                                RR_vec3Length(correction.bike_place) > FASTEST_GLIDE * stepSeconds() / 4;
            if (is_cut || has_changed_seat || RR_vec3Length(correction.bike_place) > FASTEST_GLIDE * stepSeconds()) {
                m_stats.cuts++;
                continue;
            }
            const float moved = RR_vec3Distance(old->machine.draw_pos, rider.machine.draw_pos);
            if (moved > COUNTED_CORRECTION) {
                const bool is_own = isOwn(rider);
                (is_own ? m_stats.own_corrections : m_stats.other_corrections)++;
                (is_own ? m_stats.total_own : m_stats.total_other) += moved;
                float& largest = is_own ? m_stats.largest_own : m_stats.largest_other;
                largest = std::max(largest, moved);
            }
            correction.bike_turn = turn_away(old->machine.body.quat, shown.bike_turn, rider.machine.body.quat);
            correction.rider_turn = turn_away(old->body.body.quat, shown.rider_turn, rider.body.body.quat);
            corrections.push_back(correction);
        }
    }
    m_corrections = std::move(corrections);
}

// The others' and those of all things as the host's mods switched them, see LightDelay. But what our own players switch since then
// shows at once.
void ClientRace::showLights() {
    if (!m_shown.is_running) {
        return;
    }
    const std::uint32_t shown = m_light_delay.show(m_shown, m_step);
    // Who has done nothing yet isn't in the host's list. After a stall some steps are missing: what was held on then isn't pressed again.
    const auto isPressedIn = [this](std::uint32_t step, RiderId id) {
        const OwnStep &before = ownStep(step - 1), &now = ownStep(step);
        const auto buttonsOf = [id](const OwnStep& own) { return id.index < own.assumed.size() ? own.assumed[id.index].buttons : RideButtons(); };
        return before.step == step - 1 && now.step == step && isPressed(RideButton::LIGHTS, buttonsOf(before), buttonsOf(now));
    };
    for (auto [id, rider] : m_shown.riders) {
        for (std::uint32_t step = shown + 1; step <= m_step && isOwn(rider) && rider.control == RiderControl::PLAYER; step++) {
            if (isPressedIn(step, id)) {
                rider.has_lights = !rider.has_lights;
            }
        }
    }
}

void ClientRace::fadeCorrections() {
    const float kept = std::pow(KEPT_PER_SECOND, stepSeconds());
    for (RiderCorrection& correction : m_corrections) {
        correction.bike_place = RR_vec3Scale(correction.bike_place, kept);
        correction.rider_place = RR_vec3Scale(correction.rider_place, kept);
        correction.bike_turn = RR_quatSlerp(kept, {}, correction.bike_turn);
        correction.rider_turn = RR_quatSlerp(kept, {}, correction.rider_turn);
    }
    std::erase_if(m_corrections, [&](const RiderCorrection& correction) {
        constexpr float NOTHING = 0.001f;
        return m_shown.riders.find(correction.id) == nullptr ||
               (RR_vec3Length(correction.bike_place) < NOTHING && RR_vec3Length(correction.rider_place) < NOTHING &&
                1 - std::fabs(correction.bike_turn.w) < NOTHING * NOTHING && 1 - std::fabs(correction.rider_turn.w) < NOTHING * NOTHING);
    });
}

void ClientRace::catchUp(double now) {
    const double elapsed = m_last_time < 0 ? 0 : std::max(now - m_last_time, 0.0);
    m_last_time = now;
    if (!m_has_world && !takeWhole()) {
        return;
    }
    const double step_seconds = stepSeconds();
    while (m_has_world) {
        const auto next = m_news.find(m_confirmed_step + 1);
        if (next == m_news.end() || next->second.pieces.empty() || next->second.missing > 0 || !confirmStep(next->second)) {
            break;
        }
        m_news.erase(m_news.begin(), m_news.upper_bound(m_confirmed_step));
    }
    if (!m_has_world) {
        return;
    }

    if (m_step == 0 || m_confirmed.realStepSeconds() != step_seconds) {
        // The clock counts in steps, and those are of another length now.
        m_step = m_confirmed_step;
        m_clock = {};
        m_samples.clear();
        m_newest_echo = 0;  // the host forgets the old input too
        m_own_steps.assign(INPUT_HISTORY, {});
        m_light_delay.clear();
        m_is_assumed_right = false;
    }
    if (m_confirmed_step > m_step) {
        // We were asleep, or the clock is behind. It is noted like a step of our own, because the host's answer to it is
        // what the clock learns from: without any it would stay behind for ever.
        m_step = m_confirmed_step;
        m_is_assumed_right = false;
        ownStep(m_step) = {m_step, now, m_step * static_cast<double>(stepSeconds()) - now, std::vector<RiderInput>(m_players.size()), m_confirmed_inputs};
    }
    if (!m_is_assumed_right) {
        rerun();
        showLights();
    }

    if (!m_samples.isEmpty()) {
        m_clock.steer(OWN_LEAD_SECONDS - m_samples.nearlyLowest(), elapsed);
    } else if (!m_clock.is_started) {
        m_clock.steer((m_confirmed_step + 1) * static_cast<double>(stepSeconds()) - now, 0);
    }
}

double ClientRace::nextStepTime() const {
    return m_has_world && m_step != 0 ? (m_step + 1) * static_cast<double>(stepSeconds()) - m_clock.offset : INFINITY;
}

bool ClientRace::step(double now, std::span<const RiderInput> inputs, std::vector<RideEvent>& events) {
    if (!m_has_world || m_step == 0) {
        return false;
    }
    const auto furthest = m_confirmed_step + mostStepsAhead(stepSeconds());
    // After a pause of the whole program, or a jump of the clock, the steps between are left out.
    const auto due = static_cast<std::int64_t>((now + m_clock.offset) / stepSeconds());
    if (due - static_cast<std::int64_t>(m_step) > static_cast<std::int64_t>(CLOCK_JUMP_SECONDS / stepSeconds())) {
        const std::uint32_t skip_to = std::min(static_cast<std::uint32_t>(due) - 1, furthest - 1);
        if (skip_to > m_step) {
            m_step = skip_to;
            rerun();
        }
    }
    if (m_step >= furthest) {
        return false;
    }
    m_step++;
    OwnStep& own = ownStep(m_step);
    own = {m_step, now, m_clock.offset, std::vector<RiderInput>(inputs.begin(), inputs.end()), {}};
    own.players.resize(m_players.size());
    own.assumed = assumedInputs(m_step);
    if (m_shown.is_running) {
        std::vector<RideEvent> happened;
        stepRace(m_shown, m_map, own.assumed, happened);
        for (const RideEvent& event : happened) {
            if (isOwn(event, m_shown) && canBeTakenBack(event.kind)) {
                if (!wasReported(event, m_step)) {
                    events.push_back(event);
                }
                m_reported.push_back({event.kind, event.rider, event.vehicle, m_step});
            }
        }
        std::erase_if(m_reported, [&](const Reported& reported) { return reported.step + INPUT_HISTORY < m_step; });
    }
    m_light_delay.beginStep(m_step, m_shown.rules.steps_per_second);
    showLights();
    fadeCorrections();
    events.insert(events.end(), m_waiting_events.begin(), m_waiting_events.end());
    m_waiting_events.clear();
    return true;
}

// Every packet repeats the last few inputs, so losing some packets loses nothing.
InputPacket ClientRace::inputPacket() const {
    InputPacket packet = {m_step, m_has_world ? m_confirmed_step : 0, {}};
    for (std::uint32_t step = m_step; packet.steps.size() < INPUTS_PER_PACKET && step > 0; step--) {
        const OwnStep& done = m_own_steps[step % INPUT_HISTORY];
        if (done.step != step) {
            break;
        }
        packet.steps.push_back(done.players);
    }
    return packet;
}
