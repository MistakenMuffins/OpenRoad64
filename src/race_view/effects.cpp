#include "effects.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "assets/asset_names.hpp"
#include "assets/heard_names.hpp"
#include "core/json.hpp"
#include "game/core/numbers.hpp"

namespace {

constexpr std::size_t MOST_PIECES = 20'000;  // against files that want too much
constexpr float SEEN_FROM = 400;             // metres: further away none are made
constexpr float LATE_SECONDS = 1;            // online: what is older when it is first heard of isn't shown any more
constexpr float RADIANS = std::numbers::pi_v<float> / 180;
static_assert(std::size(GAME_EFFECTS) == PARTICLE_KIND_COUNT);

// How the game's own ones fly when a mod asks for them, about as in particles.cpp.
std::array<EffectKind, PARTICLE_KIND_COUNT> gameEffects() {
    std::array<EffectKind, PARTICLE_KIND_COUNT> effects;
    for (std::size_t i = 0; i < effects.size(); i++) {
        EffectKind& effect = effects[i];
        const auto kind = static_cast<ParticleKind>(i);
        const bool is_spark = kind == ParticleKind::SPARK || kind == ParticleKind::ZAP;
        effect.of_game = kind;
        effect.count = is_spark ? 8 : 4;
        effect.per_second = is_spark ? 40 : 15;
        effect.life = is_spark ? EffectKind::Range{0.3f, 0.5f} : EffectKind::Range{0.5f, 1};
        effect.speed = is_spark ? EffectKind::Range{2, 6} : EffectKind::Range{1, 3};
        effect.spread = 60;
        effect.keeps_speed = 0.9f;
    }
    return effects;
}
const std::array<EffectKind, PARTICLE_KIND_COUNT> THE_GAMES = gameEffects();

// --- Reading ---

class EffectReader {
public:
    EffectReader(const Json::Object& object, std::string& problem) : m_object(object), m_problem(problem) {}

    void number(const char* name, float& value, float least, float most) {
        if (const Json* const json = take(name)) {
            value = toNumber(name, *json, least, most);
        }
    }
    // A number, or two of which any between them is picked: [1, 2].
    void range(const char* name, EffectKind::Range& range, float least, float most) {
        const Json* const json = take(name);
        if (json == nullptr) {
            return;
        }
        const Json::List* const list = json->as<Json::List>();
        if (list != nullptr && list->size() != 2) {
            fail(name, "must be a number, or two of them: [1, 2]");
            return;
        }
        range.least = toNumber(name, list != nullptr ? (*list)[0] : *json, least, most);
        range.most = toNumber(name, list != nullptr ? (*list)[1] : *json, least, most);
        if (range.least > range.most) {
            std::swap(range.least, range.most);
        }
    }
    void direction(const char* name, Vec3f& value) {
        const Json* const json = take(name);
        if (json == nullptr) {
            return;
        }
        const Json::List* const list = json->as<Json::List>();
        if (list == nullptr || list->size() != 3) {
            fail(name, "must be three numbers: [ahead, left, up]");
            return;
        }
        value = {toNumber(name, (*list)[0], -1000, 1000), toNumber(name, (*list)[1], -1000, 1000), toNumber(name, (*list)[2], -1000, 1000)};
        if (RR_vec3Length(value) < 0.001f) {
            fail(name, "must not be [0, 0, 0]");
            return;
        }
        RR_vec3Normalize(value);
    }
    void color(const char* name, Rgba& value) {
        const Json* const json = take(name);
        if (json == nullptr) {
            return;
        }
        const std::string* const text = json->as<std::string>();
        constexpr std::string_view DIGITS = "0123456789abcdef";
        std::array<float, 3> parts{};
        bool is_right = text != nullptr && text->size() == 7 && text->front() == '#';
        for (std::size_t i = 0; is_right && i < 6; i++) {
            const char c = (*text)[i + 1];
            const std::size_t digit = DIGITS.find(c >= 'A' && c <= 'F' ? static_cast<char>(c - 'A' + 'a') : c);
            is_right = digit != std::string_view::npos;
            parts[i / 2] = parts[i / 2] * 16 + static_cast<float>(digit);
        }
        if (!is_right) {
            fail(name, "must be a colour such as \"#ff8000\"");
            return;
        }
        value = {parts[0] / 255, parts[1] / 255, parts[2] / 255, value.alpha};
    }
    void flag(const char* name, bool& value) {
        if (const Json* const json = take(name)) {
            json->as<bool>() != nullptr ? void(value = *json->as<bool>()) : fail(name, "must be true or false");
        }
    }
    void picture(const char* name, TextId& value) {
        if (const Json* const json = take(name)) {
            const std::string* const text = json->as<std::string>();
            const std::optional<TextId> id = text != nullptr ? TextId::parse(*text) : std::nullopt;
            if (!id || !std::string_view(id->text()).substr(id->mod().size() + 1).starts_with("sprite_")) {
                fail(name, "must be a picture such as \"my_mod:sprite_flame\"");
                return;
            }
            value = *id;
        }
    }
    const Json* take(const char* name) {
        m_known.push_back(name);
        const auto found = std::ranges::find(m_object, name, [](const auto& entry) { return std::string_view(entry.first); });
        return found != m_object.end() ? &found->second : nullptr;
    }
    // Something that we don't know is most likely a typing mistake.
    void finish() {
        for (const auto& [name, value] : m_object) {
            if (std::ranges::find(m_known, std::string_view(name)) == m_known.end()) {
                fail(name, "isn't known");
            }
        }
    }

private:
    float toNumber(std::string_view name, const Json& json, float least, float most) {
        const double* const number = json.as<double>();
        if (number == nullptr || !(*number >= least && *number <= most)) {
            fail(name, "must be from " + std::to_string(least) + " to " + std::to_string(most));
            return least;
        }
        return static_cast<float>(*number);
    }
    void fail(std::string_view name, const std::string& what) {
        if (m_problem.empty()) {
            m_problem = "\"" + std::string(name) + "\" " + what;
        }
    }

