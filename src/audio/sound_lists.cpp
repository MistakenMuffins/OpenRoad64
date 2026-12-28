#include "sound_lists.hpp"

#include <algorithm>
#include <iterator>
#include <numeric>
#include <string>
#include <string_view>

#include "assets/heard_names.hpp"

namespace {

constexpr float MOST_SHIFT = 0.8f;  // semitones

constexpr SoundNumber LAND[] = {SOUND_LAND_1, SOUND_LAND_2, SOUND_LAND_3, SOUND_LAND_4, SOUND_LAND_5};
// The last one is twice as likely.
constexpr SoundNumber CRASH[] = {SOUND_CRASH_LIGHT_1, SOUND_CRASH_LIGHT_2, SOUND_CRASH_LIGHT_3, SOUND_CRASH_LIGHT_4, SOUND_CRASH_LIGHT_5, SOUND_CRASH_1, SOUND_CRASH_1};
constexpr SoundNumber BLOW[] = {SOUND_BLOW_1, SOUND_BLOW_2, SOUND_BLOW_3, SOUND_BLOW_4, SOUND_BLOW_5};
constexpr SoundNumber SMACK[] = {SOUND_SMACK_01, SOUND_SMACK_02, SOUND_SMACK_03, SOUND_SMACK_04, SOUND_SMACK_05, SOUND_SMACK_06, SOUND_SMACK_07, SOUND_SMACK_08,
                                 SOUND_SMACK_09, SOUND_SMACK_10, SOUND_SMACK_11, SOUND_SMACK_12, SOUND_SMACK_13, SOUND_SMACK_14, SOUND_SMACK_15};
constexpr SoundNumber SPRAY[] = {SOUND_SPRAY_1, SOUND_SPRAY_2, SOUND_SPRAY_3, SOUND_SPRAY_4};
constexpr SoundNumber ZAP[] = {SOUND_ZAP_1, SOUND_ZAP_2, SOUND_ZAP_3, SOUND_ZAP_4};
constexpr SoundNumber SWING[] = {SOUND_SWING_1, SOUND_SWING_2, SOUND_SWING_3, SOUND_SWING_4};
constexpr SoundNumber WRECKED[] = {SOUND_WRECKED_1, SOUND_WRECKED_2, SOUND_WRECKED_3, SOUND_WRECKED_4};
constexpr SoundNumber BUSTED[] = {SOUND_BUSTED_MALE_1, SOUND_BUSTED_MALE_2, SOUND_BUSTED_MALE_3, SOUND_BUSTED_MALE_4, SOUND_BUSTED_FEMALE_1, SOUND_BUSTED_FEMALE_2};
constexpr SoundNumber BUSTED_MALE[] = {SOUND_BUSTED_MALE_1, SOUND_BUSTED_MALE_2, SOUND_BUSTED_MALE_3, SOUND_BUSTED_MALE_4};
constexpr SoundNumber BUSTED_FEMALE[] = {SOUND_BUSTED_FEMALE_1, SOUND_BUSTED_FEMALE_1, SOUND_BUSTED_FEMALE_2, SOUND_BUSTED_FEMALE_2, SOUND_BUSTED_FEMALE_3};

constexpr SoundNumber SPORT_MALE_LIGHT[] = {SOUND_CRY_SPORT_MALE_LIGHT_1, SOUND_CRY_SPORT_MALE_LIGHT_2, SOUND_CRY_SPORT_MALE_LIGHT_3, SOUND_CRY_SPORT_MALE_LIGHT_4,
                                            SOUND_CRY_SPORT_MALE_LIGHT_5};
constexpr SoundNumber SPORT_MALE_HARD[] = {SOUND_CRY_SPORT_MALE_HARD_1, SOUND_CRY_SPORT_MALE_HARD_2, SOUND_CRY_SPORT_MALE_HARD_3,
                                           SOUND_CRY_SPORT_MALE_HARD_4, SOUND_CRY_SPORT_MALE_HARD_5, SOUND_CRY_SPORT_MALE_HARD_6};
constexpr SoundNumber SPORT_MALE_KO[] = {SOUND_CRY_SPORT_MALE_KO_1, SOUND_CRY_SPORT_MALE_KO_2, SOUND_CRY_SPORT_MALE_KO_3, SOUND_CRY_SPORT_MALE_KO_4,
                                         SOUND_CRY_SPORT_MALE_KO_5, SOUND_CRY_SPORT_MALE_KO_6, SOUND_CRY_SPORT_MALE_KO_7};
constexpr SoundNumber SPORT_FEMALE_LIGHT[] = {SOUND_CRY_SPORT_FEMALE_LIGHT_1, SOUND_CRY_SPORT_FEMALE_LIGHT_2, SOUND_CRY_SPORT_FEMALE_LIGHT_3, SOUND_CRY_SPORT_FEMALE_LIGHT_4,
                                              SOUND_CRY_SPORT_FEMALE_LIGHT_5, SOUND_CRY_SPORT_FEMALE_LIGHT_6, SOUND_CRY_SPORT_FEMALE_LIGHT_7};
constexpr SoundNumber SPORT_FEMALE_HARD[] = {SOUND_CRY_SPORT_FEMALE_HARD_01, SOUND_CRY_SPORT_FEMALE_HARD_02, SOUND_CRY_SPORT_FEMALE_HARD_03, SOUND_CRY_SPORT_FEMALE_HARD_04,
                                             SOUND_CRY_SPORT_FEMALE_HARD_05, SOUND_CRY_SPORT_FEMALE_HARD_06, SOUND_CRY_SPORT_FEMALE_HARD_07, SOUND_CRY_SPORT_FEMALE_HARD_08,
                                             SOUND_CRY_SPORT_FEMALE_HARD_09, SOUND_CRY_SPORT_FEMALE_HARD_10};
constexpr SoundNumber SPORT_FEMALE_KO[] = {SOUND_CRY_SPORT_FEMALE_KO_1, SOUND_CRY_SPORT_FEMALE_KO_2, SOUND_CRY_SPORT_FEMALE_KO_3};
constexpr SoundNumber CRUISER_MALE_LIGHT[] = {SOUND_CRY_CRUISER_MALE_LIGHT_01, SOUND_CRY_CRUISER_MALE_LIGHT_02, SOUND_CRY_CRUISER_MALE_LIGHT_03, SOUND_CRY_CRUISER_MALE_LIGHT_04,
                                              SOUND_CRY_CRUISER_MALE_LIGHT_05, SOUND_CRY_CRUISER_MALE_LIGHT_06, SOUND_CRY_CRUISER_MALE_LIGHT_07, SOUND_CRY_CRUISER_MALE_LIGHT_08,
                                              SOUND_CRY_CRUISER_MALE_LIGHT_09, SOUND_CRY_CRUISER_MALE_LIGHT_10, SOUND_CRY_CRUISER_MALE_LIGHT_11, SOUND_CRY_CRUISER_MALE_LIGHT_12};
constexpr SoundNumber CRUISER_MALE_HARD[] = {SOUND_CRY_CRUISER_MALE_HARD_1, SOUND_CRY_CRUISER_MALE_HARD_2, SOUND_CRY_CRUISER_MALE_HARD_3,
                                             SOUND_CRY_CRUISER_MALE_HARD_4, SOUND_CRY_CRUISER_MALE_HARD_5, SOUND_CRY_CRUISER_MALE_HARD_6};
constexpr SoundNumber CRUISER_MALE_KO[] = {SOUND_CRY_CRUISER_MALE_KO_1, SOUND_CRY_CRUISER_MALE_KO_2, SOUND_CRY_CRUISER_MALE_KO_3, SOUND_CRY_CRUISER_MALE_KO_4};
constexpr SoundNumber CRUISER_FEMALE_LIGHT[] = {SOUND_CRY_CRUISER_FEMALE_LIGHT_1, SOUND_CRY_CRUISER_FEMALE_LIGHT_2, SOUND_CRY_CRUISER_FEMALE_LIGHT_3};
constexpr SoundNumber CRUISER_FEMALE_HARD[] = {SOUND_CRY_CRUISER_FEMALE_HARD_1, SOUND_CRY_CRUISER_FEMALE_HARD_2, SOUND_CRY_CRUISER_FEMALE_HARD_3,
                                               SOUND_CRY_CRUISER_FEMALE_HARD_4, SOUND_CRY_CRUISER_FEMALE_HARD_5};
constexpr SoundNumber CRUISER_FEMALE_KO[] = {SOUND_CRY_CRUISER_FEMALE_KO_1, SOUND_CRY_CRUISER_FEMALE_KO_2, SOUND_CRY_CRUISER_FEMALE_KO_3,
                                             SOUND_CRY_CRUISER_FEMALE_KO_4, SOUND_CRY_CRUISER_FEMALE_KO_5, SOUND_CRY_CRUISER_FEMALE_KO_6};
// Two of the shouts have their names from the statistics, which use them too.
constexpr SoundNumber SHOUT_COP_MALE[] = {SOUND_COP_MALE_SHOUT_1, SOUND_COP_MALE_SHOUT_2, SOUND_RESISTED_2, SOUND_COP_MALE_SHOUT_4};
constexpr SoundNumber SHOUT_COP_FEMALE[] = {SOUND_RESISTED_1, SOUND_COP_FEMALE_SHOUT_2, SOUND_MOST_WANTED_1, SOUND_COP_FEMALE_SHOUT_4};

// In the order of SoundList.
constexpr std::span<const SoundNumber> LISTS[] = {
    LAND, CRASH, BLOW, SMACK, SPRAY, ZAP, SWING, WRECKED, BUSTED, BUSTED_MALE, BUSTED_FEMALE,
    SPORT_MALE_LIGHT, SPORT_FEMALE_LIGHT, CRUISER_MALE_LIGHT, CRUISER_FEMALE_LIGHT,
    SPORT_MALE_HARD, SPORT_FEMALE_HARD, CRUISER_MALE_HARD, CRUISER_FEMALE_HARD,
    SPORT_MALE_KO, SPORT_FEMALE_KO, CRUISER_MALE_KO, CRUISER_FEMALE_KO,
    SHOUT_COP_MALE, SHOUT_COP_FEMALE,
};
static_assert(std::size(LISTS) == static_cast<std::size_t>(SoundList::COUNT));

static_assert(std::size(SOUND_GROUPS) == std::size(LISTS));

constexpr int SKINS_PER_VOICE = 10;
constexpr int SKIN_COP_MALE_FIRST = 40;
constexpr int SKIN_COP_FEMALE_FIRST = 42;

}  // namespace

