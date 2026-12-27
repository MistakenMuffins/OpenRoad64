// Which sounds go with what, where the original has several to choose from: the decomp's src/audio/sound_util.c.
#pragma once

#include <array>
#include <cstdint>
#include <span>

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
    // The same for a sound that has no others beside it.
    PickedSound vary(SoundNumber sound, bool varies);

    Random& random() { return m_random; }
    const Random& random() const { return m_random; }

private:
    Random m_random;
    std::array<int, static_cast<std::size_t>(SoundList::COUNT)> m_last = [] {
        std::array<int, static_cast<std::size_t>(SoundList::COUNT)> none;
        none.fill(-1);
        return none;
    }();
};
