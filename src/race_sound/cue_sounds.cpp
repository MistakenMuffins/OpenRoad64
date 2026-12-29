#include "race_sound/cue_sounds.hpp"

#include <algorithm>
#include <utility>

#include "audio/loudness.hpp"

namespace {

constexpr int LATE_SECONDS = 1;  // online: what is older when it is first heard of isn't played any more

bool isOwn(const CueSounds::Places& places, VehicleId vehicle, ObjectId object) { return places.is_own && places.is_own(vehicle, object); }

}  // namespace

void CueSounds::begin() {
    for (const auto& [number, playing] : m_playing) {
        m_player.stop(playing.id);
    }
    m_playing.clear();
    m_waiting.clear();
    m_last_number = 0;
}

bool CueSounds::findPlace(const Cue& cue, const Hearing& hearing, std::optional<Vec3f>& place) {
    if (cue.rider && std::ranges::find(hearing.listeners, cue.rider) == hearing.listeners.end()) {
        place = hearing.places.rider ? hearing.places.rider(cue.rider) : std::nullopt;
        return place.has_value();
    }
    if (cue.vehicle) {
        place = hearing.places.vehicle ? hearing.places.vehicle(cue.vehicle) : std::nullopt;
        return place.has_value();
    }
    if (cue.object) {
        place = hearing.places.object ? hearing.places.object(cue.object) : std::nullopt;
        return place.has_value();
    }
    if (cue.has_place) {
        place = cue.place;
    }
    return true;
}

void CueSounds::start(const Cue& cue, const Hearing& hearing) {
    std::optional<Vec3f> place;
    if (!findPlace(cue, hearing, place)) {
        return;
    }
    if (isOwn(hearing.places, cue.vehicle, cue.object)) {
        place.reset();
    }
    PlayOptions options;
    options.volume = cue.volume * VOLUME_NORMAL;
    options.pitch = cue.pitch;
    options.place = place;
    options.range = cue.range > 0 ? cue.range : HEARING_RANGE;
    options.importance = place ? IMPORTANCE_OTHERS : IMPORTANCE_PLAYER;
    options.loops = cue.lasts;
    options.repeats = cue.lasts;
    const SoundId id = m_player.playNamed(cue.what, options, cue.number, m_are_for_all);
    if (id != NO_SOUND) {
        m_playing[cue.number] = {id, cue.rider, cue.vehicle, cue.object, cue.volume, cue.pitch, cue.lasts};
    }
}

void CueSounds::tell(const Cues& cues, const Hearing& hearing) {
    for (const StoppedCue& stopped : cues.stopped) {
        std::erase_if(m_waiting, [&](const Cue& cue) { return cue.number == stopped.number; });
        if (const auto found = m_playing.find(stopped.number); found != m_playing.end()) {
            m_player.stop(found->second.id);
            m_playing.erase(found);
        }
    }
    std::erase_if(m_playing, [&](const auto& entry) {
        const auto& [number, playing] = entry;
        const auto cue = std::ranges::lower_bound(cues.all, number, {}, &Cue::number);
        const bool is_gone = playing.lasts && (cue == cues.all.end() || cue->number != number);
        if (is_gone) {
            m_player.stop(playing.id);
        }
        return is_gone || !m_player.isPlaying(playing.id);  // a pause stops them all; what lasts begins again below
    });
    for (const Cue& cue : cues.all) {
        if (cue.kind != CueKind::SOUND) {
            continue;
        }
        if (const auto found = m_playing.find(cue.number); found != m_playing.end()) {
            Playing& playing = found->second;
            if (playing.volume != cue.volume) {
                m_player.setVolume(playing.id, cue.volume * VOLUME_NORMAL);
            }
            if (playing.pitch != cue.pitch) {
                m_player.setPitch(playing.id, cue.pitch);
            }
            playing.volume = cue.volume;
            playing.pitch = cue.pitch;
            continue;
        }
        const bool is_new = cue.number > m_last_number && hearing.step - cue.start_step <= static_cast<std::uint32_t>(LATE_SECONDS * hearing.steps_per_second);
        const bool waits = hearing.is_paused && (cue.rider || cue.vehicle || cue.object || cue.has_place);
        if ((cue.lasts || is_new) && !waits) {
            start(cue, hearing);
        } else if (!cue.lasts && is_new && m_waiting.size() < MOST_WAITING) {
            m_waiting.push_back(cue);
        }
    }
    if (!hearing.is_paused) {
        for (const Cue& cue : std::exchange(m_waiting, {})) {
            start(cue, hearing);
        }
    }
    m_last_number = std::max(m_last_number, cues.last_number);
}

void CueSounds::follow(std::span<const RiderId> listeners, const Places& places) {
    for (const auto& [number, playing] : m_playing) {
        if (playing.vehicle) {
            if (const std::optional<Vec3f> place = places.vehicle(playing.vehicle)) {
                m_player.setPlace(playing.id, isOwn(places, playing.vehicle, {}) ? std::nullopt : place);
            }
            continue;
        }
        if (playing.object) {
            if (const std::optional<Vec3f> place = places.object ? places.object(playing.object) : std::nullopt) {
                m_player.setPlace(playing.id, isOwn(places, {}, playing.object) ? std::nullopt : place);
            }
            continue;
        }
        if (!playing.rider) {
            continue;
        }
        if (std::ranges::find(listeners, playing.rider) != listeners.end()) {
            m_player.setPlace(playing.id, std::nullopt);
        } else if (const std::optional<Vec3f> place = places.rider(playing.rider)) {
            m_player.setPlace(playing.id, place);
        }
    }
}
