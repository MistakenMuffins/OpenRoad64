#include "particles.hpp"

#include <algorithm>
#include <cmath>

#include "assets/asset_names.hpp"
#include "effects.hpp"
#include "game/core/numbers.hpp"

namespace {

constexpr float ORIGINAL_FRAMES_PER_SECOND = 30;
constexpr float SEEN_FROM = 40;      // metres
constexpr float LEAST_SLIDE = 5;     // metres a second along the ground
constexpr float LEAST_HIT = 7.5f;    // metres a second
constexpr float KEPT_SPEED = 0.9f;   // of the thing that they come from
constexpr float SIZE = 0.5f, SIZE_MORE = 0.2f;

// How each kind moves.
struct Movement {
    ParticleKind on_ground;  // what it turns into there
    float gravity;
    float drag;     // what is left of its speed after one of the original's frames
    float bounce;   // how much of the speed into the ground it loses: 1: it slides on; 1.5: it springs back at half. 0: it goes through
    bool ends_on_ground = false;
};
constexpr Movement MOVEMENTS[PARTICLE_KIND_COUNT] = {
    {ParticleKind::CLOD_PUFF, 14, 0.99f, 1.5f}, {ParticleKind::CLOD_PUFF, 0, 0.96f, 0}, {ParticleKind::DUST, 0, 0.96f, 0},
    {ParticleKind::SMOKE, 0, 0.96f, 0},         {ParticleKind::WATER, 10, 0.98f, 1, true}, {ParticleKind::BARK, 14, 0.99f, 1.5f},
    {ParticleKind::WOOD, 0, 0.99f, 0},          {ParticleKind::GRASS, 5, 0.97f, 0},     {ParticleKind::SPARK, 0, 0.99f, 0},
    {ParticleKind::MACE, 0, 1, 0},              {ParticleKind::ZAP, 0, 1, 0},
};
const Movement& movementOf(ParticleKind kind) { return MOVEMENTS[static_cast<std::size_t>(kind)]; }

Vec3f alongGround(const RideEvent& event) { return RR_vec3Reject(event.velocity, event.normal); }
bool isGrass(Surface surface) { return surface == Surface::GRASS || surface == Surface::SHOULDER_GRASS; }
bool isDirt(Surface surface) { return surface == Surface::DIRT || surface == Surface::SHOULDER_DIRT; }

}  // namespace

void Particles::launch(const Launch& launch, const OriginalBugs& bugs) {
    // ORIGINAL BUG: these numbers are never below 0, so all of them are turned to the same side.
    const bool all_to_one_side = bugs.has(OriginalBug::SPARKS_TO_ONE_SIDE);
    const auto part = [&] { return all_to_one_side ? RR_rand01(m_random) : 2 * RR_rand01(m_random) - 1; };
    for (int i = 0; i < launch.count; i++) {
        Vec3f axis;
        axis.x = part();
        axis.y = part();
        axis.z = part();
        const Vec3f heading = RR_vec3RotateAxis(launch.direction, RR_vec3Cross(launch.direction, axis), RR_randF(m_random, launch.spread));
        Particle particle;
        particle.kind = launch.kind;
        particle.place = launch.place;
        particle.velocity = RR_vec3Add(launch.velocity, RR_vec3Scale(heading, launch.speed + RR_randF(m_random, launch.speed_more)));
        particle.life = launch.life + RR_randF(m_random, launch.life_more);
        particle.size = SIZE + RR_randF(m_random, SIZE_MORE);
        m_all.push_back(particle);
    }
}

void Particles::addHitDebris(const RideEvent& event, bool is_few, const OriginalBugs& bugs) {
    if (RR_vec3Length(event.velocity) < LEAST_HIT) {
        return;
    }
    Launch debris = {ParticleKind::SPARK, 0, event.place, RR_vec3Scale(alongGround(event), KEPT_SPEED), event.normal, 1, 2, 2, 0.3f, 0.2f};
    if (event.surface == Surface::WATER) {
        debris.kind = ParticleKind::WATER;
        debris.count = RR_randI(m_random, 3) + 3;
    } else if (isGrass(event.surface)) {
        debris.kind = ParticleKind::CLOD;
        debris.count = 1;
    } else if (isDirt(event.surface)) {
        debris.kind = ParticleKind::DUST;
        debris.count = 1;
    } else if (event.surface == Surface::FENCE_WOOD) {
        debris.kind = ParticleKind::WOOD;
        debris.count = RR_randI(m_random, 2) + 2;
    } else {
        debris.count = RR_randI(m_random, 3) + 3;
    }
    if (is_few) {
        debris.count /= 2;
    }
    launch(debris, bugs);
}

