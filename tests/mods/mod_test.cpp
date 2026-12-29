// Reading, ordering, packing and saving mods, above all ones that somebody made to do harm.
#include "../debug/quiet.hpp"

#include <cstdlib>
#include <fstream>
#include <random>

#include "../check_test.hpp"
#include "core/lang.hpp"
#include "mods/mod.hpp"
#include "mods/mod_archive.hpp"
#include "mods/mod_files.hpp"
#include "mods/mod_lang.hpp"
#include "mods/sha256.hpp"

namespace fs = std::filesystem;

namespace {

const fs::path FOLDER = "mod_test_files";  // in the build folder

std::string toHex(const ModHash& hash) {
    std::string text;
    for (const std::uint8_t byte : hash) {
        char digits[3];
        std::snprintf(digits, sizeof(digits), "%02x", byte);
        text += digits;
    }
    return text;
}

void writeFile(const fs::path& path, const std::string& contents) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << contents;
}

std::string description(const std::string& id, const std::string& more = "") {
    return "{ \"id\": \"" + id + "\", \"version\": 1, \"name\": \"Test\"" + more + " }";
}

bool hasProblem(const std::vector<std::string>& problems, const std::string& part) {
    for (const std::string& problem : problems) {
        if (problem.find(part) != std::string::npos) {
            return true;
        }
    }
    std::printf("      not found: %s\n", part.c_str());
    for (const std::string& problem : problems) {
        std::printf("      there is:  %s\n", problem.c_str());
    }
    return false;
}

Mod makeMod(const std::string& id, std::vector<std::string> needs = {}, ModKind kind = ModKind::GAMEPLAY) {
    Mod mod;
    mod.info.id = id;
    mod.info.version = 3;
    mod.info.kind = kind;
    mod.name = "Mod " + id;
    mod.needs = std::move(needs);
    mod.files = {{"main.lua", "log('hello')"}, {"art/bike.png", std::string("\x89PNG\0\1\2", 7)}, {"lang/en.json", "{}"}};
    return mod;
}

std::string idTexts(const std::vector<Mod>& mods) {
    std::string ids;
    for (const Mod& mod : mods) {
        ids += (ids.empty() ? "" : " ") + mod.info.id;
    }
    return ids;
}

