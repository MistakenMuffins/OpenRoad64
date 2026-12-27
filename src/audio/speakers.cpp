#include "speakers.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

#include "loudness.hpp"

namespace {

constexpr float PI = std::numbers::pi_v<float>;
constexpr float degrees(float number) { return number * PI / 180; }

enum Channel : int { FRONT_LEFT, FRONT_RIGHT, FRONT_CENTRE, BASS, REAR_LEFT, REAR_RIGHT, SIDE_LEFT, SIDE_RIGHT };

struct Speaker {
    Channel channel;
    float angle;
};
// Once around the listener, from the front to the right. Where they usually stand.
constexpr Speaker SPEAKERS_5_1[] = {
    {FRONT_CENTRE, 0}, {FRONT_RIGHT, degrees(30)}, {REAR_RIGHT, degrees(110)}, {REAR_LEFT, degrees(250)}, {FRONT_LEFT, degrees(330)},
};
constexpr Speaker SPEAKERS_7_1[] = {
    {FRONT_CENTRE, 0},           {FRONT_RIGHT, degrees(30)}, {SIDE_RIGHT, degrees(90)}, {REAR_RIGHT, degrees(150)},
    {REAR_LEFT, degrees(210)},   {SIDE_LEFT, degrees(270)},  {FRONT_LEFT, degrees(330)},
};

constexpr float DIRECTION_FROM = 1.0f, DIRECTION_TO = 6.0f;  // metres: from nowhere to its full direction
constexpr float STEREO_WIDTH = 0.8f;  // with only two speakers nothing is quite silent on one side
constexpr float HEADPHONES_WIDTH = 0.35f;  // an ear hears nearly as much as the other; the rest is earCue()'s
constexpr float HEAD_RADIUS = 0.0875f, SPEED_OF_SOUND = 343.0f;

// Between the two speakers beside the angle, each as strong as it is near.
ChannelGains gainsAround(std::span<const Speaker> speakers, float angle) {
    ChannelGains gains = {};
    for (std::size_t i = 0; i < speakers.size(); i++) {
        const Speaker& from = speakers[i];
        const Speaker& to = speakers[(i + 1) % speakers.size()];
        const float end = to.angle > from.angle ? to.angle : to.angle + 2 * PI;
        if (angle >= from.angle && angle < end) {
            const float part = (angle - from.angle) / (end - from.angle) * PI / 2;
            gains[from.channel] = std::cos(part);
            gains[to.channel] = std::sin(part);
            break;
        }
    }
    return gains;
}

}  // namespace

SpeakerSetup knownSetup(SpeakerSetup wanted, int device_channels) {
    if (wanted != SpeakerSetup::AUTO) {
        return wanted;
    }
    return device_channels >= 8 ? SpeakerSetup::SURROUND_7_1 : device_channels >= 6 ? SpeakerSetup::SURROUND_5_1 : SpeakerSetup::STEREO;
}

int channelsOf(SpeakerSetup setup) { return setup == SpeakerSetup::SURROUND_7_1 ? 8 : setup == SpeakerSetup::SURROUND_5_1 ? 6 : 2; }

ChannelGains middleGains() { return {MIDDLE, MIDDLE}; }

Bearing bearingOf(const Listener& listener, const Vec3f& place) {
    const float x = place.x - listener.position.x, y = place.y - listener.position.y, z = place.z - listener.position.z;
    const float ahead = x * listener.forward.x + y * listener.forward.y;
    const float to_the_right = x * listener.forward.y - y * listener.forward.x;
    const float distance = std::sqrt(x * x + y * y + z * z);
    // Too far away for a number: from the middle, as one "not a number" would silence its sound for ever.
    if ((ahead == 0 && to_the_right == 0) || !std::isfinite(ahead) || !std::isfinite(to_the_right) || !std::isfinite(distance)) {
        return {};
    }
    const float angle = std::atan2(to_the_right, ahead);
    return {angle < 0 ? angle + 2 * PI : angle, std::clamp((distance - DIRECTION_FROM) / (DIRECTION_TO - DIRECTION_FROM), 0.0f, 1.0f)};
}

ChannelGains gainsTowards(SpeakerSetup setup, const Listener& listener, const Vec3f& place) {
    const Bearing bearing = bearingOf(listener, place);
    if (channelsOf(setup) == 2) {
        const float side = std::sin(bearing.angle) * bearing.width * (setup == SpeakerSetup::HEADPHONES ? HEADPHONES_WIDTH : STEREO_WIDTH);  // -1 to 1
        return {std::cos((1 + side) * PI / 4), std::sin((1 + side) * PI / 4)};
    }
    // Shared by strength, not by height: so it stays equally loud on the way.
    ChannelGains gains = setup == SpeakerSetup::SURROUND_7_1 ? gainsAround(SPEAKERS_7_1, bearing.angle) : gainsAround(SPEAKERS_5_1, bearing.angle);
    const ChannelGains close = middleGains();
    for (std::size_t i = 0; i < gains.size(); i++) {
        gains[i] = std::sqrt(bearing.width * gains[i] * gains[i] + (1 - bearing.width) * close[i] * close[i]);
    }
    return gains;
}

// The head as a ball. The way round it is longer to the far ear, and high notes don't get there well. From behind, the outer
// ear shades both sides a little, which is how one hears that something is behind.
EarCue earCue(const Bearing& bearing, int side) {
    const float across = std::sin(bearing.angle) * static_cast<float>(side);  // 1: straight at this ear
    const float turned = std::asin(std::clamp(across, -1.0f, 1.0f));
    constexpr float LATEST = HEAD_RADIUS / SPEED_OF_SOUND * (PI / 2 + 1);
    const float way = HEAD_RADIUS / SPEED_OF_SOUND * (across >= 0 ? 1 - std::sin(turned) : 1 - turned);  // more than to the nearest point
    constexpr float NEAR_HIGHS = 1.5f, FAR_HIGHS = 0.2f, BEHIND_HIGHS = 0.6f;
    const float behind = std::max(-std::cos(bearing.angle), 0.0f);
    const float highs = std::lerp(FAR_HIGHS, NEAR_HIGHS, (across + 1) / 2) * std::lerp(1.0f, BEHIND_HIGHS, behind);
    return {std::min(way, LATEST) * bearing.width, std::lerp(1.0f, highs, bearing.width)};
}