void Particles::addSlideDebris(const RideEvent& event, bool is_few, const OriginalBugs& bugs) {
    const Vec3f slide = alongGround(event);
    if (RR_vec3Length(slide) < LEAST_SLIDE) {
        return;
    }
    Vec3f back = RR_vec3Scale(slide, -1);
    RR_vec3Normalize(back);
    Launch debris = {ParticleKind::SPARK, 0, event.place, slide, back, 0.65f, 8, 10, 0.3f, 0.2f};
    if (event.surface == Surface::WATER) {
        debris.kind = ParticleKind::WATER;
        debris.count = RR_randI(m_random, 2) + 3;
    } else if (isGrass(event.surface)) {
        debris.kind = ParticleKind::CLOD;
        debris.count = RR_randI(m_random, 2) + 2;
        debris.life = 1.5f;
        debris.life_more = 0.5f;
    } else if (isDirt(event.surface)) {
        debris.kind = ParticleKind::DUST;
        debris.count = 1;
    } else if (event.surface == Surface::TREES) {
        debris.kind = ParticleKind::BARK;
        debris.count = RR_randI(m_random, 2) + 2;
    } else if (event.surface == Surface::FENCE_WOOD) {
        debris.kind = ParticleKind::WOOD;
        debris.count = RR_randI(m_random, 2) + 3;
    } else {
        debris.count = RR_randI(m_random, 3) + 3;
    }
    if (is_few) {
        debris.count /= 2;
    }
    launch(debris, bugs);
}

void Particles::addScrapeSparks(const RideEvent& event, bool is_few, const OriginalBugs& bugs) {
    const Vec3f slide = alongGround(event);
    if (RR_vec3Length(slide) < LEAST_SLIDE) {
        return;
    }
    Vec3f back = RR_vec3Scale(slide, -1);
    RR_vec3Normalize(back);
    launch({ParticleKind::SPARK, is_few ? 2 : 4, event.place, slide, back, 0.65f, 8, 10, 0.3f, 0.2f}, bugs);
}

void Particles::addTireSmoke(const RideEvent& event, const OriginalBugs& bugs) {
    if (RR_vec3Length(event.velocity) >= LEAST_HIT) {
        launch({ParticleKind::SMOKE, 1, event.place, RR_vec3Scale(alongGround(event), KEPT_SPEED), event.normal, 1, 2, 2, 0.3f, 0.2f}, bugs);
    }
}

void Particles::addSliding(const Vec3f& place, const Vec3f& velocity, std::span<const Vec3f> eyes, const OriginalBugs& bugs, float step_seconds) {
    constexpr float PER_SECOND = 8;
    const bool is_seen = std::ranges::any_of(eyes, [&](const Vec3f& eye) { return RR_vec3DistanceSq(eye, place) < SEEN_FROM * SEEN_FROM; });
    if (is_seen && RR_rand01(m_random) < PER_SECOND * step_seconds) {
        launch({ParticleKind::SMOKE, 1, place, RR_vec3Scale(velocity, KEPT_SPEED), {0, 0, 1}, 1, 1, 2, 0.4f, 0.3f}, bugs);
    }
}

// Some of the ground, thrown up by a wheel or by somebody who slides over it.
void Particles::addSpray(const RideEvent& event, const OriginalBugs& bugs) {
    const Vec3f slide = alongGround(event);
    if (RR_vec3Length(slide) < LEAST_SLIDE) {
        return;
    }
    ParticleKind kind = ParticleKind::SMOKE;
    if (isGrass(event.surface)) {
        kind = ParticleKind::GRASS;
    } else if (isDirt(event.surface)) {
        kind = ParticleKind::DUST;
    } else if (event.surface != Surface::ROAD && event.surface != Surface::ROCK) {
        return;
    }
    launch({kind, 1, event.place, RR_vec3Scale(slide, KEPT_SPEED), event.normal, 1, 2, 2, 0.5f, 0.25f}, bugs);
}

