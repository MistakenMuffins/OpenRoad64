// The viewer's list of names: reading, searching, and changing it with the sources. Changes are only
// made in a small copy of its own, in the folder that the test is started in.
#include "viewer/asset_list.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

#include "../check_test.hpp"

namespace fs = std::filesystem;

namespace {

const fs::path FOLDER = fs::current_path() / "asset_list_test_files";
const fs::path LIST = FOLDER / "src/assets/asset_names.inc";
const fs::path NAMES_FILE = FOLDER / "asset_names.txt";

void write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string read(const fs::path& path) {
    std::ostringstream text;
    text << std::ifstream(path, std::ios::binary).rdbuf();
    return text.str();
}

// With both kinds of line endings, and a last line without any.
const std::string LIST_TEXT =
    "// MODEL_BLIMP is a \"guess\"\n"
    "MODEL(281, MODEL_BLIMP, \"blimp01.bmp\")\r\n"
    "MODEL(288, MODEL_WINDSURFER, \"sailboat03.bmp\")  // likely\r\n"
    "\n"
    "SPRITE(30, SPRITE_FACE_30, \"\")  // guess\n"
    "MODEL(7, MODEL_DOG, \"dog1.bmp\")  // the brown one\n"
    "TRACK(0, TRACK_MILK_RUN, \"Milk Run\")";
const std::string CODE_TEXT =
    "show(MODEL_WINDSURFER);  // MODEL_WINDSURFER\r\n"
    "MODEL_WINDSURFER_2, OLD_MODEL_WINDSURFER, xMODEL_WINDSURFER\n"
    "MODEL_WINDSURFER";
const std::string TEST_TEXT = "expect(MODEL_WINDSURFER);\n";

void makeSources() {
    fs::remove_all(FOLDER);
    write(LIST, LIST_TEXT);
    write(FOLDER / "src/game/code.cpp", CODE_TEXT);
    write(FOLDER / "tests/code_test.cpp", TEST_TEXT);
    write(FOLDER / "src/game/other.hpp", "enum { MODEL_SIZE = 5 };\r\n");
    write(FOLDER / "src/notes.md", "MODEL_WINDSURFER\n");
    write(FOLDER / "build/code.cpp", "MODEL_WINDSURFER\n");
}

bool isUnchanged() {
    return read(LIST) == LIST_TEXT && read(FOLDER / "src/game/code.cpp") == CODE_TEXT && read(FOLDER / "tests/code_test.cpp") == TEST_TEXT;
}

std::string replaced(std::string text, const std::string& what, const std::string& with) {
    const std::size_t at = text.find(what);
    return at == std::string::npos ? "not found" : text.replace(at, what.size(), with);
}

void testLines() {
    const auto blimp = readListLine("MODEL(281, MODEL_BLIMP, \"blimp01.bmp\")");
    expect(blimp && blimp->kind == AssetKind::MODEL && blimp->number == 281 && blimp->name == "MODEL_BLIMP" &&
               blimp->original_name == "blimp01.bmp" && blimp->mark == NameMark::SURE, "a line is read");
    const auto odd = readListLine("  SPRITE( 5 ,SPRITE_A , \"a, (b).bmp\")  // guess\r");
    expect(odd && odd->number == 5 && odd->name == "SPRITE_A" && odd->original_name == "a, (b).bmp" && odd->mark == NameMark::GUESS,
           "also with odd spaces and signs");
    expect(readListLine("TEXTURE(1, TEXTURE_B, \"\")  // likely")->mark == NameMark::LIKELY, "and its mark");
    bool is_nothing = true;
    for (const char* const line : {"", "// MODEL(1, MODEL_A, \"\")", "MODEL", "MODEL(", "MODEL(1)", "MODEL(x, MODEL_A, \"\")", "MODEL(1, MODEL_A)",
                                   "NOISE(1, NOISE_A, \"\")", "MODEL(1, MODEL_A, \")", "\")(MODEL,"}) {
        is_nothing &= !readListLine(line);
    }
    expect(is_nothing, "anything else isn't an asset");
}

void testWords() {
    std::string text = "A_1 A_10 XA_1 (A_1)A_1,A_1";
    expect(replaceWord(text, "A_1", "LONGER") == 4 && text == "LONGER A_10 XA_1 (LONGER)LONGER,LONGER", "only whole words are replaced");
    expect(replaceWord(text, "NOT_THERE", "x") == 0, "none is fine");
}

void testRealList() {
    const AssetList list(PORT_FOLDER, NAMES_FILE);
    bool is_same = list.hasSources() && list.all().size() == assetNames().size();
    int unsure = 0;
    int bad_names = 0;
    for (const ListedAsset& asset : list.all()) {
        is_same &= asset.mark != NameMark::UNKNOWN;
        unsure += asset.mark != NameMark::SURE;
        // With another number a name is only refused for being taken.
        bad_names += list.nameProblem({asset.kind, -1, "", "", {}}, asset.name) != "viewer.name.taken";
    }
    expect(is_same, "every asset of the program is found in the port's list");
    expect(bad_names == 0, "every name there keeps to the rules");
    expect(static_cast<int>(list.find({AssetKind::MODEL, true, ""}).size() + list.find({AssetKind::TEXTURE, true, ""}).size() +
                            list.find({AssetKind::SPRITE, true, ""}).size()) == unsure, "the filter shows exactly the unsure ones");
    std::printf("      %d names, %d unsure\n", static_cast<int>(list.all().size()), unsure);
}

void testFilter() {
    const ListedAsset cow = {AssetKind::MODEL, 0, "MODEL_COW_BROWN", "brown_cow_grazing.bm", NameMark::LIKELY};
    expect(matches(cow, {AssetKind::MODEL, false, ""}) && !matches(cow, {AssetKind::TEXTURE, false, ""}), "the kind counts");
    expect(matches(cow, {AssetKind::MODEL, false, "cow"}) && matches(cow, {AssetKind::MODEL, false, "GRAZ"}), "parts of both names, in any case");
    expect(matches(cow, {AssetKind::MODEL, false, " brown  cow "}) && !matches(cow, {AssetKind::MODEL, false, "cow white"}), "all parts have to be there");
    ListedAsset sure = cow;
    sure.mark = NameMark::SURE;
    expect(matches(cow, {AssetKind::MODEL, true, ""}) && !matches(sure, {AssetKind::MODEL, true, ""}), "only unsure ones");
}

void testRules() {
    makeSources();
    const AssetList list(FOLDER, NAMES_FILE);
    const ListedAsset& surfer = *list.find(AssetKind::MODEL, 288);
    const auto problem = [&](const char* name) { return list.nameProblem(surfer, name); };
    expect(problem("MODEL_SURFER_2").empty(), "a good name");
    expect(problem("TEXTURE_SURFER") == "viewer.name.prefix" && problem("MODEL_") == "viewer.name.prefix" && problem("") == "viewer.name.prefix", "the prefix");
    expect(problem("MODEL_surfer") == "viewer.name.letters" && problem("MODEL_A B") == "viewer.name.letters" && problem("MODEL_\xC3\x84") == "viewer.name.letters", "the letters");
    expect(problem("MODEL_3456789012345678901234567890").empty() == false && problem("MODEL_34567890123456789012345678").empty(), "at most 32");
    expect(problem("MODEL_BLIMP") == "viewer.name.taken" && problem("MODEL_WINDSURFER") == "viewer.name.same", "only once");
}

void testRename() {
    makeSources();
    AssetList list(FOLDER, NAMES_FILE);
    const NameChange change = list.rename(AssetKind::MODEL, 288, "MODEL_SURFER");
    expect(change.problem_key.empty() && change.places == 4 && change.files == 2, "it tells how many places changed");
    expect(read(LIST) == replaced(LIST_TEXT, "MODEL_WINDSURFER, \"sailboat03.bmp\")  // likely", "MODEL_SURFER, \"sailboat03.bmp\")"),
           "only that line of the list changes, without its mark, and all line endings stay");
    expect(read(FOLDER / "src/game/code.cpp") == "show(MODEL_SURFER);  // MODEL_SURFER\r\nMODEL_WINDSURFER_2, OLD_MODEL_WINDSURFER, xMODEL_WINDSURFER\nMODEL_SURFER" &&
               read(FOLDER / "tests/code_test.cpp") == "expect(MODEL_SURFER);\n", "whole words in the sources and tests");
    expect(read(FOLDER / "build/code.cpp") == "MODEL_WINDSURFER\n" && read(FOLDER / "src/notes.md") == "MODEL_WINDSURFER\n", "nothing else");
    expect(list.find(AssetKind::MODEL, 288)->name == "MODEL_SURFER" && list.find(AssetKind::MODEL, 288)->mark == NameMark::SURE, "the list has it at once");
    expect(AssetList(FOLDER, NAMES_FILE).find(AssetKind::MODEL, 288)->name == "MODEL_SURFER", "and when it is opened again");
    expect(list.canUndo() && list.undo().problem_key.empty() && isUnchanged(), "undo puts back every byte");
    expect(!list.canUndo() && list.undo().problem_key == "viewer.name.nothing_to_undo", "once");
    expect(list.find(AssetKind::MODEL, 288)->mark == NameMark::LIKELY, "with its mark");

    list.rename(AssetKind::MODEL, 7, "MODEL_DOG_BROWN");
    expect(read(LIST).find("MODEL(7, MODEL_DOG_BROWN, \"dog1.bmp\")  // the brown one\n") != std::string::npos, "another comment stays");
    list.rename(AssetKind::TRACK, 0, "TRACK_MILK");
    expect(read(LIST).ends_with("TRACK(0, TRACK_MILK, \"Milk Run\")"), "the last line stays without an ending");
}

void testConfirm() {
    makeSources();
    AssetList list(FOLDER, NAMES_FILE);
    const NameChange change = list.confirm(AssetKind::SPRITE, 30);
    expect(change.problem_key.empty() && change.places == 0 && read(LIST) == replaced(LIST_TEXT, "\"\")  // guess", "\"\")"), "confirming only takes the mark away");
    expect(list.confirm(AssetKind::SPRITE, 30).problem_key == "viewer.name.already_sure", "only once");
    expect(list.undo().problem_key.empty() && isUnchanged(), "undo brings it back");
}

void testRefused() {
    makeSources();
    AssetList list(FOLDER, NAMES_FILE);
    const NameChange used = list.rename(AssetKind::MODEL, 288, "MODEL_SIZE");
    expect(used.problem_key == "viewer.name.used" && used.detail == "other.hpp" && isUnchanged(), "a name that the code uses for something else");
    expect(list.rename(AssetKind::MODEL, 99999, "MODEL_X").problem_key == "viewer.name.not_in_list", "a number that isn't there");

    // A folder is in the way of the new list, which is written after all others.
    const fs::path in_the_way = LIST.string() + ".new";
    write(in_the_way / "file", "");
    const NameChange refused = list.rename(AssetKind::MODEL, 288, "MODEL_SURFER");
    fs::remove_all(in_the_way);
    expect(refused.problem_key == "viewer.name.cant_write" && isUnchanged() && list.find(AssetKind::MODEL, 288)->name == "MODEL_WINDSURFER",
           "if one file can't be written, none is changed");
    bool is_clean = true;
    for (const auto& entry : fs::recursive_directory_iterator(FOLDER)) {
        is_clean &= entry.path().extension() != ".new";
    }
    expect(is_clean, "and nothing is left behind");

    write(LIST, replaced(LIST_TEXT, "MODEL_WINDSURFER", "MODEL_ELSEWHERE"));
    expect(list.rename(AssetKind::MODEL, 288, "MODEL_SURFER").problem_key == "viewer.name.list_changed", "somebody changed the line meanwhile");
    write(LIST, LIST_TEXT + "\r\nMODEL(5000, MODEL_SURFER, \"\")");
    expect(list.rename(AssetKind::MODEL, 288, "MODEL_SURFER").problem_key == "viewer.name.taken", "or took the name");
}

void testWithoutSources() {
    fs::remove_all(FOLDER);
    fs::create_directories(FOLDER);
    AssetList list("", NAMES_FILE);
    expect(!list.hasSources() && list.find(AssetKind::MODEL, 281)->name == "MODEL_BLIMP" && list.find(AssetKind::MODEL, 281)->mark == NameMark::UNKNOWN,
           "without the sources there are the program's own names");
    expect(list.rename(AssetKind::MODEL, 281, "MODEL_AIRSHIP").problem_key.empty() &&
               read(NAMES_FILE) == "MODEL(281, MODEL_AIRSHIP, \"blimp01.bmp\")\n", "a new name goes into the text file");
    expect(AssetList("", NAMES_FILE).find(AssetKind::MODEL, 281)->name == "MODEL_AIRSHIP", "and is read from there");
    list.confirm(AssetKind::MODEL, 0);
    list.rename(AssetKind::MODEL, 281, "MODEL_ZEPPELIN");
    expect(read(NAMES_FILE).starts_with("MODEL(281, MODEL_ZEPPELIN, \"blimp01.bmp\")\nMODEL(0, "), "a second change takes the first one's place");
    expect(list.undo().problem_key.empty() && read(NAMES_FILE).starts_with("MODEL(281, MODEL_AIRSHIP,"), "undo goes back to the first");
    list.confirm(AssetKind::MODEL, 1);
    list.undo();
    expect(read(NAMES_FILE).find("MODEL(1,") == std::string::npos, "or takes the line out");
    AssetList nowhere(FOLDER / "nowhere", FOLDER / "nowhere/names.txt");
    expect(nowhere.confirm(AssetKind::MODEL, 0).problem_key == "viewer.name.cant_write", "a folder that isn't there is told");
}

}  // namespace

int main() {
    testLines();
    testWords();
    testRealList();
    testFilter();
    testRules();
    testRename();
    testConfirm();
    testRefused();
    testWithoutSources();
    fs::remove_all(FOLDER);
    return finishTest("asset_list_test");
}
