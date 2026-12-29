// What the Animation Maker does with an animation: its keys, undo, and the files in a mod's folder. It draws nothing and knows no
// mouse.
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "assets/animation_file.hpp"
#include "assets/assets.hpp"
#include "mods/mod_folders.hpp"

constexpr float FRAME_SECONDS = 1.0f / 30;  // keys are at such times
float toFrame(float seconds);

std::optional<std::size_t> keyAt(const AnimationFile& animation, float seconds);
std::optional<float> keyBeside(const AnimationFile& animation, float seconds, int direction);  // the time of the next or the last one

// Each makes a key at that time if there is none. False if there is no room for one more.
bool setTurn(AnimationFile& animation, std::size_t bone, float seconds, const Vec3f& degrees);
bool setMove(AnimationFile& animation, float seconds, const Vec3f& metres);
// A key with all that moves, as it is at that time, and with the bone: if that has no key yet, it gets this turn.
bool addKey(AnimationFile& animation, const Assets& assets, float seconds, std::size_t bone, const Vec3f& turn);
void deleteKey(AnimationFile& animation, std::size_t key);
// Another key at that time goes away.
void moveKey(AnimationFile& animation, std::size_t key, float seconds);
bool putKey(AnimationFile& animation, AnimationFile::Key key, float seconds);
// From here on the bone does what he does anyway, or what it does in the animation of the game.
void freeBone(AnimationFile& animation, std::size_t bone);
void mirror(AnimationFile& animation);
void setLength(AnimationFile& animation, float seconds);  // never shorter than up to the last key

// When the game makes the movement by itself.
enum class MovementUse { SCRIPTS, TAUNTS, FINISHES };  // SCRIPTS: only when a script says so
constexpr int MOVEMENT_USE_COUNT = 3;

// One animation that is worked on, and the mod that it goes into. Each change is a step for undo.
class MovementDocument {
public:
    static constexpr const char* FIRST_MOD = "my_animations";
    static constexpr const char* FIRST_NAME = "movement";

    explicit MovementDocument(std::filesystem::path mods);  // the folder with all mods

    const AnimationFile& animation() const { return m_animation; }
    std::uint32_t revision() const { return m_revision; }  // another one after every change
    void change(AnimationFile animation);  // a step for undo
    void show(AnimationFile animation);    // while something is moved: no step yet
    bool undo();
    bool redo();

    // The files that can be opened.
    struct Entry {
        std::size_t mod = 0;
        std::string name;
    };
    const std::vector<Entry>& entries() const { return m_entries; }
    std::string entryName(const Entry& entry) const { return m_mods[entry.mod].id + ": " + entry.name; }
    // What isn't saved is lost, here and in begin(). False if something is wrong with the file; problem() says what.
    bool open(std::size_t entry);
    void begin(AnimationFile animation);  // a new one
    const std::string& problem() const { return m_problem; }

    const std::string& mod() const { return m_mods[m_mod].id; }
    void nextMod(int direction);  // to save it there; the last one is new
    const std::string& name() const { return m_name; }  // without "anim_"
    void rename(const std::string& name);
    MovementUse use() const { return m_use; }
    void setUse(MovementUse use) { m_use = use; }
    std::string id() const { return mod() + ":" + m_name; }
    std::string filePath() const;  // in the mod

    bool isSaved() const;
    // Whether save() would write over another animation than the one that was opened.
    bool isNameTaken() const;
    // Whether the mod has a .glb of that name, which would be used instead of ours.
    bool isHidden() const;
    enum class Saved { NOT, YES, WITHOUT_LINES };  // WITHOUT_LINES: the mod's maker has to add them himself
    Saved save();
    // What has to be in the mod for the animation to be used: lines of main.lua, or for people on foot an entry of mod.json.
    std::string lines() const;

private:
    void findMods();
    std::string stateText() const;  // all that save() writes
    std::string replacedId() const;
    bool addLines() const;
    void takeLinesOut() const;
    bool writeReplacing() const;
    MovementUse readUse(const std::string& id) const;

    std::filesystem::path m_folder;
    std::vector<ModFolder> m_mods;  // never empty
    std::vector<Entry> m_entries;
    std::size_t m_mod = 0;
    std::string m_name = FIRST_NAME;
    MovementUse m_use = MovementUse::SCRIPTS;
    AnimationFile m_animation;
    std::string m_saved, m_problem;
    std::string m_opened;           // the ID that is in the file now; empty: none
    std::string m_opened_replaces;  // which of the game's that one replaces
    std::vector<AnimationFile> m_undo, m_redo;
    std::uint32_t m_revision = 1;
};
