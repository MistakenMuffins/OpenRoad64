// Runs the first importer without the program: import_game FILE MODS_FOLDER
#include <chrono>
#include <cstdio>
#include <thread>

#include "importers/import_job.hpp"

int main(int count, char** words) {
    if (count != 3) {
        std::puts("import_game FILE MODS_FOLDER");
        return 1;
    }
    const auto start = std::chrono::steady_clock::now();
    ImportJob job(allImporters().front(), words[1], words[2]);
    while (!job.isOver()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - start;
    std::printf("%s after %.1f s\n", job.problemKey().empty() ? "done" : job.problemKey().c_str(), seconds.count());
    return job.problemKey().empty() ? 0 : 1;
}
