#include "rider_tables.hpp"

#include <format>
#include <map>

#include "ride_tuning.hpp"

namespace {

// The tables of the decomp's src/ai/racer_profiles.c, drive_styles.c, fight_styles.c, pace_styles.c and gang.c, as in
// ride_tuning.cpp.
constexpr std::int64_t DATA_ADDRESS = 0x7FFFF400;
constexpr std::int64_t GANG_ORDER = 0x800A222C - DATA_ADDRESS;    // g_gang_order
constexpr std::int64_t GANG_RELATION = 0x800A234C - DATA_ADDRESS;  // g_gang_relation
constexpr std::int64_t FIGHT_STYLES = 0x800A24F0 - DATA_ADDRESS;  // g_fight_styles
constexpr std::int64_t FIGHT_STYLE_SIZE = 0xBC;
constexpr int FIGHT_STYLE_COUNT = 21;
constexpr std::int64_t PROFILES = 0x800A3460 - DATA_ADDRESS;      // g_racer_profiles
constexpr std::int64_t PROFILE_SIZE = 0x10;
constexpr int PROFILE_COUNT = 146;                                // the last one only marks the end
constexpr std::int64_t DRIVE_STYLES = 0x800A3D80 - DATA_ADDRESS;  // g_drive_styles
constexpr std::int64_t DRIVE_STYLE_SIZE = 0x34;
constexpr int DRIVE_STYLE_COUNT = 26;
constexpr std::int64_t PACE_STYLES = 0x800A4310 - DATA_ADDRESS;   // g_pace_styles
constexpr std::int64_t PACE_STYLE_SIZE = 0x30;
constexpr int PACE_STYLE_COUNT = 27;

constexpr std::size_t LONGEST_NAME = 12;  // RR_cpuPickRiders cuts them off there

void check(bool is_right, const char* what) {
    if (!is_right) {
        throw DamagedData(what);
    }
}

TextId base(const std::string& name) { return *TextId::parse("base:" + name); }

// The original numbers the styles by sevens: five for each level, the best rider's first, and then two others.
TextId levelStyleId(const char* kind, int first, int number) {
    constexpr int EACH_LEVEL = 7;
    constexpr int LEVELS = 5;
    const int level = (number - first) / EACH_LEVEL;
    return base(level < LEVELS ? std::format("{}_level_{}_{}", kind, level + 1, (number - first) % EACH_LEVEL + 1) : std::format("{}_unused", kind));
}

DriveStyle driveStyle(RomReader& reader) {
    DriveStyle style;
    style.steer_stiffness = reader.f32();
    style.max_error = reader.f32();
    style.grip_bonus = reader.f32();
    style.slide_bonus = reader.f32();
    style.corner_grip = reader.f32();
    style.brake_grip = reader.f32();
    style.front_slip_limit = reader.f32();
    style.rear_slip_limit = reader.f32();
    style.edge_margin = reader.f32();
    style.dodge_stiffness = reader.f32();
    style.gap_stiffness = reader.f32();
    style.ignored_traffic = reader.s32();
    check(style.ignored_traffic > 0, "a way of driving that divides by nothing");
    return style;
}

FightStyle fightStyle(RomReader& reader) {
    FightStyle style;
    style.target_time = reader.f32();
    style.decide_delay_min = reader.f32();
    style.decide_delay_max = reader.f32();
    style.attack_delay_min = reader.f32();
    style.attack_delay_max = reader.f32();
    style.main_chance = reader.f32();
    style.main_range = reader.f32();
    style.main_side = reader.f32();
    style.near_chance = reader.f32();
    style.near_range = reader.f32();
    style.near_side = reader.f32();
    style.close_range = reader.f32();
    style.close_in = reader.f32();
    style.behind_chance = reader.f32();
    style.usual_chance = reader.f32();
    style.own_gang_chance = reader.f32();
    style.rival_gang_chance = reader.f32();
    style.second_gang_chance = reader.f32();
    style.second_rival_chance = reader.f32();
    style.solo_chance = reader.f32();
    style.solo_rival_chance = reader.f32();
    style.police_chance = reader.f32();
    style.no_gang_chance = reader.f32();
    style.player_chance = reader.f32();
    style.computer_chance = reader.f32();
    style.react_delay = reader.f32();
    style.bumped_grudge = reader.f32();
    style.attacked_grudge = reader.f32();
    style.hit_grudge = reader.f32();
    style.knocked_out_grudge = reader.f32();
    style.ever_bumped_grudge = reader.f32();
    style.ever_attacked_grudge = reader.f32();
    style.ever_hit_grudge = reader.f32();
    style.knockouts_grudge = reader.f32();
    style.gang_attacked_grudge = reader.f32();
    style.gang_hit_grudge = reader.f32();
    style.gang_knocked_out_grudge = reader.f32();
    style.gang_ever_attacked_grudge = reader.f32();
    style.gang_ever_hit_grudge = reader.f32();
    style.gang_knockouts_grudge = reader.f32();
    style.special_progress = reader.f32();
    style.special_chance = reader.f32();
    style.win_taunt_chance = reader.f32();
    style.taunt_delay = reader.f32();
    style.taunt_chance = reader.f32();
    style.taunt_gap = reader.f32();
    return style;
}

PaceStyle paceStyle(RomBytes rom, RomReader& reader) {
    PaceStyle style;
    style.ahead_throttle = reader.f32();
    style.ahead_throttle_range = reader.f32();
    style.ahead_throttle_gap = reader.f32();
    style.ahead_speed = reader.f32();
    style.ahead_speed_range = reader.f32();
    style.ahead_speed_gap = reader.f32();
    style.rubber_band_scale = reader.f32();
    style.throttle = reader.f32();
    style.pack_length_min = reader.f32();
    style.pack_length_max = reader.f32();
    RomReader places(rom, reader.u32() - DATA_ADDRESS);
    for (float& place : style.pack_places) {
        place = places.f32();
    }
    return style;
}

// The numbers of the profiles' types: PROFILE_TYPE_ in the decomp's include/constants.h.
struct RiderGroup {
    std::optional<RaceLevel> level;
    const char* name;
};
RiderGroup riderGroup(int type) {
    constexpr int FIRST_PLAYER = 8;
    constexpr int COUNT = 12;
    static constexpr RiderGroup GROUPS[] = {
        {RaceLevel::LEVEL_1, "level_1"}, {RaceLevel::LEVEL_2, "level_2"}, {RaceLevel::LEVEL_3, "level_3"},   {RaceLevel::LEVEL_4, "level_4"},
        {RaceLevel::LEVEL_5, "level_5"}, {RaceLevel::SCOOTER, "scooter"}, {RaceLevel::INSANITY, "insanity"},
    };
    check(type >= 1 && type < COUNT, "a rider of a race that doesn't exist");
    return type < FIRST_PLAYER ? GROUPS[type - 1] : RiderGroup{std::nullopt, "player"};
}

constexpr const char* GANG_NAMES[GANG_COUNT] = {"nobody", "thrashers", "thrashers_2", "rumblers", "rumblers_2", "solo_thrasher", "solo_rumbler", "police", "none"};

Gang gang(int number) {
    check(number >= 0 && number < GANG_COUNT, "a gang that doesn't exist");
    return static_cast<Gang>(number);
}

Weapon weapon(int number) {
    check(number > 0 && number < WEAPON_COUNT, "a weapon that doesn't exist");
    return static_cast<Weapon>(number);
}

RiderProfile riderProfile(RomBytes rom, RomReader& reader, const RiderGroup& group) {
    RiderProfile profile;
    const std::array<std::int64_t, 2> names = {reader.u32() - DATA_ADDRESS, reader.u32() - DATA_ADDRESS};
    for (std::size_t i = 0; i < names.size(); i++) {
        profile.names[i] = RomReader(rom, names[i]).text(LONGEST_NAME);
    }
    reader.skip(1);
    profile.level = group.level;
    profile.gang = gang(reader.u8());
    profile.bike = bikeId(reader.u8());
    check(!profile.bike.empty(), "a rider without a bike");
    profile.skin = reader.u8();
    profile.weapon = weapon(reader.u8());
    profile.drive = driveStyleId(reader.s8());
    profile.fight = fightStyleId(reader.s8());
    profile.pace = paceStyleId(reader.s8());
    return profile;
}

}  // namespace