void testHash() {
    expect(toHex(sha256("")) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 of nothing");
    expect(toHex(sha256("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of abc");
    expect(toHex(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) ==
               "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "SHA-256 of two blocks");
    expect(toHex(sha256(std::string(1'000'000, 'a'))) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
           "SHA-256 of a million letters");
}

void testPaths() {
    bool good = true;
    for (const char* path : {"main.lua", "lang/en.json", "ai/deep/er/chase-2.lua", "a.b.lua", "con_man.lua", "com10.txt", "conx/a.lua"}) {
        good = good && isSafeModPath(path);
    }
    expect(good, "good paths");
    const std::string long_path(300, 'a');
    for (const char* path : {"", "/main.lua", "../main.lua", "a/../../b.lua", "a/./b.lua", "a//b.lua", "a/", "c:/x.lua", "c:x.lua", "a\\b.lua",
                             "..\\x.lua", "\\\\pc\\x.lua", "con", "con.lua", "nul.txt", "a/aux.json", "com1.lua", "lpt9.a.lua", "aux/x.lua",
                             "x.lua.", "x.lua ", ".x.lua", "x..lua", "Main.lua", "x.lua:stream", "a b.lua", "x\n.lua", "\xC3\xA4.lua",
                             "x?.lua", "%2e%2e/x.lua", "~/x.lua", "conin$", "a.b/x.lua", long_path.c_str()}) {
        if (isSafeModPath(path)) {
            std::printf("      let through: %s\n", path);
            expect(false, "unsafe path");
        }
    }
    expect(!isSafeModPath(std::string_view("a\0.lua", 6)), "unsafe paths");

    expect(findFileProblem("a.lua", "x = 1\r\n\t-- \xC3\xA4\xE2\x82\xAC\xF0\x9F\x8F\x8D").empty(), "a script in UTF-8");
    expect(!findFileProblem("a.lua", "\x1BLua\x54").empty(), "no bytecode as a script");
    expect(!findFileProblem("a.txt", "MZ\x90\x01").empty() && !findFileProblem("a.png", "MZ").empty(), "no program under another name");
    expect(!findFileProblem("a.exe", "MZ").empty() && !findFileProblem("a.dll", "").empty() && !findFileProblem("lua", "").empty() &&
               !findFileProblem("a.bat", "").empty(), "no programs");
    bool refused = true;
    for (const char* text : {"\xC3", "\xC0\x80", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xFF", "\x80", "\xE0\x80\x80"}) {
        refused = refused && !isPlainText(text);
    }
    expect(refused, "broken UTF-8");
}

void testPack() {
    Mod mod = makeMod("my_mod", {"base", "other"});
    const std::string packed = packMod(mod);
    const std::optional<Mod> back = unpackMod(packed);
    expect(back && back->info.id == "my_mod" && back->info.version == 3 && back->name == mod.name && back->needs == mod.needs &&
               back->files == mod.files, "the same mod comes back");
    expect(back && back->info.size == packed.size() && back->info.hash == sha256(packed), "with its size and hash");
    expect(back && packMod(*back) == packed, "and packs the same");
    Mod own = mod;
    own.is_shared = false;
    const std::optional<Mod> own_back = unpackMod(packMod(own));
    expect(back && back->is_shared && own_back && !own_back->is_shared, "it is known whether it may be shared");
    // Written down, as a change would make PCs with different builds disagree.
    std::printf("      hash of the packed mod: %s\n", toHex(sha256(packed)).c_str());

    expect(!unpackMod("") && !unpackMod("OR64MOD2") && !unpackMod("something else"), "not a mod");
    expect(!unpackMod(packed + "x"), "something after the end");
    int accepted = 0;
    for (std::size_t size = 0; size < packed.size(); size++) {
        accepted += unpackMod(packed.substr(0, size)) ? 1 : 0;
    }
    expect(accepted == 0, "cut off anywhere");

    std::mt19937 random(64);
    int same = 0;
    for (int i = 0; i < 200'000; i++) {
        std::string damaged = packed;
        for (std::uint32_t changes = 1 + random() % 4; changes > 0; changes--) {
            damaged[random() % damaged.size()] = static_cast<char>(random() % 4 == 0 ? 0xFF : random());
        }
        const std::optional<Mod> found = unpackMod(damaged);
        accepted += found && packMod(*found) != damaged ? 1 : 0;
        for (const auto& file : found ? found->files : std::map<std::string, std::string>()) {
            accepted += findFileProblem(file.first, file.second).empty() ? 0 : 1;
        }
        same += found ? 1 : 0;
    }
    std::printf("      200000 damaged ones: %d still a safe mod, with another hash\n", same);
    expect(accepted == 0, "random damage never gives an unsafe mod, or one that packs differently");

    const auto refuses = [&mod](const auto& change) {
        Mod changed = mod;
        change(changed);
        return !unpackMod(packMod(changed));
    };
    expect(refuses([](Mod& m) { m.files["../evil.lua"] = ""; }), "refuses ../evil.lua");
    expect(refuses([](Mod& m) { m.files["evil.exe"] = "MZ"; }), "refuses evil.exe");
    expect(refuses([](Mod& m) { m.files["evil.lua"] = "\x1BLua"; }), "refuses bytecode");
    expect(refuses([](Mod& m) { m.info.id = "../x"; }), "refuses an unsafe ID");
    expect(refuses([](Mod& m) { m.info.version = 0; }), "refuses version 0");
    expect(refuses([](Mod& m) { m.options = {{.id = "a", .label_key = "a", .kind = OptionKind::NUMBER, .usual = 5.0}}; }), "refuses an option whose default is out of its range");
    expect(refuses([](Mod& m) { m.needs = {"a", "a"}; }), "refuses the same need twice");
    expect(refuses([](Mod& m) { m.name = "a\x01"; }), "refuses control characters in the name");
    expect(refuses([](Mod& m) { m.files["big.txt"] = std::string(MAX_SENT_MOD_BYTES, 'a'); }), "refuses a mod that is too large");
    expect(refuses([](Mod& m) {
               for (int i = 0; i < 10'001; i++) {
                   m.files["f" + std::to_string(i) + ".txt"];
               }
           }), "refuses too many files");

    // Four billion of everything, in a few bytes.
    const std::string start = packed.substr(0, packed.find("kind"));
    expect(!unpackMod(start + "\xFF\xFF\xFF\xFF") && !unpackMod(start + std::string(4, '\0') + "\xFF\xFF\xFF\xFF") &&
               !unpackMod("OR64MOD2\xFF\xFF\xFF\xFF"), "absurd counts and sizes");
}

void testFolder() {
    std::error_code error;
    fs::remove_all(FOLDER, error);
    const fs::path mods = FOLDER / "mods";
    writeFile(mods / "good/mod.json", description("good", ", \"kind\": \"visual\", \"needs\": [\"base\"]"));
    writeFile(mods / "good/main.lua", "log('hi')");
    writeFile(mods / "good/lang/en.json", "{ \"good.name\": \"Good\" }");
    writeFile(mods / "good/tool.exe", "MZ");
    writeFile(mods / "good/.git/config", "x");
    writeFile(mods / "good/latin.txt", "\xE4");
    writeFile(mods / "a_copy/mod.json", description("twice"));
    writeFile(mods / "b_copy/mod.json", description("twice"));
    writeFile(mods / "no_json/main.lua", "");
    writeFile(mods / "broken/mod.json", "{ \"id\": \"broken\",\n oops }");
    writeFile(mods / "typo/mod.json", description("typo", ", \"need\": []"));
    writeFile(mods / "bad_id/mod.json", description("../up"));
    writeFile(mods / "bad_kind/mod.json", description("bad_kind", ", \"kind\": \"both\""));
    writeFile(mods / "bad_version/mod.json", "{ \"id\": \"bad_version\", \"version\": 1.5, \"name\": \"x\" }");
    writeFile(mods / "bad_needs/mod.json", description("bad_needs", ", \"needs\": [5]"));
    writeFile(mods / "huge/mod.json", std::string(2'000'000, ' '));
    writeFile(FOLDER / "secret/secret.txt", "secret");
    // A junction needs no special rights, unlike other links.
    const std::string target = fs::absolute(FOLDER / "secret").string();
    std::system(("mklink /J \"" + (mods / "good/linked").make_preferred().string() + "\" \"" + target + "\" >nul").c_str());
    std::system(("mklink /J \"" + (mods / "linked_mod").make_preferred().string() + "\" \"" + target + "\" >nul").c_str());
    expect(fs::exists(mods / "good/linked/secret.txt"), "(the link is there)");

    std::vector<std::string> problems;
    const std::vector<Mod> found = readMods(mods, problems);
    expect(idTexts(found) == "twice good", "the good mods are read");
    for (const Mod& mod : found) {
        if (mod.info.id == "good") {
            expect(mod.files.size() == 2 && mod.files.contains("main.lua") && mod.files.contains("lang/en.json"), "with their files");
            expect(mod.info.kind == ModKind::VISUAL && mod.needs == std::vector<std::string>{"base"}, "kind and needs");
            const std::string packed = packMod(mod);
            expect(mod.info.size == packed.size() && mod.info.hash == sha256(packed) && unpackMod(packed), "size and hash, ready to send");
        }
    }
    for (const char* problem : {"good/tool.exe", "good/.git", "good/latin.txt", "good/linked is left out: it is a link", "a link in the mods folder",
                                "b_copy: has the same ID as a_copy: twice. a_copy is used", "no_json: has no mod.json", "broken: mod.json line 2",
                                "typo: mod.json has an unknown entry \"need\"", "bad_id: mod.json: \"id\"", "bad_kind: mod.json \"kind\"",
                                "bad_version: mod.json: \"version\"", "bad_needs: mod.json: \"needs\"", "huge: mod.json is too large"}) {
        expect(hasProblem(problems, problem), problem);
    }
    problems.clear();
    expect(readMods(FOLDER / "nothing_here", problems).empty() && problems.size() == 1, "no folder at all");
    fs::remove(mods / "good/linked", error);  // the links first, so that nothing behind them is removed
    fs::remove(mods / "linked_mod", error);
}

void testOrder() {
    std::vector<std::string> problems;
    const auto order = [&problems](std::vector<Mod> mods) {
        problems.clear();
        return idTexts(orderMods(std::move(mods), problems));
    };
    expect(order({makeMod("zebra"), makeMod("base"), makeMod("apple", {"zebra"}), makeMod("mango")}) == "base mango zebra apple" &&
               problems.empty(), "base first, then what is needed, else by ID");
    expect(order({makeMod("mango"), makeMod("apple", {"zebra"}), makeMod("zebra"), makeMod("base")}) == "base mango zebra apple",
           "the same from another order");
    expect(order({makeMod("a", {"missing"}), makeMod("b", {"a"}), makeMod("c")}) == "c" && problems.size() == 2 &&
               hasProblem(problems, "a needs missing") && hasProblem(problems, "b needs a"), "something needed is missing");
    expect(order({makeMod("a", {"b"}), makeMod("b", {"c"}), makeMod("c", {"a"}), makeMod("d")}) == "d" &&
               hasProblem(problems, "a needs itself: a > b > c > a"), "needs in a circle");
    expect(order({makeMod("a", {"a"})}).empty() && hasProblem(problems, "a > a"), "a mod that needs itself");
    expect(order({makeMod("a"), makeMod("a")}) == "a" && hasProblem(problems, "a is there twice"), "the same mod twice");
    expect(order({makeMod("base", {"a"}), makeMod("a")}) == "a" && problems.size() == 1, "base can't need others");
    expect(order({makeMod("a", {"look"}), makeMod("look", {}, ModKind::VISUAL)}) == "look" && hasProblem(problems, "only visual"),
           "a gameplay mod can't need a visual one");
    const auto orderAs = [&problems](std::vector<Mod> mods, std::vector<std::string> wanted) {
        problems.clear();
        return idTexts(orderMods(std::move(mods), problems, wanted));
    };
    const std::vector<Mod> four = {makeMod("a"), makeMod("base"), makeMod("b", {"c"}), makeMod("c"), makeMod("new")};
    expect(orderAs(four, {"b", "gone", "c", "a", "base"}) == "base c b a new", "the player's order, but needs before that, and new ones at the end");
    Mod friendly = makeMod("a");
    friendly.works_with = {"z", "nobody"};
    expect(orderAs({friendly, makeMod("z")}, {"a", "z"}) == "z a" && problems.empty(), "works_with loads after the other, if that is there");
    Mod other = makeMod("z");
    other.works_with = {"a"};
    expect(orderAs({friendly, other}, {}) == "a z", "two that want to load after each other");
    std::vector<Mod> chain;
    for (int i = 0; i < 300; i++) {
        chain.push_back(makeMod("m" + std::to_string(i), i > 0 ? std::vector<std::string>{"m" + std::to_string(i - 1)} : std::vector<std::string>()));
    }
    expect(orderMods(chain, problems).size() == 300, "a chain of 300");
}

// A mod in one file, good and hostile.
void testArchive() {
    std::error_code error;
    const fs::path mods = FOLDER / "packed";
    fs::remove_all(mods, error);
    Mod mod = makeMod("my_mod");
    mod.works_with = {"other"};
    mod.options = {{.id = "laps", .label_key = "my_mod.laps", .kind = OptionKind::NUMBER, .usual = 3.0, .min = 1, .max = 9, .step = 0.5},
                   {.id = "look", .label_key = "my_mod.look", .kind = OptionKind::CHOICE, .usual = std::string("b"), .choices = {{"a", "k.a"}, {"b", "k.b"}}, .is_personal = true}};
    mod.inputs = {{"horn", "my_mod.horn", "H", "left_stick"}};
    mod.replaces = {{"base:sound_cow_1", "my_mod:sound_cow"}, {"base:effect_sparks", "my_mod:effect_a"}, {"base:song_1", "my_mod:song_a"}};
    mod.sound_groups = {{"base:crash_sounds", {{"my_mod:sound_a"}, {"base:sound_cow_1", 0.5f}}}, {"my_mod:own", {{"my_mod:sound_a"}}}};
    mod.songs = {"my_mod:song_a"};
    expect(writePackedMod(mods / "my_mod.or64mod", mod) && fs::file_size(mods / "my_mod.or64mod") > 100, "a mod is packed");
    std::vector<std::string> problems;
    std::vector<Mod> found = readMods(mods, problems);
    expect(problems.empty() && found.size() == 1 && found[0].is_packed && found[0].files == mod.files && found[0].options == mod.options && found[0].inputs == mod.inputs &&
               found[0].works_with == mod.works_with, "and read again");
    expect(!found.empty() && found[0].replaces == mod.replaces && found[0].songs == mod.songs && found[0].sound_groups == mod.sound_groups, "with its sounds");
    expect(!found.empty() && found[0].info.hash == unpackMod(packMod(mod))->info.hash, "with the hash that its folder has");
    writeFile(mods / "my_folder/mod.json", description("my_mod"));
    found = readMods(mods, problems);
    expect(found.size() == 1 && !found[0].is_packed && hasProblem(problems, "my_folder is used"), "the folder wins, and that is said");
    fs::remove_all(mods / "my_folder", error);

    const auto problemOf = [&](const std::string& data) {
        writeFile(mods / "my_mod.or64mod", data);
        problems.clear();
        found = readMods(mods, problems);
        return problems.empty() ? "" : problems[0];
    };
    std::map<std::string, std::string> files = {{"mod.json", description("my_mod")}, {"main.lua", "log('hi')"}};
    const std::string good = writeArchive(files);
    expect(problemOf(good).empty() && found.size() == 1, "a plain ZIP file");
    std::map<std::string, std::string> in_folder;
    for (const auto& [name, contents] : files) {
        in_folder["My Mod/" + name] = contents;
    }
    expect(problemOf(writeArchive(in_folder)).empty() && found.size() == 1 && found[0].files.contains("main.lua"), "also with one folder around it");
    for (const char* name : {"../evil.lua", "a/../../evil.lua", "/evil.lua", "c:/evil.lua", "a\\evil.lua"}) {
        std::map<std::string, std::string> evil = files;
        evil[name] = "";
        expect(problemOf(writeArchive(evil)).find("leads out") != std::string::npos && found.empty(), name);
    }
    std::map<std::string, std::string> more = files;
    more["tool.exe"] = "MZ";
    expect(problemOf(writeArchive(more)).find("my_mod.or64mod/tool.exe is left out") == 0 && found.size() == 1, "programs are left out, as in a folder");
    more = files;
    more["mbin.lua"] = "log('twice')";
    std::string twice = writeArchive(more);
    for (std::size_t at = twice.find("mbin.lua"); at != std::string::npos; at = twice.find("mbin.lua")) {
        twice.replace(at, 8, "main.lua");
    }
    expect(problemOf(twice).find("two files main.lua") != std::string::npos && found.empty(), "the same name twice");
    std::string squeezed = good;
    squeezed[squeezed.rfind("PK\x01\x02") + 10] = 8;
    expect(problemOf(squeezed).find("is compressed") != std::string::npos, "a compressed one says what to do");

    std::mt19937 random(65);
    int bad = 0;
    std::string problem;
    for (std::size_t size = 0; size < good.size(); size++) {
        bad += readArchive(std::string_view(good).substr(0, size), problem) ? 1 : 0;
    }
    expect(bad == 0, "cut off anywhere");
    for (int i = 0; i < 100'000; i++) {
        std::string damaged = good;
        for (std::uint32_t changes = 1 + random() % 4; changes > 0; changes--) {
            damaged[random() % damaged.size()] = static_cast<char>(random() % 4 == 0 ? 0xFF : random());
        }
        const auto read = readArchive(damaged, problem);
        for (const ArchiveFile& file : read ? *read : std::vector<ArchiveFile>()) {
            bad += file.contents.data() < damaged.data() || file.contents.data() + file.contents.size() > damaged.data() + damaged.size() ? 1 : 0;
        }
    }
    expect(bad == 0, "random damage never reads outside of the file");
    fs::remove_all(mods, error);
}

void testOptions() {
    const ModOption number = {.id = "n", .label_key = "n", .kind = OptionKind::NUMBER, .usual = 2.0, .min = 1, .max = 9.2, .step = 0.5};
    expect(optionFromText(number, "3.4") == OptionValue(3.5) && optionFromText(number, "9.2") == OptionValue(9.2) && !optionFromText(number, "10") && !optionFromText(number, "nan") &&
               !optionFromText(number, "3x") && optionToText(3.5) == "3.5", "numbers");
    const ModOption choice = {.id = "c", .label_key = "c", .kind = OptionKind::CHOICE, .usual = std::string("a"), .choices = {{"a", "a"}}};
    expect(optionFromText(choice, "a") && !optionFromText(choice, "b"), "choices");
    expect(optionFromText({.id = "s"}, "on") == OptionValue(true) && !optionFromText({.id = "s"}, "yes"), "switches");
    expect(!optionFromText({.id = "t", .kind = OptionKind::TEXT, .usual = std::string()}, std::string(500, 'a')), "a text that is too long");
    const auto problemOf = [](const std::string& entries) {
        Mod mod;
        const std::string problem = readDescription(description("my_mod", entries), mod);
        return problem.empty() ? findDescriptionProblem(mod) : problem;
    };
    expect(problemOf(R"(, "options": [{ "id": "a", "kind": "number", "label_key": "a", "default": 1, "min": 0, "max": 5, "stepp": 1 }])").find("unknown entry \"stepp\"") != std::string::npos, "a wrong word");
    expect(problemOf(R"(, "options": [{ "id": "a", "kind": "switch", "label_key": "a", "default": 1 }])").find("can't have its \"default\"") != std::string::npos, "a wrong default");
    expect(problemOf(R"(, "options": [{ "id": "a", "kind": "slider", "label_key": "a", "default": 1 }])").find("needs a \"kind\"") != std::string::npos, "an unknown kind");
    expect(!problemOf(R"(, "inputs": [{ "id": "a", "label_key": "a" }, { "id": "a", "label_key": "a" }])").empty(), "the same input twice");
    expect(!problemOf(R"(, "sound_groups": { "base:crush_sounds": ["my_mod:sound_a"] })").empty(), "a group that the game doesn't have");
    expect(!problemOf(R"(, "sound_groups": { "base:crash_sounds": ["other:sound_a"] })").empty() && !problemOf(R"(, "sound_groups": { "my_mod:a": [{ "sound": "my_mod:sound_a", "weight": 0 }] })").empty(), "wrong members of one");
    expect(!problemOf(R"(, "replaces": { "base:sound_cwo": "my_mod:sound_a" })").empty() && !problemOf(R"(, "replaces": { "base:sound_cow_1": "my_mod:song_a" })").empty(), "a sound that isn't there, or a song for a sound");
    expect(!problemOf(R"(, "songs": ["my_mod:sound_a"])").empty() && !problemOf(R"(, "songs": [1])").empty(), "songs that are none");
    expect(problemOf(R"(, "sound_groups": { "my_mod:a": ["base:sound_cow_1"] }, "songs": ["my_mod:song_a"])").empty(), "and right ones");
    expect(!problemOf(R"(, "kind": "visual", "inputs": [{ "id": "a", "label_key": "a" }])").empty(), "inputs in a visual mod");
}

void testSaved() {
    const fs::path folder = FOLDER / "sent";
    const Mod mod = *unpackMod(packMod(makeMod("my_mod")));
    expect(!findSentMod(folder, mod.info.hash), "not saved yet");
    Mod lying = mod;
    lying.info.hash.fill(0xAB);  // whatever it says, we work out the hash
    expect(saveSentMod(folder, lying) && findSentMod(folder, mod.info.hash) && !findSentMod(folder, lying.info.hash), "saved under its real hash");
    const std::optional<Mod> found = findSentMod(folder, mod.info.hash);
    expect(found && found->info == mod.info && found->files == mod.files, "the same mod comes back");
    const fs::path file = folder / (toHex(mod.info.hash) + ".mod");
    expect(fs::exists(file) && std::distance(fs::directory_iterator(folder), fs::directory_iterator()) == 1, "one file, named after the hash");

    writeFile(file, "damaged");
    expect(!findSentMod(folder, mod.info.hash), "a damaged file isn't used");
    expect(saveSentMod(folder, mod) && findSentMod(folder, mod.info.hash), "but replaced");
    Mod other = mod;
    other.name = "Another";
    writeFile(file, packMod(other));
    expect(!findSentMod(folder, mod.info.hash), "nor another mod under this name");
    Mod unsafe = mod;
    unsafe.files["../evil.lua"] = "";
    expect(!saveSentMod(folder, unsafe), "an unsafe mod isn't saved");
}

void testOwnMods() {
    std::vector<std::string> problems;
    const std::vector<Mod> mods = orderMods(readMods(OR64_MODS_DIR, problems), problems);
    expect(problems.empty() && idTexts(mods).starts_with("base"), "the mods in mods/ have no problems");
    addModLanguages(mods, problems);
    expect(problems.empty() && langText("example_fast_fists.bike.brawler") == "Brawler", "and their words are there");
    addModLanguages({makeMod("a")}, problems);
    Mod broken = makeMod("broken");
    broken.files["lang/de.json"] = "{ \"a\": 5 }";
    broken.files["lang/d-e.json"] = "{}";
    addModLanguages({broken}, problems);
    expect(problems.size() == 2 && hasProblem(problems, "broken/lang/de.json: line 1") && hasProblem(problems, "broken/lang/d-e.json"),
           "broken language files");
}

// Whose replacement wins depends on the order, so it has to stay the player's.
void testOwnVisuals() {
    const auto mod = [](const char* id, ModKind kind) {
        Mod made;
        made.info.id = id;
        made.info.kind = kind;
        return made;
    };
    const auto idsOf = [](const std::vector<Mod>& mods) {
        std::string ids;
        for (const Mod& each : mods) {
            ids += each.info.id + " ";
        }
        return ids;
    };
    const Mod a = mod("a", ModKind::VISUAL), b = mod("b", ModKind::GAMEPLAY), c = mod("c", ModKind::VISUAL), host = mod("host", ModKind::GAMEPLAY);
    expect(idsOf(withOwnVisuals(std::vector{b}, std::vector{c, b, a})) == "c b a ", "his visual mods are where they are in his list");
    expect(idsOf(withOwnVisuals(std::vector{host}, std::vector{c, b, a})) == "host c a ", "his gameplay mods aren't in a race of others");
}

}  // namespace

int main() {
    keepErrorsQuiet();
    testHash();
    testPaths();
    testPack();
    testFolder();
    testOrder();
    testArchive();
    testOptions();
    testSaved();
    testOwnMods();
    testOwnVisuals();
    return finishTest("mod_test");
}
