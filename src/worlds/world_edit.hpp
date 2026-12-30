// What the World Editor does with a world.json: moving, turning, scaling, copying and deleting what is selected, undo, and
// the file on the disk. It draws nothing and knows no mouse.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "world_file.hpp"

struct EditSelection {
    std::set<std::size_t> props;
    std::optional<std::size_t> road;
    std::set<std::size_t> points;  // of that road; none: all of it
    std::set<std::size_t> zones;
    std::optional<std::size_t> race;
    std::set<std::size_t> race_points;  // of that race; none: all of it

    bool isEmpty() const { return props.empty() && !road && zones.empty() && !race; }
    bool operator==(const EditSelection&) const = default;
};
// Leaves out what isn't in the world any more.
void tidy(EditSelection& selection, const WorldFile& world);

// The height of the ground at that place that comes nearest to `z`, if there is any.
using GroundHeight = std::function<std::optional<float>(float x, float y, float z)>;

// Between all that is selected. Nothing if that is nothing.
std::optional<Vec3f> middleOf(const WorldFile& world, const EditSelection& selection);
// Across the ground everything stays as high above it as it was. `way.z` lifts it: of a road's points it changes the lift.
// `rise`: how much higher the ground is there, if that is known. It tells a bridge from what is below.
void moveSelected(WorldFile& world, const EditSelection& selection, const Vec3f& way, const GroundHeight& ground, float rise = 0);
// Around `middle`; `axis`: length 1. The points of roads only turn about z.
void turnSelected(WorldFile& world, const EditSelection& selection, const Vec3f& middle, const Vec3f& axis, float degrees, const GroundHeight& ground);
// `factors`: along the axes of each prop. A zone's radius takes the larger change of x and y, and its height z.
// With several things their distances from `middle` change too, if all three are the same.
void scaleSelected(WorldFile& world, const EditSelection& selection, const Vec3f& middle, const Vec3f& factors, const GroundHeight& ground);
void deleteSelected(WorldFile& world, EditSelection& selection);  // nothing is selected afterwards
// The copies are selected afterwards. False if there is no room for them; then nothing has changed.
bool copySelected(WorldFile& world, EditSelection& selection);

// One world.json that is worked on. Each change is a step for undo.
class WorldDocument {
public:
    static constexpr const char* FIRST_MOD = "my_world";

    // `mods`: the folder with all mods. Opens the first one that has a world, or begins a new one. Any gameplay mod there can
    // get one.
    explicit WorldDocument(std::filesystem::path mods);

    const WorldFile& world() const { return m_world; }
    std::uint32_t revision() const { return m_revision; }  // another one after every change
    void change(WorldFile world);  // a step for undo
    void show(WorldFile world);    // while something is moved: no step yet
    bool undo();
    bool redo();
    bool canUndo() const { return !m_undo.empty(); }
    bool canRedo() const { return !m_redo.empty(); }

    const std::string& mod() const { return m_mods[m_mod].id; }
    bool isSaved() const { return writeWorld(m_world) == m_saved; }
    bool save();  // false if it can't be done; the log says why
    void openNext(int direction);  // of the gameplay mods, and a new one behind them. What isn't saved is lost
    // It is in a mod that is one file: it can be looked at, but not changed.
    bool isLocked() const { return m_mods[m_mod].packed_world.has_value(); }
    const std::string& problem() const { return m_problem; }  // what is wrong in the file

private:
    struct Place {
        std::string id;
        std::filesystem::path folder;
        bool is_new = false, has_world = false;
        std::optional<std::string> packed_world = {};  // the file's text
    };
    void findMods();
    void open();

    std::filesystem::path m_folder;
    std::vector<Place> m_mods;  // never empty
    std::size_t m_mod = 0;
    WorldFile m_world;
    std::string m_saved, m_problem;
    bool m_is_unreadable = false;  // then nothing is saved over it
    std::vector<WorldFile> m_undo, m_redo;
    std::uint32_t m_revision = 1;
};