    const Json::Object& m_object;
    std::string& m_problem;
    std::vector<std::string_view> m_known;
};

}  // namespace

std::optional<EffectKind> readEffect(std::string_view json, std::string& problem) {
    problem.clear();
    const std::optional<Json> read = parseJson(json, problem);
    const Json::Object* const object = read ? read->as<Json::Object>() : nullptr;
    if (object == nullptr) {
        problem = problem.empty() ? "must be an object: { ... }" : problem;
        return std::nullopt;
    }
    EffectReader reader(*object, problem);
    EffectKind kind;
    reader.picture("picture", kind.picture);
    float count = 0;
    reader.number("count", count, 0, 1000);
    kind.count = static_cast<int>(count);
    reader.number("per_second", kind.per_second, 0, 1000);
    reader.number("seconds", kind.seconds, 0, 600);
    reader.range("life", kind.life, 0.01f, 60);
    reader.range("speed", kind.speed, 0, 1000);
    reader.direction("direction", kind.direction);
    reader.number("spread", kind.spread, 0, 180);
    reader.number("area", kind.area, 0, 1000);
    reader.number("size", kind.size, 0, 1000);
    kind.end_size = kind.size;
    reader.number("end_size", kind.end_size, 0, 1000);
    reader.color("color", kind.color);
    kind.end_color = kind.color;
    reader.color("end_color", kind.end_color);
    reader.number("opacity", kind.color.alpha, 0, 1);
    kind.end_color.alpha = kind.color.alpha;
    reader.number("end_opacity", kind.end_color.alpha, 0, 1);
    reader.number("gravity", kind.gravity, -1000, 1000);
    reader.number("drag", kind.drag, 0, 1);
    reader.number("keeps_speed", kind.keeps_speed, 0, 1);
    reader.range("spin", kind.spin, 0, 10000);
    if (reader.take("bounce") != nullptr) {
        reader.number("bounce", kind.bounce.emplace(), 0, 1);
    }
    reader.flag("ignore_lighting", kind.ignores_light);
    reader.finish();
    if (problem.empty() && kind.count == 0 && kind.per_second == 0) {
        problem = "needs \"count\", \"per_second\" or both";
    }
    return problem.empty() ? std::optional(std::move(kind)) : std::nullopt;
}

bool changeEffect(EffectKind& kind, const Json::Object& changes, float& size, std::string& problem) {
    problem.clear();
    EffectReader reader(changes, problem);
    reader.number("per_second", kind.per_second, 0, 1000);
    reader.range("life", kind.life, 0.01f, 60);
    reader.range("speed", kind.speed, 0, 1000);
    reader.number("spread", kind.spread, 0, 180);
    if (kind.of_game) {
        reader.number("size", size, 0, 20);
        return problem.empty();  // all else of them is as it is
    }
    reader.number("area", kind.area, 0, 1000);
    const float grows = kind.size > 0 ? kind.end_size / kind.size : 1;
    reader.number("size", kind.size, 0, 1000);
    kind.end_size = kind.size * grows;
    reader.number("end_size", kind.end_size, 0, 1000);
    if (reader.take("color") != nullptr) {
        reader.color("color", kind.color);
        kind.end_color = {kind.color.red, kind.color.green, kind.color.blue, kind.end_color.alpha};
    }
    reader.color("end_color", kind.end_color);
    reader.number("opacity", kind.color.alpha, 0, 1);
    reader.number("end_opacity", kind.end_color.alpha, 0, 1);
    reader.number("gravity", kind.gravity, -1000, 1000);
    reader.number("drag", kind.drag, 0, 1);
    reader.range("spin", kind.spin, 0, 10000);
    return problem.empty();
}

