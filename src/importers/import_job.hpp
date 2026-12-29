// Runs an importer in a thread of its own. The mods are made in a folder beside the mods and only moved there once all are
// complete, so an import that fails or is cancelled changes nothing.
#pragma once

#include <filesystem>
#include <string>
#include <thread>

#include "importer.hpp"

// In each mod's folder: which of its files are ours. When it is imported again only these are replaced, so what the player has
// added, such as with the World Editor, stays.
constexpr const char* IMPORT_LIST = "imported.txt";

bool isImported(const Importer& importer, const std::filesystem::path& mods);

class ImportJob {
public:
    ImportJob(const Importer& importer, std::filesystem::path file, std::filesystem::path mods);
    ~ImportJob();  // cancels it and waits for its end
    ImportJob(const ImportJob&) = delete;
    ImportJob& operator=(const ImportJob&) = delete;

    const Importer& importer() const { return m_importer; }
    float part() const { return m_progress.part(); }
    void cancel() { m_progress.cancel(); }
    bool isOver() const { return m_is_over; }
    const std::string& problemKey() const { return m_problem_key; }  // once it is over; empty if all went well

private:
    void run();
    void work();

    const Importer& m_importer;
    std::filesystem::path m_file, m_mods;
    ImportProgress m_progress;
    std::string m_problem_key;
    std::atomic<bool> m_is_over = false;
    std::thread m_thread;  // last, so that it starts when the rest is there
};