void Particles::tell(std::span<const RideEvent> events, const std::function<bool(RiderId)>& is_player, std::span<const Vec3f> eyes, const OriginalBugs& bugs,
                     float step_seconds) {
    for (const RideEvent& event : events) {
        const auto is_near = [&](const Vec3f& eye) { return RR_vec3DistanceSq(eye, event.place) < SEEN_FROM * SEEN_FROM; };
        if (std::ranges::none_of(eyes, is_near)) {
            continue;
        }
        const bool is_few = !is_player(event.rider);
        switch (event.kind) {
            case RideEventKind::HIT_DEBRIS: addHitDebris(event, is_few, bugs); break;
            case RideEventKind::SCRAPE: addSlideDebris(event, is_few, bugs); break;
            case RideEventKind::WALL_SPARKS: addScrapeSparks(event, is_few, bugs); break;
            case RideEventKind::TIRE_SMOKE: addTireSmoke(event, bugs); break;
            case RideEventKind::WHEEL_SPRAY:
                if (!is_few && RR_rand01(m_random) < event.strength * step_seconds * ORIGINAL_FRAMES_PER_SECOND) {
                    addSpray(event, bugs);
                }
                break;
            case RideEventKind::RIDER_SPRAY:
                if (!is_few) {
                    addSpray(event, bugs);
                }
                break;
            default: break;
        }
    }
}

bool findGround(const Ground& ground, const Vec3f& place, GroundPoint& below) {
    below.x = place.x * GROUND_UNITS_PER_METRE;
    below.y = place.y * GROUND_UNITS_PER_METRE;
    below.z = (place.z + 1) * GROUND_UNITS_PER_METRE;  // it may be in the ground already
    return RR_objUpdateGround(ground, below) && place.z < below.z / GROUND_UNITS_PER_METRE;
}

void Particles::move(const Ground& ground, float seconds) {
    if (seconds <= 0) {
        return;
    }
    for (Particle& particle : m_all) {
        const Movement& movement = movementOf(particle.kind);
        particle.velocity.z -= movement.gravity * seconds;
        particle.velocity = RR_vec3Scale(particle.velocity, std::pow(movement.drag, seconds * ORIGINAL_FRAMES_PER_SECOND));
        particle.place = RR_vec3Add(particle.place, RR_vec3Scale(particle.velocity, seconds));
        particle.age += seconds;
        if (movement.bounce == 0) {
            continue;
        }
        GroundPoint below;
        if (!findGround(ground, particle.place, below)) {
            continue;
        }
        particle.place.z = below.z / GROUND_UNITS_PER_METRE;
        const float into = RR_vec3Dot(particle.velocity, below.now.normal);
        particle.velocity = RR_vec3Add(particle.velocity, RR_vec3Scale(below.now.normal, -movement.bounce * into));
        particle.kind = movement.on_ground;
        if (movement.ends_on_ground) {
            particle.age = particle.life;
        }
    }
    std::erase_if(m_all, [](const Particle& particle) { return particle.age >= particle.life; });
}

// --- Weapons ---

