// Smoke, fire, sparks and whatever else mods want to fly around: many small pictures, out of a file of the mod's such as
// effects/effect_fire.json. When and where is told by cues, see game/cues.hpp.
//
//     effects.begin();
//     effects.tell(cues, step, steps_per_second);   // as often as one likes
//     effects.move(ground, seconds, source_of);     // for each picture
//     effects.addTo(sprites, assets, uploaded);
//
// It has random numbers of its own, and nothing in here changes a race. docs/modding.md lists all that such a file can have.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets/assets.hpp"
#include "core/json.hpp"
#include "game/core/quat.hpp"
#include "game/core/random.hpp"
#include "game/cues.hpp"
#include "game/rider_id.hpp"
#include "particles.hpp"
#include "render/asset_upload.hpp"
#include "render/scene.hpp"

struct EffectKind {
    struct Range {
        float least = 0, most = 0;
    };
    TextId picture;        // empty: the game's puff of smoke
    TextureId texture;     // that one, of a mod
    float shape = 1;       // its height for a width of 1
    int count = 0;         // so many at once when it begins
    float per_second = 0;  // and so many more as long as it goes on
    float seconds = 0;     // that is, unless it is asked for with loop = true
    Range life = {1, 1};   // seconds of each picture
    Range speed;           // metres a second
    Vec3f direction = {0, 0, 1};  // ahead, to the left, up; as its rider, its vehicle or the world
    float spread = 180;    // degrees away from it: 180 is everywhere
    float area = 0;        // metres around the place where they begin
    float size = 0.5f, end_size = 0.5f;  // metres
    Rgba color, end_color;
    float gravity = 0;     // metres a second, each second
    float drag = 0;        // how much of its speed it loses in a second: 0 to 1
    float keeps_speed = 0; // how much of its rider's or vehicle's speed it has: 0 to 1
    Range spin;            // degrees a second, to either side
    std::optional<float> bounce;  // how much of its speed it springs back from the ground with; nothing: it goes through
    bool ignores_light = false;   // the night doesn't make it darker
    std::optional<ParticleKind> of_game;  // it looks and moves like one of the game's; only the numbers above `direction` count
};

struct EffectKinds {
    std::map<TextId, EffectKind> kinds;  // the mods', by "my_mod:effect_fire"
    // What the game's own ones look like now, by ParticleKind: only their picture, sizes and colours.
    std::array<std::optional<EffectKind>, PARTICLE_KIND_COUNT> looks;
};

// Without the picture. Nothing if there is something wrong: then `problem` says what.
std::optional<EffectKind> readEffect(std::string_view json, std::string& problem);

// One of the game's or of the mods'. Null: there is none with that name.
const EffectKind* findEffect(const EffectKinds* kinds, const TextId& id);
// Some of the names of such a file, for one that is there already. Others are left alone: Blender writes some of its own. `size`: of the
// game's own ones, how many times as large.
bool changeEffect(EffectKind& kind, const Json::Object& changes, float& size, std::string& problem);

class Effects {
public:
    explicit Effects(const EffectKinds* kinds) : m_kinds(kinds) {}

    void tell(const Cues& cues, std::uint32_t step, int steps_per_second);
    struct Source {
        Vec3f place;
        Quat rotation;
        Vec3f velocity;
    };
    using SourceOf = std::function<std::optional<Source>(const Cue&)>;  // of its rider, vehicle or object; nothing: not in the picture
    void move(const Ground& ground, float seconds, std::span<const Vec3f> eyes, const SourceOf& source_of);
    // For something that goes on and on: as many as belong to these seconds.
    void emit(const std::shared_ptr<const EffectKind>& kind, const Source& source, float size, float seconds, std::span<const Vec3f> eyes);
    // A single picture, with a kind of its own.
    void add(EffectKind kind, const Vec3f& place, const Vec3f& velocity, float turn, float spin);
    // `daylight`: how bright those of mods are that don't ignore the light.
    void addTo(std::vector<Sprite>& sprites, const Assets& assets, const UploadedAssets& uploaded, const Rgba& daylight = {}) const;
    std::size_t count() const { return m_all.size() + m_of_game.all().size(); }

private:
    struct Emitter {
        const EffectKind* kind = nullptr;
        Cue cue;
        float left = 0;   // seconds
        float owed = 0;   // parts of a picture
        bool has_begun = false;
    };
    struct Piece {
        const EffectKind* kind = nullptr;
        Vec3f place, velocity;
        float age = 0, life = 1;
        float size = 1;  // times its kind's
        float turn = 0, spin = 0;  // radians
        std::shared_ptr<const EffectKind> own_kind;  // to keep `kind`, if nobody else does
    };
    void launch(const EffectKind& kind, float size, const Source& source, int count, const std::shared_ptr<const EffectKind>& own_kind = nullptr);
    float pick(const EffectKind::Range& range);

    const EffectKinds* m_kinds;
    std::uint32_t m_last_number = 0;
    std::map<std::uint32_t, Emitter> m_emitters;  // by the cue's number
    std::vector<Piece> m_all;
    Particles m_of_game;
    Random m_random;
};

// `t`: how far its life is, 0 to 1. `scale`: times the kind's size.
Sprite spriteOf(const EffectKind& kind, const Vec3f& place, float t, float scale, const Assets& assets, const UploadedAssets& uploaded);
