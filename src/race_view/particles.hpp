// Sparks, dust, smoke and water: small pictures that fly off where something hits or scrapes, told by the race's events.
// And what comes out of a tazer, a cattle prod and a can of mace while they are used. From the decomp's
// src/world/particle.c, and src/physics/attack.c for the weapons.
//
//     particles.tell(events, players, eyes, bugs, step_seconds);   // events that are certain
//     particles.move(ground, seconds);                             // for each picture
//     for (const Particle& particle : particles.all()) { scene.sprites.push_back(spriteOf(particle, pictures)); }
//
// It has random numbers of its own, so nothing in here changes a race. The original has room for 35 of them and makes fewer
// in a split screen. Here there are always as many as with one player there.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "assets/assets.hpp"
#include "game/core/random.hpp"
#include "game/physics/ride.hpp"
#include "render/asset_upload.hpp"
#include "render/scene.hpp"
#include "rider_sight.hpp"

enum class ParticleKind : std::uint8_t { CLOD, CLOD_PUFF, DUST, SMOKE, WATER, BARK, WOOD, GRASS, SPARK, MACE, ZAP };
constexpr std::size_t PARTICLE_KIND_COUNT = 11;

struct Particle {
    ParticleKind kind = ParticleKind::SPARK;
    Vec3f place;
    Vec3f velocity;
    float age = 0;   // seconds
    float life = 1;  // so long
    float size = 1;  // times its picture's, whose pixels are the N64's: it doesn't get smaller with the distance
};

class Particles {
public:
    // `is_player`: the original makes fewer for the others. `eyes`: of all views; what is far from them isn't made.
    void tell(std::span<const RideEvent> events, const std::function<bool(RiderId)>& is_player, std::span<const Vec3f> eyes, const OriginalBugs& bugs,
              float step_seconds);
    // The same smoke from a tire that slides, for each step of it.
    void addSliding(const Vec3f& place, const Vec3f& velocity, std::span<const Vec3f> eyes, const OriginalBugs& bugs, float step_seconds);
    void add(const Particle& particle) { m_all.push_back(particle); }
    void move(const Ground& ground, float seconds);
    const std::vector<Particle>& all() const { return m_all; }

private:
    struct Launch {
        ParticleKind kind;
        int count;
        Vec3f place;
        Vec3f velocity;     // that all of them have
        Vec3f direction;    // in which they fly off, and how much each may be turned away from it, in radians
        float spread;
        float speed, speed_more;  // each value has a random part, up to that
        float life, life_more;
    };
    void launch(const Launch& launch, const OriginalBugs& bugs);
    // What flies up where a body hits the ground or slides over it.
    void addHitDebris(const RideEvent& event, bool is_few, const OriginalBugs& bugs);
    void addSlideDebris(const RideEvent& event, bool is_few, const OriginalBugs& bugs);
    void addScrapeSparks(const RideEvent& event, bool is_few, const OriginalBugs& bugs);
    void addTireSmoke(const RideEvent& event, const OriginalBugs& bugs);
    void addSpray(const RideEvent& event, const OriginalBugs& bugs);

    std::vector<Particle> m_all;
    Random m_random;
};

// What comes out of a weapon now. `seconds` goes on from picture to picture: the sparks are shaken 30 times in each.
std::vector<Particle> weaponParticles(const WeaponSpray& spray, const Vec3f& body, std::uint32_t rider, double seconds);

// Whether something is in the ground, and that place there.
bool findGround(const Ground& ground, const Vec3f& place, GroundPoint& below);

struct EffectKinds;
// `mods`: what they have put in its place, see effects.hpp.
Sprite spriteOf(const Particle& particle, const Assets& assets, const UploadedAssets& uploaded, const EffectKinds* mods = nullptr);