// --- Flying ---

const EffectKind* findEffect(const EffectKinds* kinds, const TextId& id) {
    if (const int number = numberIn(GAME_EFFECTS, id); number >= 0) {
        return &THE_GAMES[static_cast<std::size_t>(number)];
    }
    const auto found = kinds != nullptr ? kinds->kinds.find(id) : std::map<TextId, EffectKind>::const_iterator();
    return kinds != nullptr && found != kinds->kinds.end() ? &found->second : nullptr;
}

float Effects::pick(const EffectKind::Range& range) { return range.least + RR_randF(m_random, range.most - range.least); }

void Effects::tell(const Cues& cues, std::uint32_t step, int steps_per_second) {
    for (const StoppedCue& stopped : cues.stopped) {
        m_emitters.erase(stopped.number);
    }
    std::erase_if(m_emitters, [&](const auto& entry) {
        const auto& [number, emitter] = entry;
        return emitter.cue.lasts && !std::ranges::binary_search(cues.all, number, {}, &Cue::number);
    });
    for (const Cue& cue : cues.all) {
        const bool is_new = cue.number > m_last_number && static_cast<float>(step - cue.start_step) <= LATE_SECONDS * static_cast<float>(steps_per_second);
        const EffectKind* const kind = cue.kind == CueKind::EFFECT && (cue.lasts || is_new) && !m_emitters.contains(cue.number) ? findEffect(m_kinds, cue.what) : nullptr;
        if (kind != nullptr) {
            m_emitters[cue.number] = {kind, cue, kind->seconds};
        }
    }
    m_last_number = std::max(m_last_number, cues.last_number);
}

void Effects::launch(const EffectKind& kind, float size, const Source& source, int count, const std::shared_ptr<const EffectKind>& own_kind) {
    const Vec3f direction = RR_quatRotate(source.rotation, kind.direction);
    // Any direction across it, to turn it away from there.
    Vec3f across = RR_vec3Cross(direction, std::abs(direction.z) < 0.9f ? Vec3f{0, 0, 1} : Vec3f{1, 0, 0});
    RR_vec3Normalize(across);
    for (int i = 0; i < count && this->count() < MOST_PIECES; i++) {
        // As many to each part of the space that it may fly to.
        const float height = 1 - RR_rand01(m_random) * (1 - std::cos(kind.spread * RADIANS));
        const float around = RR_randF(m_random, 2 * std::numbers::pi_v<float>);
        const Vec3f side = RR_vec3RotateAxis(across, direction, around);
        const Vec3f heading = RR_vec3Add(RR_vec3Scale(direction, height), RR_vec3Scale(side, std::sqrt(std::max(1 - height * height, 0.0f))));
        const Vec3f velocity = RR_vec3Add(RR_vec3Scale(source.velocity, kind.keeps_speed), RR_vec3Scale(heading, pick(kind.speed)));
        const auto away = [&] { return RR_randF(m_random, 2 * kind.area) - kind.area; };
        const Vec3f place = kind.area > 0 ? RR_vec3Add(source.place, {away(), away(), away()}) : source.place;
        if (kind.of_game) {
            Particle particle;
            particle.kind = *kind.of_game;
            particle.place = place;
            particle.velocity = velocity;
            particle.life = pick(kind.life);
            particle.size = (0.5f + RR_randF(m_random, 0.2f)) * size;
            m_of_game.add(particle);
            continue;
        }
        const bool is_other_way = RR_rand01(m_random) < 0.5f;
        const float spin = pick(kind.spin) * RADIANS;
        m_all.push_back({&kind, place, velocity, 0, pick(kind.life), size, spin != 0 ? RR_randF(m_random, 2 * std::numbers::pi_v<float>) : 0, is_other_way ? -spin : spin, own_kind});
    }
}

void Effects::emit(const std::shared_ptr<const EffectKind>& kind, const Source& source, float size, float seconds, std::span<const Vec3f> eyes) {
    constexpr float LONGEST = 0.25f;  // after a pause there is no cloud of them
    if (seconds <= 0 || std::ranges::none_of(eyes, [&](const Vec3f& eye) { return RR_vec3DistanceSq(eye, source.place) < SEEN_FROM * SEEN_FROM; })) {
        return;
    }
    // By chance one more or less, which in the end makes as many as there should be.
    launch(*kind, size, source, static_cast<int>(kind->per_second * std::min(seconds, LONGEST) + RR_rand01(m_random)), kind);
}

