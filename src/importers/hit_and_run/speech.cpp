#include "speech.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <initializer_list>

#include "core/text_id.hpp"

namespace {

constexpr float SHORTEST = 0.2f, LONGEST = 4.5f;  // seconds: a race goes on meanwhile
constexpr float LONGEST_TALK = 7;                 // of those who have nothing shorter
constexpr std::size_t MOST_LINES = 6;             // for each

// Where the two lists of the game call somebody by another name.
constexpr std::array<std::pair<std::string_view, std::string_view>, 7> FOLDERS = {
    {{"ned", "flanders"}, {"skinne", "skinner"}, {"smithe", "smithers"}, {"milhou", "milhouse"}, {"frink", "dr.frink"}, {"grandp", "grampa"}, {"kearne", "kearney"}}};
// Those who only talk with others there. Whatever they say has to do for everything but blows, where they cry as our riders do.
constexpr std::array<std::pair<std::string_view, std::string_view>, 2> ONLY_TALKS = {{{"burns", "_bur_"}, {"hibber", "_hib_"}}};

// The first ones of a kind that he has. "p_": of who is on foot, "d_": in a car, "w_": of who is played, "v_": of a rival.
struct Kind {
    const char* event;
    std::initializer_list<const char*> first, otherwise;
    bool is_long = false;  // whole sentences rather than a yelp
    bool is_blow = false;
};
const std::array<Kind, 11> KINDS = {{
    {"light", {"p_hitbyw", "w_hitbyc"}, {}, false, true},
    {"hard", {"p_hitbyw", "w_hitbyc"}, {}, true, true},
    {"knocked_out", {"p_hitbyc", "v_damage"}, {}, true, true},
    {"crash", {"d_bcrash", "w_bcrash"}, {"p_hitbyc"}},
    {"downs", {"d_aidestroy", "w_aidestroy", "v_hitcar", "d_destroy"}, {"d_break"}},
    {"hits_person", {"d_hitp", "w_hitp"}, {}},
    {"jump", {"d_air", "w_air", "w_longjump"}, {}},
    {"passes", {"w_pass", "v_tail"}, {}},
    {"passed", {"w_passed"}, {"p_nhitbyc"}},
    {"wins", {"w_mvic", "v_mvic"}, {"d_arrive"}},
    {"loses", {"w_mfail", "v_mfail"}, {"d_dcar"}},
}};

// "homer\\p_hitbyw_hom_01.rsd" becomes "sound_homer_p_hitbyw_01": the third part is always the same.
SpokenLine lineOf(const SoundLibrary& library, std::string_view character, const std::string& name) {
    const std::size_t begin = name.find('\\') + 1;
    std::string words = name.substr(begin, name.rfind('.') - begin);
    if (const std::size_t second = words.find('_', words.find('_') + 1), third = words.find('_', second + 1); third != std::string::npos) {
        words.erase(second, third - second);
    }
    std::ranges::replace_if(words, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) == 0; }, '_');
    return {("sound_" + std::string(character) + "_" + words).substr(0, MAX_NAME_LENGTH), name, library.secondsOf(name)};
}

// The shortest or the longest ones, and as many as fit.
void keepBest(std::vector<SpokenLine>& lines, bool are_long, float longest = LONGEST) {
    std::erase_if(lines, [&](const SpokenLine& line) { return line.seconds < SHORTEST || line.seconds > longest; });
    std::ranges::stable_sort(lines, {}, [&](const SpokenLine& line) { return are_long ? -line.seconds : line.seconds; });
    lines.resize(std::min(lines.size(), MOST_LINES));
}

}  // namespace

Speech speechOf(const SoundLibrary& library, std::string_view character) {
    Speech speech;
    if (const auto talks = std::ranges::find(ONLY_TALKS, character, [](const auto& entry) { return entry.first; }); talks != ONLY_TALKS.end()) {
        std::vector<SpokenLine> lines;
        for (const std::string& name : library.namesWith("conversations\\")) {
            if (name.find(talks->second) != std::string::npos) {
                // Their names are longer than an ID can be.
                lines.push_back({"sound_" + std::string(character) + "_talk_" + std::to_string(lines.size() + 1), name, library.secondsOf(name)});
            }
        }
        keepBest(lines, false, LONGEST_TALK);
        for (const Kind& kind : KINDS) {
            if (!lines.empty() && !kind.is_blow) {
                speech[kind.event] = lines;
            }
        }
        return speech;
    }
    const auto other = std::ranges::find(FOLDERS, character, [](const auto& entry) { return entry.first; });
    const std::string folder = std::string(other != FOLDERS.end() ? other->second : character) + "\\";
    const auto linesOf = [&](std::initializer_list<const char*> beginnings, bool are_long) {
        std::vector<SpokenLine> lines;
        for (const char* const beginning : beginnings) {
            for (const std::string& name : library.namesWith(folder + beginning + "_")) {
                lines.push_back(lineOf(library, character, name));
            }
        }
        keepBest(lines, are_long);
        return lines;
    };
    for (const Kind& kind : KINDS) {
        std::vector<SpokenLine> lines = linesOf(kind.first, kind.is_long);
        if (lines.empty()) {
            lines = linesOf(kind.otherwise, kind.is_long);
        }
        if (!lines.empty()) {
            speech[kind.event] = std::move(lines);
        }
    }
    return speech;
}
