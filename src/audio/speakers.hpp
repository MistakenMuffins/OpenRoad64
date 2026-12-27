// Which speakers there are, and how much of a sound goes to each.
#pragma once

#include <array>

#include "game/core/vec.hpp"

constexpr int MOST_CHANNELS = 8;

// What the player chooses; saved by its number.
enum class SpeakerSetup { AUTO, STEREO, HEADPHONES, SURROUND_5_1, SURROUND_7_1 };
constexpr int SPEAKER_SETUP_COUNT = 5;

// AUTO goes by how many channels the device has.
SpeakerSetup knownSetup(SpeakerSetup wanted, int device_channels);
int channelsOf(SpeakerSetup setup);

// One value for each channel, in the order that Windows and SDL have: front left and right, front centre, bass, then at 5.1
// rear left and right, at 7.1 those and side left and right.
using ChannelGains = std::array<float, MOST_CHANNELS>;

// Who hears it, and which way they look. It can be anybody: the player's rider, or one they watch.
struct Listener {
    Vec3f position;
    Vec3f forward = {0, 1, 0};
};

// Of whatever has no place, such as music and what the player's own bike does: the same on the left and on the right.
ChannelGains middleGains();
// Of a sound over there. The gains together are always equally strong. What is very close comes from everywhere in front.
ChannelGains gainsTowards(SpeakerSetup setup, const Listener& listener, const Vec3f& place);

// Where a sound is for the listener: 0 is straight ahead, a quarter turn is to the right. `width` is 0 for what is so close
// that it has no direction, 1 from a few metres on.
struct Bearing {
    float angle = 0;
    float width = 0;
};
Bearing bearingOf(const Listener& listener, const Vec3f& place);

// What a head does to a sound for one of its ears (-1 left, 1 right).
struct EarCue {
    float delay = 0;     // seconds
    float highs = 1;     // how strong high notes are: more than 1 at the near ear, less in the head's shadow
};
EarCue earCue(const Bearing& bearing, int side);
