// The importers' own thread: what lands in the mods folder, and what stays as it was.
#include <chrono>
#include <fstream>
#include <iterator>
#include <thread>

#include "../check_test.hpp"
#include "importers/import_job.hpp"

namespace fs = std::filesystem;

namespace {

std::string g_contents = "first";
bool g_has_extra = true;

void writeMod(const fs::path&, const fs::path& output, ImportProgress& progress) {
    writeImported(output / "test_import" / "mod.json", g_contents);
    if (g_has_extra) {
        writeImported(output / "test_import" / "models" / "old.glb", "old");
    }
    progress.reach(0.5f);
}
void breakDown(const fs::path& file, const fs::path& output, ImportProgress& progress) {
    writeMod(file, output, progress);
    throw ImportProblem(IMPORT_DAMAGED, "broken");
}
void goOnForever(const fs::path&, const fs::path& output, ImportProgress& progress) {
    writeImported(output / "test_import" / "mod.json", "never");
    while (true) {
        progress.reach(0.1f);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

Importer importerWith(decltype(Importer::run) run) { return {"Test", "", "", "", {"test_import"}, run}; }

std::string resultOf(const Importer& importer, const fs::path& mods, bool cancel = false) {
    ImportJob job(importer, "file", mods);
    if (cancel) {
        job.cancel();
    }
    while (!job.isOver()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return job.problemKey();
}

std::string textOf(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

}  // namespace

int main() {
    const fs::path folder = fs::temp_directory_path() / "or64_import_job_test", mods = folder / "mods", mod = mods / "test_import";
    fs::remove_all(folder);
    const Importer good = importerWith(writeMod), bad = importerWith(breakDown), endless = importerWith(goOnForever);

    expect(!isImported(good, mods), "nothing is imported at first");
    expect(resultOf(bad, mods) == IMPORT_DAMAGED && !fs::exists(mod), "a broken import leaves no mod");
    expect(resultOf(good, mods).empty() && textOf(mod / "mod.json") == "first" && isImported(good, mods), "an import that works makes the mod");
    expect(!fs::exists(folder / "mods_importing"), "nothing is left beside the mods");

    writeImported(mod / "world.json", "the player's");
    g_contents = "second";
    g_has_extra = false;
    expect(resultOf(bad, mods) == IMPORT_DAMAGED && textOf(mod / "mod.json") == "first" && fs::exists(mod / "models/old.glb"), "a broken second one changes nothing");
    expect(resultOf(endless, mods, true) == IMPORT_CANCELLED && textOf(mod / "mod.json") == "first", "nor does a cancelled one");
    expect(resultOf(good, mods).empty() && textOf(mod / "mod.json") == "second" && !fs::exists(mod / "models/old.glb"), "a second import replaces all that is its own");
    expect(textOf(mod / "world.json") == "the player's", "and keeps what the player has added");

    writeImported(folder / "outside.txt", "outside");
    writeImported(mod / IMPORT_LIST, "../../outside.txt\n" + (folder / "outside.txt").string() + "\n");
    expect(resultOf(good, mods).empty() && textOf(folder / "outside.txt") == "outside", "a changed list can't remove files elsewhere");

    fs::remove(mod / IMPORT_LIST);
    writeImported(mod / "mod.json", "of somebody else");
    expect(resultOf(good, mods) == "import.name_taken" && textOf(mod / "mod.json") == "of somebody else", "a mod of somebody else isn't touched");
    fs::remove_all(folder);
    return finishTest("import_job_test");
}
