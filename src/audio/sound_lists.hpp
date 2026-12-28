// Which sounds go with what, where the original has several to choose from: the decomp's src/audio/sound_util.c.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "assets/asset_names.hpp"
#include "game/core/random.hpp"

enum class SoundList {
    LAND,    // wheels come down
    CRASH,
    BLOW,    // lands on a rider
    SMACK,   // on a pedestrian, and in the statistics
    SPRAY,
    ZAP,
    SWING,
    WRECKED,
    BUSTED,  // by a policeman or a policewoman
    BUSTED_MALE,
    BUSTED_FEMALE,
    // The cries of each voice, by how bad it was, in the order of Voice. Then what the police shout.
    CRY_LIGHT,
    CRY_HARD = CRY_LIGHT + 4,
    CRY_KO = CRY_HARD + 4,
    SHOUT_COP_MALE = CRY_KO + 4,
    SHOUT_COP_FEMALE,
    COUNT,
};

enum class Voice { SPORT_MALE, SPORT_FEMALE, CRUISER_MALE, CRUISER_FEMALE };
enum class Cry { LIGHT, HARD, KO };

std::span<const SoundNumber> soundsOf(SoundList list);
SoundList cryList(Voice voice, Cry cry);
// Of who wears a skin (SKIN_..., 0 to 44): policemen have the voice of the men on cruisers, policewomen of the women on sport bikes.
Voice voiceOf(int skin);

// For mods: "base:crash_sounds", "base:sport_man_hard_cries".
TextId soundGroupId(SoundList list);
std::optional<SoundList> findSoundGroup(const TextId& id);

// What mods add to these lists, and to groups of their own.
constexpr int FIRST_ADDED_SOUND = 100'000;
struct AddedSounds {
    struct Member {
        SoundNumber number;  // FIRST_ADDED_SOUND and so on, one for each of `ids`
        float weight = 1;    // how often it comes; each of the original's has 1
    };
    std::vector<TextId> ids;
    std::map<TextId, std::vector<Member>> groups;

    void add(const TextId& group, const TextId& sound, float weight);
    const TextId* find(SoundNumber number) const;  // null for the original's
};

struct PickedSound {
    SoundNumber number;
    float pitch = 0;  // semitones, on top of what the game wants
};

// Picks one of a list. Its random numbers are its own: sounds never change a race.
class SoundPicker {
public:
    explicit SoundPicker(std::uint32_t seed = 1) : m_random{seed} {}

    // With `varies` never the same one twice in a row, and each a little higher or lower. Without: as the original does it.
    PickedSound pick(SoundList list, bool varies);
    // One of a mod's own group; nothing if there is none.
    std::optional<SoundNumber> pick(const TextId& group);
    // The same for a sound that has no others beside it.
    PickedSound vary(SoundNumber sound, bool varies);

    // From now on theirs are picked too. They have to stay; null: only the original's.
    void useAdded(const AddedSounds* added) { m_added = added; }
    Random& random() { return m_random; }
    const Random& random() const { return m_random; }

private:
    const std::vector<AddedSounds::Member>* membersOf(const TextId& group) const;
    // Of so many originals, then the members: which one.
    std::size_t pickOne(std::size_t originals, std::span<const AddedSounds::Member> members);

    Random m_random;
    const AddedSounds* m_added = nullptr;
    std::array<int, static_cast<std::size_t>(SoundList::COUNT)> m_last = [] {
        std::array<int, static_cast<std::size_t>(SoundList::COUNT)> none;
        none.fill(-1);
        return none;
    }();
};
