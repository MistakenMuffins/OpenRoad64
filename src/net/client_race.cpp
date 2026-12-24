#include "net/client_race.hpp"

#include <algorithm>
#include <cmath>

#include "game/stand_in_ride.hpp"

namespace {

constexpr std::uint32_t MAX_STEP = 1u << 30;  // 200 days; keeps sums of steps from wrapping round
constexpr double OWN_LEAD_STEPS = 2;          // how early input should reach the host
constexpr double VIEW_WAIT_STEPS = 2;         // one snapshot, so there is mostly a later one to move towards
constexpr double CLOCK_JUMP_STEPS = 15;
constexpr double CLOCK_GAIN = 0.05;  // clocks run at most this much fast or slow
constexpr std::size_t INPUTS_PER_PACKET = 10;
constexpr int MAX_STEPS_PER_UPDATE = 15;
constexpr std::size_t MAX_SAMPLES = 32;
constexpr float ERROR_KEPT_PER_STEP = 0.88f;  // a correction is half gone after 5 steps
constexpr float ERROR_TOO_LARGE = 15;         // metres; beyond this, sliding looks worse than jumping
constexpr float COUNTED_CORRECTION = 0.05f;

Vec3f difference(const Vec3f& a, const Vec3f& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
float length(const Vec3f& a) {
    return std::sqrt(RR_vec3Dot(a, a));
}
// a + b * part
Vec3f addPart(const Vec3f& a, const Vec3f& b, float part) {
    return {a.x + b.x * part, a.y + b.y * part, a.z + b.z * part};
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

void SteeredClock::steer(double target, double elapsed_steps) {
    const double difference = target - offset;
    if (!is_started || std::abs(difference) > CLOCK_JUMP_STEPS) {
        offset = target;
        is_started = true;
        return;
    }
    const double most = CLOCK_GAIN * elapsed_steps;
    offset += std::clamp(difference, -most, most);
}

// --- What the host tells ---

void ClientRace::begin(std::uint32_t race, std::uint32_t began_at, bool is_running, const TextId& track) {
    m_race = race;
    m_race_began = began_at;
    m_world.riders.clear();
    m_world.is_running = is_running;
    m_world.track = track;
    m_others.clear();
    m_locals.assign(m_locals.size(), {});
    setRaceStep();
}

void ClientRace::putRider(RiderId id, Rider rider) {
    if (m_others.size() <= id.index) {
        m_others.resize(id.index + 1);
    }
    if (const Rider* known = m_world.riders.find(id)) {
        rider.motion = known->motion;
        rider.place = known->place;
    } else {
        m_others[id.index] = {};
    }
    m_world.riders.put(id, std::move(rider));
}

void ClientRace::removeRider(RiderId id) {
    m_world.riders.remove(id);
}

void ClientRace::setLocalRiders(const std::vector<RiderId>& riders) {
    for (std::size_t i = 0; i < m_locals.size() && i < riders.size(); i++) {
        if (!(m_locals[i].id == riders[i])) {
            m_locals[i] = {};
            m_locals[i].id = riders[i];
        }
    }
}

int ClientRace::localPlayer(RiderId id) const {
    for (std::size_t i = 0; i < m_locals.size(); i++) {
        if (id && m_locals[i].id == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool ClientRace::isSteeredHere(RiderId id) const {
    const Rider* rider = m_world.riders.find(id);
    return rider != nullptr && rider->control == RiderControl::PLAYER && localPlayer(id) >= 0;
}

Rider* ClientRace::steeredRider(std::size_t player) {
    Rider* rider = m_world.riders.find(m_locals[player].id);
    return rider != nullptr && rider->control == RiderControl::PLAYER ? rider : nullptr;
}

std::vector<RiderId> ClientRace::localRiders() const {
    std::vector<RiderId> riders;
    for (const Local& local : m_locals) {
        riders.push_back(local.id);
    }
    return riders;
}

std::optional<double> ClientRace::receiveSnapshot(ByteReader& reader) {
    SnapshotStart start;
    if (!readSnapshotStart(reader, start) || start.step == 0 || start.step > MAX_STEP ||
        start.own.size() != m_locals.size()) {
        return std::nullopt;
    }
    std::optional<double> round_trip;
    const bool is_newer = start.step > m_newest_snapshot;
    if (is_newer) {
        // Only the newest of each update counts for the clocks: if several were waiting, the others
        // are late because of us.
        m_new_view_sample = start.step - m_local_time;
        const LocalStep& echoed = stepAt(start.newest_input);
        if (start.newest_input != 0 && echoed.step == start.newest_input) {
            m_new_own_sample = start.input_lead - echoed.clock_offset;
            if (start.newest_input > m_newest_echo) {
                round_trip = (m_local_time - echoed.local_time) / STEPS_PER_SECOND;
                m_newest_echo = start.newest_input;
            }
        }
        m_newest_snapshot = start.step;
        m_parts_seen = 0;
        m_stats.snapshots++;
        m_stats.parts_expected += start.parts;
        // The rest speaks of riders. If a new race is on, its reliable message may still be on the way.
        if (start.race == m_race) {
            reconcile(start);
        } else if (m_step == 0) {
            m_step = start.step;
        }
    }
    if (start.step == m_newest_snapshot) {
        m_parts_seen++;
        m_stats.parts_received++;
        m_stats.snapshots_whole += m_parts_seen == start.parts;
    }
    if (start.race != m_race) {
        return round_trip;
    }

    SnapshotRider entry;
    while (reader.left() > 0 && readSnapshotRider(reader, entry)) {
        Rider* rider = m_world.riders.find(entry.id);
        if (rider == nullptr || isSteeredHere(entry.id)) {
            continue;
        }
        auto& samples = m_others[entry.id.index].samples;
        if (samples.empty() || start.step > samples.back().step) {
            samples.push_back({start.step, entry.motion});
            rider->motion = entry.motion;
            rider->place = entry.place;
            if (samples.size() > MAX_SAMPLES) {
                samples.erase(samples.begin());
            }
        }
    }
    return round_trip;
}

// --- The own riders ---

void ClientRace::setRaceStep() {
    m_world.step = m_world.is_running && m_step > m_race_began ? m_step - m_race_began : 0;
}

std::vector<RiderMotion> ClientRace::localMotions() {
    std::vector<RiderMotion> motions(m_locals.size());
    for (std::size_t i = 0; i < m_locals.size(); i++) {
        if (const Rider* rider = steeredRider(i)) {
            motions[i] = rider->motion;
        }
    }
    return motions;
}

// Goes back to what the host says of an earlier step and does the own steps since then again.
void ClientRace::reconcile(const SnapshotStart& start) {
    const LocalStep& predicted = stepAt(start.step);
    const bool is_known = m_step != 0 && start.step <= m_step && m_step - start.step < STEP_HISTORY;
    bool is_right = is_known && predicted.step == start.step && predicted.after.size() == m_locals.size();
    for (std::size_t i = 0; i < m_locals.size(); i++) {
        Rider* rider = steeredRider(i);
        if (rider != nullptr) {
            rider->place = start.own[i].place;
            is_right = is_right && m_locals[i].is_placed && isSameMotion(predicted.after[i], start.own[i].motion);
        }
    }
    if (is_right) {
        return;
    }

    const std::vector<RiderMotion> old = localMotions();
    std::vector<bool> was_placed(m_locals.size(), false);
    for (std::size_t i = 0; i < m_locals.size(); i++) {
        if (Rider* rider = steeredRider(i)) {
            was_placed[i] = m_locals[i].is_placed;
            m_locals[i].is_placed = true;
            rider->motion = m_locals[i].before = start.own[i].motion;
        }
    }
    if (!is_known) {
        // The first snapshot, or we are far from the host: go on from here.
        m_step = std::max(m_step, start.step);
        stepAt(m_step) = {m_step, std::vector<SeenInput>(m_locals.size()), localMotions(), m_own_clock.offset,
                          m_local_time};
    } else {
        std::vector<SeenInput> inputs(m_locals.size());
        for (std::uint32_t step = start.step + 1; step <= m_step; step++) {
            LocalStep& done = stepAt(step);
            if (done.step == step) {
                inputs = done.inputs;
            } else {
                // A step we skipped. The host repeats the last input too.
                for (SeenInput& seen : inputs) {
                    seen.input.attack = false;
                }
            }
            moveLocals(inputs, step);
            done.after = localMotions();
        }
    }
    for (std::size_t i = 0; i < m_locals.size(); i++) {
        const Rider* rider = steeredRider(i);
        if (rider == nullptr) {
            continue;
        }
        Local& local = m_locals[i];
        const Vec3f moved = difference(old[i].position, rider->motion.position);
        local.error = was_placed[i] ? addPart(local.error, moved, 1) : Vec3f{};
        if (length(local.error) > ERROR_TOO_LARGE) {
            local.error = {};
        }
        if (was_placed[i] && length(moved) > COUNTED_CORRECTION) {
            m_stats.corrections++;
            m_stats.total_correction += length(moved);
            m_stats.largest_correction = std::max(m_stats.largest_correction, length(moved));
        }
    }
}

// Moves the own riders one step, as stepRiders() does on the host. Tells who started an attack.
std::vector<bool> ClientRace::moveLocals(const std::vector<SeenInput>& inputs, std::uint32_t step) {
    std::vector<bool> attacks(m_locals.size(), false);
    std::vector<float> pushes(m_locals.size(), 0.0f);
    for (std::size_t i = 0; i < m_locals.size(); i++) {
        if (Rider* rider = steeredRider(i); rider != nullptr && m_locals[i].is_placed) {
            m_locals[i].before = rider->motion;
            attacks[i] = stepMotion(m_world, *rider, rider->motion, inputs[i].input);
        }
    }
    for (std::size_t i = 0; i < m_locals.size(); i++) {
        const Rider* rider = steeredRider(i);
        if (rider == nullptr) {
            continue;
        }
        const std::uint32_t slot = m_locals[i].id.index;
        for (auto [other_id, other] : m_world.riders) {
            if (other_id == m_locals[i].id) {
                continue;
            }
            const auto& samples = m_others[other_id.index].samples;
            if (isSteeredHere(other_id)) {
                pushes[i] += contactPush(rider->motion, other.motion, slot < other_id.index);
            } else if (!samples.empty()) {
                // Where the others should be by then. Often a little wrong; the host settles it.
                const auto steps_since = static_cast<std::int32_t>(step - samples.back().step);
                const RiderMotion now = moveAhead(samples.back().motion, static_cast<float>(steps_since));
                pushes[i] += contactPush(rider->motion, now, slot < other_id.index);
            }
        }
    }
    for (std::size_t i = 0; i < m_locals.size(); i++) {
        if (Rider* rider = steeredRider(i)) {
            applyPush(rider->motion, pushes[i]);
        }
    }
    return attacks;
}

// Whom does this attack reach on the player's screen? The nearest one, if any.
void ClientRace::aim(std::size_t player, SeenInput& seen) {
    const RiderMotion& own = steeredRider(player)->motion;
    std::vector<ShownRider> targets = judgedRiders();
    for (std::size_t i = 0; i < m_locals.size(); i++) {
        const Rider* rider = steeredRider(i);
        if (i != player && rider != nullptr) {
            targets.push_back({m_locals[i].id, rider->motion, static_cast<int>(i)});
        }
    }
    float nearest = INFINITY;
    for (const ShownRider& target : targets) {
        const float distance = length(difference(target.motion.position, own.position));
        if (canReach(own, target.motion, 0) && distance < nearest) {
            nearest = distance;
            seen.input.target = target.id;
        }
    }
    seen.looked_back = lookBack();
    m_stats.attacks_touched += static_cast<bool>(seen.input.target);
}

void ClientRace::stepLocals(std::span<const RiderInput> wanted) {
    m_step++;
    setRaceStep();
    std::vector<SeenInput> inputs(m_locals.size());
    for (std::size_t i = 0; i < m_locals.size(); i++) {
        inputs[i].input = i < wanted.size() ? wanted[i] : RiderInput{};
        inputs[i].input.attack = m_locals[i].wants_attack;
        inputs[i].input.target = {};
        m_locals[i].wants_attack = false;
        m_locals[i].error = addPart({}, m_locals[i].error, ERROR_KEPT_PER_STEP);
    }
    const std::vector<bool> attacks = moveLocals(inputs, m_step);
    for (std::size_t i = 0; i < m_locals.size(); i++) {
        // Only an attack that really starts is sent, so that the host sees what the player saw.
        inputs[i].input.attack = attacks[i];
        if (attacks[i]) {
            aim(i, inputs[i]);
        }
    }
    stepAt(m_step) = {m_step, std::move(inputs), localMotions(), m_own_clock.offset, m_local_time};
}

// Every packet repeats the last few inputs, so losing some packets loses nothing.
ByteWriter ClientRace::inputBody() const {
    std::vector<const std::vector<SeenInput>*> steps;
    for (std::uint32_t step = m_step; steps.size() < INPUTS_PER_PACKET && step > 0; step--) {
        const LocalStep& done = m_steps[step % STEP_HISTORY];
        if (done.step != step) {
            break;
        }
        steps.push_back(&done.inputs);
    }
    return writeInputs(m_step, steps);
}

void ClientRace::startUpdate(double now) {
    const double before = m_local_time;
    m_local_time = now * STEPS_PER_SECOND;
    m_elapsed = m_last_update < 0 ? 0 : std::max(0.0, m_local_time - before);
    m_last_update = now;
}

bool ClientRace::advance(std::span<const RiderInput> inputs, double round_trip) {
    for (std::size_t i = 0; i < m_locals.size() && i < inputs.size(); i++) {
        m_locals[i].wants_attack |= inputs[i].attack;  // pressed between two steps still counts
    }
    if (m_new_view_sample) {
        m_view_samples.add(*m_new_view_sample);
        m_new_view_sample.reset();
    }
    if (m_new_own_sample) {
        m_own_samples.add(*m_new_own_sample);
        m_new_own_sample.reset();
    }
    if (m_step == 0 || m_view_samples.isEmpty()) {
        return false;
    }

    m_view_clock.steer(m_view_samples.nearlyLowest() - VIEW_WAIT_STEPS, m_elapsed);
    if (!m_own_samples.isEmpty()) {
        m_own_clock.steer(OWN_LEAD_STEPS - m_own_samples.nearlyLowest(), m_elapsed);
    } else if (!m_own_clock.is_started) {
        m_own_clock.steer(m_newest_snapshot + round_trip * STEPS_PER_SECOND + OWN_LEAD_STEPS - m_local_time, m_elapsed);
    }
    const double due = m_local_time + m_own_clock.offset;
    if (due - m_step > MAX_STEPS_PER_UPDATE) {
        m_step = static_cast<std::uint32_t>(due) - 1;  // skipped steps count as repeated input, as on the host
    } else if (m_step - due > MAX_STEPS_PER_UPDATE && due > 1) {
        // The host stood still for a while. Forgetting our steps makes the next snapshot place us.
        m_step = static_cast<std::uint32_t>(due);
        m_steps.assign(STEP_HISTORY, {});
    }
    bool has_stepped = false;
    while (m_step + 1 <= due) {
        stepLocals(inputs);
        has_stepped = true;
    }
    smoothOthers(static_cast<float>(m_elapsed));
    return has_stepped;
}

// --- The others ---

float ClientRace::lookBack() const {
    const auto steps = static_cast<float>(m_step - (m_local_time + m_view_clock.offset));
    return std::floor(std::clamp(steps, 0.0f, static_cast<float>(MAX_REWIND)) * VIEW_UNITS) / VIEW_UNITS;
}

std::vector<ShownRider> ClientRace::othersAt(float look_back) const {
    const double view = m_step - static_cast<double>(look_back);
    std::vector<ShownRider> others;
    for (auto [id, rider] : m_world.riders) {
        const auto& samples = m_others[id.index].samples;
        if (samples.empty() || isSteeredHere(id)) {
            continue;
        }
        const auto later = std::find_if(samples.begin(), samples.end(), [&](const Sample& s) { return s.step >= view; });
        RiderMotion motion;
        if (later == samples.end()) {
            motion = moveAhead(samples.back().motion, static_cast<float>(view - samples.back().step));
        } else if (later == samples.begin()) {
            motion = later->motion;
        } else {
            const Sample& earlier = *(later - 1);
            motion = blendMotion(earlier.motion, later->motion,
                                 static_cast<float>((view - earlier.step) / (later->step - earlier.step)));
        }
        others.push_back({id, moveAhead(motion, look_back), localPlayer(id)});
    }
    return others;
}

// A change of speed moves the place where we expect a bike all at once; the drawing slides there.
void ClientRace::smoothOthers(float elapsed) {
    const float kept = std::pow(ERROR_KEPT_PER_STEP, elapsed);
    // Between two steps and one behind, as the own riders are drawn.
    const auto since_step = static_cast<float>(m_local_time + m_own_clock.offset - m_step) - 1;
    for (const ShownRider& other : othersAt(lookBack())) {
        const RiderMotion target = moveAhead(other.motion, since_step);
        Other& stored = m_others[other.id.index];
        const Vec3f error = difference(moveAhead(stored.drawn, elapsed).position, target.position);
        const bool slides = stored.is_drawn && length(error) <= ERROR_TOO_LARGE;
        stored.drawn = target;
        stored.is_drawn = true;
        if (slides) {
            stored.drawn.position = addPart(target.position, error, kept);
        }
    }
}

std::vector<ShownRider> ClientRace::shownRiders() const {
    const auto part = static_cast<float>(std::clamp(m_local_time + m_own_clock.offset - m_step, 0.0, 1.0));
    std::vector<ShownRider> shown;
    for (auto [id, rider] : m_world.riders) {
        const int player = localPlayer(id);
        if (isSteeredHere(id)) {
            const Local& local = m_locals[static_cast<std::size_t>(player)];
            if (local.is_placed) {
                RiderMotion motion = blendMotion(local.before, rider.motion, part);
                motion.position = addPart(motion.position, local.error, 1);
                shown.push_back({id, motion, player});
            }
        } else if (m_others[id.index].is_drawn) {
            shown.push_back({id, m_others[id.index].drawn, player});
        }
    }
    return shown;
}