std::span<const SoundNumber> soundsOf(SoundList list) { return LISTS[static_cast<std::size_t>(list)]; }

SoundList cryList(Voice voice, Cry cry) {
    const SoundList first = cry == Cry::LIGHT ? SoundList::CRY_LIGHT : cry == Cry::HARD ? SoundList::CRY_HARD : SoundList::CRY_KO;
    return static_cast<SoundList>(static_cast<int>(first) + static_cast<int>(voice));
}

Voice voiceOf(int skin) {
    if (skin >= SKIN_COP_MALE_FIRST) {
        return skin >= SKIN_COP_FEMALE_FIRST ? Voice::SPORT_FEMALE : Voice::CRUISER_MALE;
    }
    return static_cast<Voice>(std::max(skin, 0) / SKINS_PER_VOICE);
}

TextId soundGroupId(SoundList list) { return *TextId::parse(SOUND_GROUPS[static_cast<std::size_t>(list)]); }

std::optional<SoundList> findSoundGroup(const TextId& id) {
    const int number = numberIn(SOUND_GROUPS, id);
    return number >= 0 ? std::optional(static_cast<SoundList>(number)) : std::nullopt;
}

void AddedSounds::add(const TextId& group, const TextId& sound, float weight) {
    groups[group].push_back({static_cast<SoundNumber>(FIRST_ADDED_SOUND + static_cast<int>(ids.size())), weight});
    ids.push_back(sound);
}