void Effects::add(EffectKind kind, const Vec3f& place, const Vec3f& velocity, float turn, float spin) {
    if (count() < MOST_PIECES) {
        const float life = kind.life.least;
        auto own_kind = std::make_shared<const EffectKind>(std::move(kind));
        const EffectKind* const same = own_kind.get();
        m_all.push_back({same, place, velocity, 0, life, 1, turn, spin, std::move(own_kind)});
    }
}

void Effects::move(const Ground& ground, float seconds, std::span<const Vec3f> eyes, const SourceOf& source_of) {
    if (seconds <= 0) {
        return;
    }
    m_of_game.move(ground, seconds);
    for (Piece& piece : m_all) {
        const EffectKind& kind = *piece.kind;
        piece.velocity.z -= kind.gravity * seconds;
        piece.velocity = RR_vec3Scale(piece.velocity, std::pow(1 - kind.drag, seconds));
        piece.place = RR_vec3Add(piece.place, RR_vec3Scale(piece.velocity, seconds));
        piece.turn += piece.spin * seconds;
        piece.age += seconds;
        GroundPoint below;
        if (kind.bounce && findGround(ground, piece.place, below)) {
            piece.place.z = below.z / GROUND_UNITS_PER_METRE;
            const float into = std::min(RR_vec3Dot(piece.velocity, below.now.normal), 0.0f);
            piece.velocity = RR_vec3Add(piece.velocity, RR_vec3Scale(below.now.normal, -(1 + *kind.bounce) * into));
        }
    }
    std::erase_if(m_all, [](const Piece& piece) { return piece.age >= piece.life; });

    std::erase_if(m_emitters, [&](auto& entry) {
        Emitter& emitter = entry.second;
        const EffectKind& kind = *emitter.kind;
        Source source = {emitter.cue.place, {}, {}};
        if (emitter.cue.rider || emitter.cue.vehicle || emitter.cue.object) {
            const std::optional<Source> mover = source_of(emitter.cue);
            if (!mover) {
                return !emitter.cue.lasts;
            }
            source = *mover;
            source.place = RR_vec3Add(source.place, RR_quatRotate(source.rotation, emitter.cue.place));
        }
        const bool is_near = std::ranges::any_of(eyes, [&](const Vec3f& eye) { return RR_vec3DistanceSq(eye, source.place) < SEEN_FROM * SEEN_FROM; });
        int count = std::exchange(emitter.has_begun, true) ? 0 : kind.count;
        const float time = emitter.cue.lasts ? seconds : std::min(seconds, emitter.left);
        emitter.owed += kind.per_second * time;
        emitter.left -= seconds;
        count += static_cast<int>(emitter.owed);
        emitter.owed -= std::floor(emitter.owed);
        if (is_near) {
            launch(kind, emitter.cue.size, source, count);
        }
        return !emitter.cue.lasts && emitter.left <= 0;
    });
}

// --- Pictures ---

Sprite spriteOf(const EffectKind& kind, const Vec3f& place, float t, float scale, const Assets& assets, const UploadedAssets& uploaded) {
    const auto between = [t](float begin, float end) { return begin + (end - begin) * t; };
    Sprite sprite;
    float shape = kind.shape;
    if (kind.texture) {
        sprite.texture = kind.texture;
    } else {
        static const TextId s_puff = baseId(SPRITE_SMOKE_PUFF_1);
        const TextId& picture = kind.picture.empty() ? s_puff : kind.picture;
        const Texture* const texture = assets.sprites.find(picture);
        sprite.texture = uploaded.sprite(picture);
        shape = texture != nullptr && texture->width > 0 ? static_cast<float>(texture->height) / static_cast<float>(texture->width) : 1;
    }
    sprite.position = {place.x, place.y, place.z};
    sprite.width = between(kind.size, kind.end_size) * scale;
    sprite.height = sprite.width * shape;
    sprite.color = {between(kind.color.red, kind.end_color.red), between(kind.color.green, kind.end_color.green), between(kind.color.blue, kind.end_color.blue),
                    between(kind.color.alpha, kind.end_color.alpha)};
    sprite.in_fog = true;
    sprite.ignores_light = kind.ignores_light;
    return sprite;
}

void Effects::addTo(std::vector<Sprite>& sprites, const Assets& assets, const UploadedAssets& uploaded, const Rgba& daylight) const {
    for (const Particle& particle : m_of_game.all()) {
        sprites.push_back(spriteOf(particle, assets, uploaded, m_kinds));
    }
    for (const Piece& piece : m_all) {
        sprites.push_back(spriteOf(*piece.kind, piece.place, piece.age / piece.life, piece.size, assets, uploaded));
        Sprite& sprite = sprites.back();
        sprite.turn = piece.turn;
        if (!piece.kind->ignores_light) {
            sprite.color = {sprite.color.red * daylight.red, sprite.color.green * daylight.green, sprite.color.blue * daylight.blue, sprite.color.alpha};
        }
    }
}
