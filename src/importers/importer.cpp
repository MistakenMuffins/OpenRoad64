#include "importer.hpp"

#include <fstream>
#include <system_error>

#include "hit_and_run/hit_and_run.hpp"

std::span<const Importer> allImporters() {
    static const std::vector<Importer> s_importers = {hitAndRunImporter()};
    return s_importers;
}

void writeImported(const std::filesystem::path& path, const std::string& contents) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream file(path, std::ios::binary);
    file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    file.close();
    if (error || !file) {
        throw ImportProblem(IMPORT_NOT_WRITTEN, "can't write " + path.filename().string());
    }
}
