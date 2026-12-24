#include "track.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include "rom_mesh.hpp"

namespace {

// The count, then the tracks (RouteList and Route in the decomp's path.h).
constexpr std::int64_t TRACKS = 4;
constexpr std::int64_t TRACK_SIZE = 0x4C;
constexpr std::size_t TITLE_SIZE = 0x18;
constexpr int ROAD_COUNT = 24;
constexpr int NO_MORE_ROADS = 0xFF;

TrackPlace readPlace(RomReader& reader) {
    const Vec3f place = readVec3(reader);
    return {place.x, place.y, place.z};
}

}  // namespace

int countTracks(RomBytes list) {
    return RomReader(list).s32();
}

Track convertTrack(RomBytes list, int number) {
    RomReader reader(romPart(list, TRACKS + number * TRACK_SIZE, TRACK_SIZE));
    Track track;
    track.title = reader.text(TITLE_SIZE);
    if (track.title.empty() || std::any_of(track.title.begin(), track.title.end(), [](char c) { return c < ' ' || c > '~'; })) {
        throw DamagedData("a track without a name");
    }
    reader.skip(4);
    bool is_over = false;
    for (int i = 0; i < ROAD_COUNT; i++) {
        const int road = reader.u8();
        is_over |= road == NO_MORE_ROADS;
        if (!is_over) {
            track.road_ends.push_back(road);
        }
    }
    track.start = readPlace(reader);
    track.finish = readPlace(reader);
    return track;
}
