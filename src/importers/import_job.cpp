#include "import_job.hpp"

#include <algorithm>
#include <exception>
#include <fstream>
#include <system_error>
#include <utility>

#include "debug/log.hpp"

namespace fs = std::filesystem;

namespace {

std::vector<fs::path> filesIn(const fs::path& folder) {
    std::vector<fs::path> files;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(folder)) {
        if (entry.is_regular_file()) {
            files.push_back(fs::relative(entry.path(), folder));
        }
    }
    std::ranges::sort(files);
    return files;
}

std::string textOf(const fs::path& path) {
    const std::u8string text = path.generic_u8string();
    return {text.begin(), text.end()};
}

// Only plain names below the mod's folder: the list lies where anybody can change it.
bool isBelow(const fs::path& path) {
    return !path.empty() && path.is_relative() && !path.has_root_name() && std::ranges::none_of(path, [](const fs::path& part) { return part == ".."; });
}

void removeListed(const fs::path& mod) {
    std::ifstream list(mod / IMPORT_LIST);
    for (std::string line; std::getline(list, line);) {
        const fs::path path(std::u8string(line.begin(), line.end()));
        std::error_code error;
        if (isBelow(path) && fs::is_regular_file(fs::symlink_status(mod / path, error))) {
            fs::remove(mod / path, error);
        }
    }
}

void moveMod(const fs::path& from, const fs::path& to) {
    const std::vector<fs::path> files = filesIn(from);
    std::string list;
    for (const fs::path& file : files) {
        list += textOf(file) + "\n";
    }
    removeListed(to);
    writeImported(to / IMPORT_LIST, list);
    for (const fs::path& file : files) {
        fs::create_directories((to / file).parent_path());
        fs::rename(from / file, to / file);
    }
}

}  // namespace

bool isImported(const Importer& importer, const fs::path& mods) {
    std::error_code error;
    return std::ranges::all_of(importer.mods, [&](const std::string& mod) { return fs::exists(mods / mod / IMPORT_LIST, error); });
}

ImportJob::ImportJob(const Importer& importer, fs::path file, fs::path mods)
    : m_importer(importer), m_file(std::move(file)), m_mods(std::move(mods)), m_thread(&ImportJob::run, this) {}

ImportJob::~ImportJob() {
    cancel();
    m_thread.join();
}

void ImportJob::run() {
    try {
        work();
        LOG_INFO("import", "{} is imported", m_importer.name);
    } catch (const ImportProblem& problem) {
        m_problem_key = problem.key;
        LOG_WARNING("import", "{}: {}", m_importer.name, problem.what());
    } catch (const fs::filesystem_error& problem) {
        m_problem_key = IMPORT_NOT_WRITTEN;
        LOG_ERROR("import", "{}: {}", m_importer.name, problem.code().message());  // its what() has whole paths
    } catch (const std::exception& problem) {
        m_problem_key = IMPORT_DAMAGED;
        LOG_ERROR("import", "{}: {}", m_importer.name, problem.what());
    }
    m_is_over = true;
}

void ImportJob::work() {
    // Beside the mods, not in them: the game may read those meanwhile.
    fs::path output = m_mods;
    output += "_importing";
    // A folder that somebody else has made isn't ours to empty.
    for (const std::string& mod : m_importer.mods) {
        if (fs::exists(m_mods / mod) && !fs::exists(m_mods / mod / IMPORT_LIST)) {
            throw ImportProblem("import.name_taken", "there is another mod in the folder " + mod);
        }
        fs::remove_all(output / mod);
    }
    struct Cleaner {
        const Importer& importer;
        const fs::path& output;
        ~Cleaner() {
            std::error_code error;
            for (const std::string& mod : importer.mods) {
                fs::remove_all(output / mod, error);
            }
            fs::remove(output, error);  // only if nothing else is in it
        }
    } cleaner{m_importer, output};
    m_importer.run(m_file, output, m_progress);
    m_progress.reach(1);
    for (const std::string& mod : m_importer.mods) {
        moveMod(output / mod, m_mods / mod);
    }
}