std::vector<Particle> weaponParticles(const WeaponSpray& spray, const Vec3f& body, std::uint32_t rider, double seconds) {
    constexpr float SPARKS_FLY = 0.4f;  // metres
    std::vector<Particle> particles;
    if (spray.kind == WeaponSpray::Kind::NONE) {
        return particles;
    }
    const Vec3f start = RR_vec3Add(body, spray.from_body);
    if (spray.kind == WeaponSpray::Kind::MACE) {
        particles.push_back({ParticleKind::MACE, start, {}, spray.part, 1, SIZE});
        return particles;
    }
    // Three sparks run along the blow, three times over, each a third behind the one before. The last two are shaken.
    Random random = {static_cast<std::uint32_t>(seconds * ORIGINAL_FRAMES_PER_SECOND) * 31 + rider};
    RR_randNext(random);
    const auto around = [&](float most) { return RR_randF(random, 2 * most) - most; };
    constexpr struct {
        float ahead, place_shake, age_shake;
    } SPARKS[] = {{0, 0, 0}, {0.33f, 0.1f, 0.125f}, {0.66f, 0.05f, 0.1f}};
    for (const auto& [ahead, place_shake, age_shake] : SPARKS) {
        const float age = std::fmod(spray.part * 3 + ahead, 1.0f);
        Particle spark = {ParticleKind::ZAP, RR_vec3Add(start, RR_vec3Scale(spray.direction, age * SPARKS_FLY)), {}, age, 1, 1.2f};
        spark.place = RR_vec3Add(spark.place, {around(place_shake), around(place_shake), around(place_shake)});
        spark.age = RR_clampF(age + around(age_shake), 0, 1);
        particles.push_back(spark);
    }
    return particles;
}

// --- Pictures ---

Sprite spriteOf(const Particle& particle, const Assets& assets, const UploadedAssets& uploaded, const EffectKinds* mods) {
    const float t = RR_clampF(particle.age / particle.life, 0, 1);  // how far its life is
    if (mods != nullptr && mods->looks[static_cast<std::size_t>(particle.kind)]) {
        return spriteOf(*mods->looks[static_cast<std::size_t>(particle.kind)], particle.place, t, particle.size / (SIZE + SIZE_MORE / 2), assets, uploaded);
    }
    Sprite sprite;
    SpriteNumber picture = SPRITE_SPARK;
    float size = particle.size;
    // Smoke and the like grow and fade.
    const auto cloud = [&](Rgba color, float fades_from, Rgba second) {
        picture = SPRITE_SMOKE_PUFF_1;
        size *= t + 0.5f;
        color.alpha = fades_from - t * 0.75f;
        sprite.color = color;
        sprite.second_color = second;
        sprite.colors = PictureColors::TWO_COLORS;
    };
    switch (particle.kind) {
        case ParticleKind::CLOD:
            picture = SPRITE_CLOD_1;
            size *= 0.5f;
            break;
        case ParticleKind::CLOD_PUFF: cloud({0.36f, 0.27f, 0.25f}, 0.85f, {0.3f, 0.4f, 0.2f}); break;
        case ParticleKind::DUST: cloud({0.41f, 0.3f, 0.27f}, 0.85f, {0.4f, 0.5f, 0.2f}); break;
        case ParticleKind::SMOKE: cloud({0.3f, 0.3f, 0.3f}, 0.8f, {0.3f, 0.3f, 0.5f}); break;
        case ParticleKind::MACE: cloud({0.8f, 0.35f, 0.35f}, 0.85f, {0.3f, 0.3f, 0.5f}); break;
        case ParticleKind::WATER:
            picture = SPRITE_STONE_GREY_1;  // a drop
            size *= 0.5f;
            sprite.color = {0.75f, 1, 0.75f, 1 - t * 0.75f};
            break;
        case ParticleKind::BARK:
            picture = SPRITE_STONE_BROWN_1;
            size *= 0.5f;
            break;
        case ParticleKind::WOOD: sprite.color = {1, 0.75f, 0.25f}; break;
        case ParticleKind::GRASS:
            size *= 1.1f;
            sprite.color = {0.05f, 0.55f, 0};
            break;
        case ParticleKind::SPARK: sprite.color = {1, 1 - t, 0, 1 - t * 0.5f}; break;  // from yellow to red
        case ParticleKind::ZAP: sprite.color = {t * 0.5f + 0.45f, t * 0.5f + 0.45f, 1 - t * 0.05f, 1 - t * t * 0.75f}; break;
    }
    const TextId id = baseId(picture);
    const Texture* const texture = assets.sprites.find(id);
    sprite.texture = uploaded.sprite(id);
    sprite.position = {particle.place.x, particle.place.y, particle.place.z};
    sprite.width = texture != nullptr ? size * static_cast<float>(texture->width) : 0;
    sprite.height = texture != nullptr ? size * static_cast<float>(texture->height) : 0;
    sprite.unit = SpriteUnit::SCREEN;
    return sprite;
}