const TextId* AddedSounds::find(SoundNumber number) const {
    const int index = static_cast<int>(number) - FIRST_ADDED_SOUND;
    return index >= 0 && index < std::ssize(ids) ? &ids[static_cast<std::size_t>(index)] : nullptr;
}

const std::vector<AddedSounds::Member>* SoundPicker::membersOf(const TextId& group) const {
    const auto found = m_added != nullptr ? m_added->groups.find(group) : std::map<TextId, std::vector<AddedSounds::Member>>::const_iterator();
    return m_added != nullptr && found != m_added->groups.end() ? &found->second : nullptr;
}

std::size_t SoundPicker::pickOne(std::size_t originals, std::span<const AddedSounds::Member> members) {
    if (members.empty()) {
        return static_cast<std::size_t>(RR_randI(m_random, static_cast<int>(originals)));
    }
    const float all = std::accumulate(members.begin(), members.end(), static_cast<float>(originals), [](float sum, const AddedSounds::Member& member) { return sum + member.weight; });
    float left = RR_randF(m_random, all);
    if (left < static_cast<float>(originals)) {
        return static_cast<std::size_t>(left);
    }
    left -= static_cast<float>(originals);
    std::size_t number = 0;
    while (number + 1 < members.size() && left >= members[number].weight) {
        left -= members[number++].weight;
    }
    return originals + number;
}

PickedSound SoundPicker::pick(SoundList list, bool varies) {
    static const std::vector<TextId> GROUPS = [] {
        std::vector<TextId> groups;
        for (std::size_t i = 0; i < std::size(LISTS); i++) {
            groups.push_back(soundGroupId(static_cast<SoundList>(i)));
        }
        return groups;
    }();
    const std::span<const SoundNumber> sounds = soundsOf(list);
    const std::vector<AddedSounds::Member>* const added = m_added != nullptr ? membersOf(GROUPS[static_cast<std::size_t>(list)]) : nullptr;
    const std::span<const AddedSounds::Member> members = added != nullptr ? std::span(*added) : std::span<const AddedSounds::Member>();
    const auto pickAny = [&] {
        const std::size_t number = pickOne(sounds.size(), members);
        return number < sounds.size() ? sounds[number] : members[number - sounds.size()].number;
    };
    int& last = m_last[static_cast<std::size_t>(list)];
    SoundNumber sound = pickAny();
    // Every list has at least two that are different. With a mod's that comes nearly always it may take long, so not for ever.
    for (int tries = 0; varies && sound == last && (members.empty() || tries < 20); tries++) {
        sound = pickAny();
    }
    last = sound;
    return vary(sound, varies);
}

std::optional<SoundNumber> SoundPicker::pick(const TextId& group) {
    const std::vector<AddedSounds::Member>* const members = membersOf(group);
    return members != nullptr && !members->empty() ? std::optional((*members)[pickOne(0, *members)].number) : std::nullopt;
}

PickedSound SoundPicker::vary(SoundNumber sound, bool varies) { return {sound, varies ? RR_randF(m_random, 2 * MOST_SHIFT) - MOST_SHIFT : 0.0f}; }
