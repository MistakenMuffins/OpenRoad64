// An importer reads the player's own copy of another game and writes ordinary mods, which then load like any other. It brings
// nothing of that game itself. Each has a row in the settings, under "Importers".
#pragma once

#include <atomic>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// Why it can't go on: the key of a text for the player, and a detail for the log.
struct ImportProblem : std::runtime_error {
    ImportProblem(const char* text_key, const std::string& detail) : std::runtime_error(detail), key(text_key) {}
    const char* key;
};
constexpr const char* IMPORT_NOT_THE_GAME = "import.not_the_game";
constexpr const char* IMPORT_DAMAGED = "import.damaged";
constexpr const char* IMPORT_NOT_WRITTEN = "import.not_written";
constexpr const char* IMPORT_CANCELLED = "import.cancelled";

// What the importer tells while it works in a thread of its own.
class ImportProgress {
public:
    float part() const { return m_part; }  // 0 to 1
    void cancel() { m_is_cancelled = true; }
    // Throws if the player has cancelled it.
    void reach(float part) {
        m_part = part;
        if (m_is_cancelled) {
            throw ImportProblem(IMPORT_CANCELLED, "cancelled");
        }
    }

private:
    std::atomic<float> m_part = 0;
    std::atomic<bool> m_is_cancelled = false;
};

struct Importer {
    const char* name;             // of the game, the same in every language
    const char* help_key;
    const char* file_kind_key;    // what to choose, for the file dialog
    const char* file_endings;     // "iso;gcm"
    std::vector<std::string> mods;  // the IDs of those that it makes
    // Writes each mod into a folder with its ID in `output`, which is empty. Throws an ImportProblem.
    void (*run)(const std::filesystem::path& file, const std::filesystem::path& output, ImportProgress& progress);
};
std::span<const Importer> allImporters();

// For the importers: a file of a mod. Makes its folder too.
void writeImported(const std::filesystem::path& path, const std::string& contents);
