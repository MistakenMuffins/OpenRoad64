// The files of the Animation Maker: writing and reading them, wrong ones, how they are played, and a mod's folder. What needs the
// game's own animations is only tested with the ROM.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <string>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "animation/made_animation.hpp"
#include "animation/rider_animation.hpp"
#include "assets/model_places.hpp"
#include "mods/mod.hpp"
#include "movements/movement_edit.hpp"

namespace {

constexpr std::size_t HEAD = 6, LEFT_ARM = 1, LEFT_FOREARM = 2, RIGHT_ARM = 3;

bool isNear(const Vec3f& a, const Vec3f& b, float most) { return RR_vec3Distance(a, b) <= most; }

AnimationFile wave() {
    AnimationFile file;
    file.seconds = 1.5f;
    file.end = GestureEnd::REPEATS;
    setTurn(file, LEFT_ARM, 0, {0, 0, 0});
    setTurn(file, LEFT_ARM, 0.5f, {10, -80.5f, 30});
    setTurn(file, HEAD, 0.5f, {0, 0, 45});
    setMove(file, 1, {0, 0, 0.05f});
    return file;
}

void testFile() {
    std::puts("the file:");
    AnimationFile file = wave();
    file.from = *TextId::parse("base:anim_rider_sport_taunt");
    file.is_mirrored = true;
    const std::string text = writeAnimationFile(file);
    std::printf("%s", text.c_str());
    std::string problem;
    const std::optional<AnimationFile> read = readAnimationFile(text, problem);
    expect(read && writeAnimationFile(*read) == text && read->keys.size() == 3 && read->end == GestureEnd::REPEATS && read->is_mirrored && read->from == file.from, "reads what it writes");
    expect(read && read->keys[1].turns[LEFT_ARM] && isNear(*read->keys[1].turns[LEFT_ARM], {10, -80.5f, 30}, 0.001f) && !read->keys[1].move, "all of it");

    const auto expectWrong = [](const std::string& wrong, std::string_view wanted) {
        std::string reason;
        const bool is_refused = !readAnimationFile(wrong, reason);
        expect(is_refused && reason.find(wanted) != std::string::npos, std::format("{} -> {}", wrong.substr(0, 70), reason).c_str());
    };
    expectWrong("", "");
    expectWrong("[]", "the file has to be an object");
    expectWrong(R"({"keys": []})", "needs 'seconds'");
    expectWrong(R"({"seconds": 1, "keys": []})", "it has no keys");
    expectWrong(R"({"seconds": 1e300, "keys": []})", "'seconds' has to be a number from 0.1 to 60");
    expectWrong(R"({"seconds": 1, "sceonds": 2})", "unknown entry 'sceonds'");
    expectWrong(R"({"seconds": 1, "end": "never"})", "'end' has to be one of 'stops', 'stays', 'repeats'");
    expectWrong(R"({"seconds": 1, "from": "base:anim_weapon_sport_taunt"})", "'from' has to be an animation");
    expectWrong(R"({"seconds": 1, "from": "my_mod:anim_x"})", "'from' has to be an animation");
    expectWrong(R"({"seconds": 1, "keys": [{"at": 0}]})", "key 1 moves nothing");
    expectWrong(R"({"seconds": 1, "keys": [{"at": 2, "bones": {"head": [0, 0, 0]}}]})", "key 1: 'at' has to be a number from 0 to 1");
    expectWrong(R"({"seconds": 1, "keys": [{"at": 0, "bones": {"tail": [0, 0, 0]}}]})", "unknown entry 'tail'");
    expectWrong(R"({"seconds": 1, "keys": [{"at": 0, "bones": {"head": [0, 0]}}]})", "'head' needs three numbers");
    expectWrong(R"({"seconds": 1, "keys": [{"at": 0, "bones": {"head": [0, 0, "x"]}}]})", "'head' has to be a number from -360 to 360");
    expectWrong(R"({"seconds": 1, "keys": [{"at": 0.5, "move": [0, 0, 0]}, {"at": 0.5, "move": [0, 0, 0]}]})", "key 2 has to be later");
    std::string many = R"({"seconds": 60, "keys": [)";
    for (std::size_t i = 0; i <= AnimationFile::MOST_KEYS; i++) {
        many += std::format("{}{{\"at\": {}, \"move\": [0, 0, 0]}}", i > 0 ? "," : "", static_cast<double>(i) / 100);
    }
    expectWrong(many + "]}", "more than 1000 keys");
    expectWrong(std::string(AnimationFile::MOST_BYTES + 1, ' '), "larger than 1 MB");
    bool survives = true;
    for (std::size_t i = 0; i < text.size(); i++) {  // damaged in every place
        for (const char letter : {'\0', '9', '-', '"', '}'}) {
            std::string damaged = text;
            damaged[i] = letter;
            const std::optional<AnimationFile> anything = readAnimationFile(damaged, problem);
            survives = survives && (!anything || (anything->seconds > 0 && anything->seconds <= AnimationFile::LONGEST));
        }
        survives = survives && (i + 1 == text.size() || !readAnimationFile(text.substr(0, i), problem));
    }
    expect(survives, "a damaged one is refused, or still makes sense");
}

void testKeys() {
    std::puts("keys:");
    AnimationFile file = wave();
    moveKey(file, 0, 0.2f);
    expect(file.keys.size() == 3 && std::abs(file.keys[0].at - 0.2f) < 1e-5f, "a key is moved");
    moveKey(file, 0, 1);
    expect(file.keys.size() == 2 && file.keys[1].turns[LEFT_ARM] && !file.keys[1].move, "onto another one, which goes away");
    putKey(file, file.keys[0], 0);
    expect(file.keys.size() == 3 && file.keys[0].at == 0 && file.keys[0].turns[HEAD], "a copy");
    expect(keyBeside(file, 0, 1) == file.keys[1].at && keyBeside(file, 1, -1) == file.keys[1].at && !keyBeside(file, 0, -1), "the next and the last one");
    setLength(file, 0.3f);
    expect(file.seconds == file.keys.back().at, "it isn't shorter than its keys");
    AnimationFile other = file;
    mirror(other);
    expect(other.keys[0].turns[RIGHT_ARM] && !other.keys[0].turns[LEFT_ARM] && isNear(*other.keys[0].turns[RIGHT_ARM], {-10, -80.5f, -30}, 0.001f), "mirrored");
    mirror(other);
    expect(writeAnimationFile(other) == writeAnimationFile(file), "and back");
    freeBone(file, LEFT_ARM);
    expect(file.keys.size() == 2, "without a bone, a key with nothing else goes away");
}

// Without the ROM everybody's joints are in the middle, which is enough for the turns.
void testPlaying(const Assets& assets) {
    std::puts("playing:");
    float farthest = 0;
    for (float x = -180; x <= 180; x += 15) {
        for (float y = -90; y <= 90; y += 7.5f) {
            for (float z = -180; z <= 180; z += 15) {
                const Quat turn = quatOfTurn({x, y, z}), again = quatOfTurn(turnOfQuat(turn));
                farthest = std::max(farthest, 1 - std::abs(turn.x * again.x + turn.y * again.y + turn.z * again.z + turn.w * again.w));
            }
        }
    }
    expect(farthest < 1e-5f, "every turn can be told in degrees, straight up and down too");
    AnimationFile file;
    file.seconds = 2;
    setTurn(file, HEAD, 0, {});
    setTurn(file, HEAD, 1, {0, 0, 60});
    setTurn(file, HEAD, 2, {0, 0, 60});
    const MadeAnimation made(file, assets);
    expect(isNear(made.turnAt(HEAD, 1), {0, 0, 60}, 0.05f) && made.turnAt(HEAD, 0.5f).z > 25 && made.turnAt(HEAD, 0.5f).z < 35, "the keys are met, and half way is between them");
    float most = 0, jump = 0, before = 0;
    for (float time = 0; time <= 2; time += 0.01f) {
        const float turn = made.turnAt(HEAD, time).z;
        most = std::max(most, turn);
        jump = std::max(jump, std::abs(turn - before));
        before = turn;
    }
    expect(most < 60.1f && jump < 1.2f, "smoothly, and never beyond a key");
    expect(made.moves()[HEAD] && std::ranges::count(made.moves(), true) == 1, "only what has keys moves");
    file.end = GestureEnd::REPEATS;
    file.keys.pop_back();
    const MadeAnimation again(file, assets);
    expect(isNear(again.turnAt(HEAD, 1.999f), again.turnAt(HEAD, 0), 0.1f) && again.turnAt(HEAD, 1.5f).z > 25, "one that repeats goes back to its beginning");

    AnimationFile loop;
    loop.seconds = 1;
    loop.end = GestureEnd::REPEATS;
    for (const auto& [at, degrees] : {std::pair{0.1f, 0.0f}, {0.4f, 50.0f}, {0.6f, 60.0f}, {0.9f, 20.0f}}) {
        setTurn(loop, HEAD, at, {0, 0, degrees});
    }
    const MadeAnimation around(loop, assets);
    expect(isNear(around.turnAt(HEAD, 0), around.turnAt(HEAD, 1), 0.02f), "without a jump, also between keys");
    setTurn(loop, HEAD, 0, {});
    setTurn(loop, HEAD, 1, {0, 0, 30});
    expect(isNear(MadeAnimation(loop, assets).turnAt(HEAD, 1), {0, 0, 30}, 0.05f), "a key at the very end is seen there");
    addKey(loop, assets, 0.5f, LEFT_ARM, {0, 40, 0});
    expect(loop.keys[3].turns[HEAD] && isNear(*loop.keys[3].turns[LEFT_ARM], {0, 40, 0}, 0.001f), "a new key has all that moves, and the chosen bone");

    const Animation baked = made.bake();
    std::array<BonePose, RIDER_BONE_COUNT> pose;
    RR_animPose(baked, 0.5f, pose);
    const Quat wanted = quatOfTurn({0, 0, 60});
    expect(baked.seconds == 2 && std::abs(pose[HEAD].rotation.z - wanted.z) < 0.01f, "the game's own code plays it");
    AnimationFile longest = file;
    setLength(longest, AnimationFile::LONGEST);
    expect(MadeAnimation(longest, assets).bake().tracks[0].rotations.size() == 1801, "the longest one");
}

void testWithRom(const Assets& assets) {
    std::puts("with the game's own:");
    const bool are_sorted = std::ranges::all_of(assets.animations, [](const auto& animation) {
        return std::ranges::all_of(animation.value.tracks, [](const BoneTrack& track) {
            return std::ranges::is_sorted(track.rotations, {}, &RotationKey::time) && std::ranges::is_sorted(track.positions, {}, &PositionKey::time);
        });
    });
    expect(are_sorted, "all keys are in order, as they are searched for by time");
    for (const FigureKind kind : {FigureKind::SPORT, FigureKind::CRUISER, FigureKind::FOOT}) {
        const Joints& joints = assets.joints[static_cast<std::size_t>(kind)];
        const bool is_right = joints[RIGHT_ARM].y == -joints[LEFT_ARM].y && joints[LEFT_ARM].y > 0.15f && joints[LEFT_ARM].y < 0.25f && joints[HEAD].z > joints[0].z + 0.3f;
        expect(is_right, "the joints are where they should be");
        for (std::size_t i = 0; i < joints.size(); i++) {
            std::printf("      %-16s %6.1f %6.1f %6.1f cm\n", RIDER_BONE_NAMES[i].data(), joints[i].x * 100, joints[i].y * 100, joints[i].z * 100);
        }
    }
    AnimationFile file;
    file.from = *TextId::parse("base:anim_rider_sport_taunt");
    file.seconds = 1;
    const Animation& original = *assets.animations.find(file.from);
    const auto farthest = [&](const Animation& a, float side, const Animation& b) {
        float most = 0;
        for (float place = 0.02f; place < 1; place += 0.05f) {
            std::array<BonePose, RIDER_BONE_COUNT> one, other;
            RR_animPose(a, place * side, one);
            RR_animPose(b, place, other);
            for (std::size_t i = 0; i < one.size(); i++) {
                const Vec3f point = {30, 20, 40};
                const auto put = [&](const BonePose& pose) { return RR_vec3Add(RR_quatRotate(RR_quatNormalize(pose.rotation), point), pose.position); };
                most = std::max(most, RR_vec3Distance(put(one[i]), put(other[i])));
            }
        }
        std::printf("      %.2f cm\n", most);
        return most;
    };
    expect(farthest(original, 1, MadeAnimation(file, assets).bake()) < 1, "from an animation of the game, without a key: the same to the centimetre");
    file.is_mirrored = true;
    expect(farthest(original, -1, MadeAnimation(file, assets).bake()) < 1, "and mirrored");
    expect(writeAnimationFile(file).size() < 200, "only its name is in the file");
    Assets changed = assets;  // a mod has another one in its place
    changed.replaced_animations[file.from] = std::exchange(*changed.animations.find(file.from), {});
    expect(farthest(original, -1, MadeAnimation(file, changed).bake()) < 1, "it is the ROM's, whatever a mod replaces it with");

    // The forearm stays on the arm, whoever makes the movement.
    AnimationFile bent;
    setTurn(bent, LEFT_ARM, 0, {20, -70, 10});
    setTurn(bent, LEFT_FOREARM, 0, {0, -60, 40});
    for (const FigureKind kind : {FigureKind::SPORT, FigureKind::CRUISER}) {
        const auto pose = MadeAnimation(bent, assets, kind).poseAt(0);
        const Joints& joints = assets.joints[static_cast<std::size_t>(kind)];
        const auto put = [](const BonePose& bone, const Vec3f& point) { return RR_vec3Add(RR_quatRotate(bone.rotation, point), RR_vec3Scale(bone.position, 0.01f)); };
        expect(isNear(put(pose[LEFT_ARM], joints[LEFT_ARM]), joints[LEFT_ARM], 0.001f) && isNear(put(pose[LEFT_FOREARM], joints[LEFT_FOREARM]), joints[LEFT_FOREARM], 0.001f), "a bone turns around its joint");
    }

    // On a rider: the soft beginning, the end, and again.
    std::vector<GestureAnimations> gestures = {{MadeAnimation(bent, assets, FigureKind::SPORT).bake(), MadeAnimation(bent, assets, FigureKind::CRUISER).bake()}};
    const AnimationSet set(assets.animations, gestures);
    const auto turnOf = [&](float time, GestureEnd end) {
        RiderLook look;
        look.speed = 30;
        look.gesture = 0;
        look.gesture_time = time;
        look.gesture_end = end;
        RiderPose pose;
        poseRider(set, look, 0, {}, pose);
        return 1 - std::abs(pose.bones[LEFT_ARM].rotation.w);
    };
    const float full = turnOf(0.5f, GestureEnd::STOPS);
    expect(full > 0.1f && turnOf(0.99f, GestureEnd::STOPS) < full / 4, "one that stops ends softly");
    expect(turnOf(1.5f, GestureEnd::STAYS) == full && turnOf(5, GestureEnd::REPEATS) == full, "others stay or go on");
}

void testFolder() {
    std::puts("a mod's folder:");
    namespace fs = std::filesystem;
    const fs::path mods = fs::temp_directory_path() / "or64_movements_test";
    fs::remove_all(mods);
    fs::create_directories(mods / "handmade");
    writeModFile(mods / "handmade" / "mod.json", R"({"id": "handmade", "version": 1, "name": "By hand", "kind": "gameplay"})");
    const std::string script = "-- my own\nreturn nil\n";
    writeModFile(mods / "handmade" / "main.lua", script);
    MovementDocument document(mods);
    expect(document.mod() == MovementDocument::FIRST_MOD && document.isSaved() && document.entries().empty(), "a new one");
    document.change(wave());
    document.rename("wave");
    document.rename("Not A Name");
    expect(!document.isSaved() && document.name() == "wave", "it has a name");
    expect(document.undo() && document.animation().keys.empty() && document.redo() && document.animation().keys.size() == 3, "undo and redo");
    document.setUse(MovementUse::TAUNTS);
    expect(document.save() == MovementDocument::Saved::YES && document.isSaved(), "it is saved, and its lines with it");
    std::printf("%s", readModFile(mods / "my_animations" / "main.lua").c_str());
    document.setUse(MovementUse::FINISHES);
    document.save();
    std::vector<std::string> problems;
    const std::vector<Mod> read = readMods(mods, problems);
    const auto ours = std::ranges::find(read, "my_animations", [](const Mod& mod) { return mod.info.id; });
    expect(problems.empty() && ours != read.end() && ours->files.contains("anims/anim_wave.json"), "the mod has the file");
    const std::string& lines = ours->files.at("main.lua");
    expect(lines.find("rider_taunts") == std::string::npos && lines.find("rider_finishes") != std::string::npos && std::ranges::count(lines, '\n') == 3, "each line once");
    const std::optional<Mod> sent = unpackMod(packMod(*ours));
    expect(sent && sent->files == ours->files, "and it is sent to others online");

    document.begin({});
    expect(document.name() == MovementDocument::FIRST_NAME && document.animation().keys.empty(), "another one");
    document.rename("wave");
    expect(document.isNameTaken(), "whose name is taken");
    expect(document.entries().size() == 1 && document.open(0) && document.name() == "wave" && document.use() == MovementUse::FINISHES && document.animation().keys.size() == 3 && !document.isNameTaken(), "it is opened again");

    while (document.mod() != "handmade") {
        document.nextMod(1);
    }
    expect(document.save() == MovementDocument::Saved::WITHOUT_LINES && readModFile(mods / "handmade" / "main.lua") == script, "somebody's own script stays as it is");
    AnimationFile walk = wave();
    walk.figure = FigureKind::FOOT;
    document.change(walk);
    expect(document.save() == MovementDocument::Saved::YES && readModFile(mods / "handmade" / "mod.json").find("\"base:anim_pedestrian_walk\": \"handmade:anim_wave\"") != std::string::npos, "for people on foot it replaces how they walk");
    problems.clear();
    expect(readMods(mods, problems).size() == 2 && problems.empty(), "and the mod is still right");
    walk.from = *TextId::parse("base:anim_pedestrian_run");
    document.change(walk);
    document.save();
    const std::string description = readModFile(mods / "handmade" / "mod.json");
    expect(description.find("pedestrian_run") != std::string::npos && description.find("pedestrian_walk") == std::string::npos, "from another one it replaces only that");
    document.change(wave());
    document.save();
    expect(readModFile(mods / "handmade" / "mod.json").find("anim_wave") == std::string::npos, "and made a rider's, none");
    writeModFile(mods / "handmade" / "anims" / "anim_other.glb", "");
    document.rename("other");
    expect(document.isHidden(), "a .glb of that name would be taken instead");

    writeModFile(mods / "handmade" / "anims" / "anim_wave.json", "{");
    const auto broken = std::ranges::find(document.entries(), "handmade: wave", [&](const MovementDocument::Entry& entry) { return document.entryName(entry); });
    expect(broken != document.entries().end() && !document.open(static_cast<std::size_t>(broken - document.entries().begin())) && !document.problem().empty(), "a broken file isn't opened");
    fs::remove_all(mods);
}

}  // namespace

int main() {
    testFile();
    testKeys();
    testPlaying({});
    testFolder();
    const std::vector<std::uint8_t> rom = readWholeFile(TEST_ROM);
    if (const std::optional<Assets> assets = rom.empty() ? std::nullopt : loadAssets(rom)) {
        testWithRom(*assets);
    } else {
        std::puts("nothing was compared with the game's own animations: no ROM");
    }
    return finishTest("movements_test");
}