TextId driveStyleId(int number) { return levelStyleId("drive", 10, number); }

TextId fightStyleId(int number) { return base(std::format("fight_{}", number)); }

TextId paceStyleId(int number) {
    constexpr int POLICE = 11;
    return number == POLICE ? base("pace_police") : levelStyleId("pace", POLICE + 1, number);
}

RiderTables convertRiderTables(RomBytes rom) {
    RiderTables tables;
    for (int i = 0; i < DRIVE_STYLE_COUNT; i++) {
        RomReader reader(rom, DRIVE_STYLES + i * DRIVE_STYLE_SIZE);
        const int number = reader.s32();
        tables.drive_styles.add(driveStyleId(number), driveStyle(reader));
    }
    for (int i = 0; i < FIGHT_STYLE_COUNT; i++) {
        RomReader reader(rom, FIGHT_STYLES + i * FIGHT_STYLE_SIZE);
        const int number = reader.s32();
        tables.fight_styles.add(fightStyleId(number), fightStyle(reader));
    }
    for (int i = 0; i < PACE_STYLE_COUNT; i++) {
        RomReader reader(rom, PACE_STYLES + i * PACE_STYLE_SIZE);
        const int number = reader.s32();
        tables.pace_styles.add(paceStyleId(number), paceStyle(rom, reader));
    }
    std::map<std::string, int> counts;
    for (int i = 0; i < PROFILE_COUNT - 1; i++) {
        constexpr std::int64_t TYPE = 8;  // behind the names
        const std::int64_t entry = PROFILES + i * PROFILE_SIZE;
        const RiderGroup group = riderGroup(RomReader(rom, entry + TYPE).u8());
        RomReader reader(rom, entry);
        RiderProfile profile = riderProfile(rom, reader, group);
        const std::string name = group.level ? std::format("rider_{}_{}", group.name, GANG_NAMES[static_cast<int>(profile.gang)]) : "rider_player";
        tables.profiles.add(base(std::format("{}_{}", name, ++counts[name])), std::move(profile));
    }
    RomReader order(rom, GANG_ORDER);
    for (int i = 0; i < GANG_COUNT; i++) {
        for (Gang& entry : tables.gang_order[static_cast<std::size_t>(i)]) {
            // The row of UNKNOWN names no gang at all, and nothing reads it.
            const int number = order.s32();
            entry = i == 0 ? Gang::UNKNOWN : gang(number);
        }
    }
    RomReader relation(rom, GANG_RELATION);
    for (auto& row : tables.gang_relations) {
        for (GangRelation& entry : row) {
            const int number = relation.s32();
            check(number >= 0 && number < GANG_RELATION_COUNT, "gangs that are nothing to each other");
            entry = static_cast<GangRelation>(number);
        }
    }
    return tables;
}
