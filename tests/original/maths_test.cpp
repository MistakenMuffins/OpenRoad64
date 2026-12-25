// Our maths against the original's machine code, bit for bit. With "all" as the argument it takes every
// float there is for the sine and the cosine (some minutes on all cores), without it a sample.
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../check_test.hpp"
#include "calls.hpp"
#include "game/core/angles.hpp"
#include "game/core/float_mode.hpp"
#include "game/core/numbers.hpp"
#include "game/core/quat.hpp"
#include "game/core/vec.hpp"

namespace {

constexpr int WORKERS = 8;

bool isSameNumber(float a, float b) {
    return std::bit_cast<u32>(a) == std::bit_cast<u32>(b) || (std::isnan(a) && std::isnan(b));
}

// Calls the original's functions, quickly: no names, no copies.
class Maths {
public:
    explicit Maths(const OriginalGame& game) : m_program(game.program), m_console(game.program, game.rom_path) {
        m_console.boot();
        m_console.callInt("RR_atanTableInit");
    }

    u32 address(const char* name) const { return m_program.address(name); }

    // The numbers go to memory, and whole numbers and pointers into the registers a0, a1...
    u32 store(std::initializer_list<float> numbers) {
        const u32 start = m_next;
        for (const float number : numbers) {
            m_console.cpu.writeFloat(m_next, number);
            m_next += 4;
        }
        return start;
    }
    u32 store(const Vec3f& v) { return store({v.x, v.y, v.z}); }
    u32 store(const Quat& q) { return store({q.x, q.y, q.z, q.w}); }
    u32 room(int count) {
        const u32 start = m_next;
        m_next += 4 * static_cast<u32>(count);
        return start;
    }
    float number(u32 at) { return m_console.cpu.readFloat(at); }

    // Floats in front go to f12 and f14, as in the original's calling convention.
    void call(u32 function, std::initializer_list<float> floats, std::initializer_list<u32> words = {}) {
        Cpu& cpu = m_console.cpu;
        cpu.regs = Registers();
        cpu.regs.gpr[29] = static_cast<u64>(static_cast<s64>(static_cast<s32>(STACK)));
        cpu.regs.gpr[31] = static_cast<u64>(static_cast<s64>(static_cast<s32>(Cpu::HOST_RETURN)));
        int i = 0;
        for (const float value : floats) {
            cpu.regs.fpr[12 + 2 * i++] = std::bit_cast<u32>(value);
        }
        for (const u32 word : words) {
            if (i < 4) {
                cpu.regs.gpr[4 + i] = static_cast<u64>(static_cast<s64>(static_cast<s32>(word)));
            } else {
                cpu.write32(STACK + 4 * static_cast<u32>(i), word);
            }
            i++;
        }
        cpu.jumpTo(function);
        cpu.run();
        m_next = Console::SCRATCH;
    }
    float result() { return std::bit_cast<float>(static_cast<u32>(m_console.cpu.regs.fpr[0])); }
    s32 wholeResult() { return static_cast<s32>(m_console.cpu.regs.gpr[2]); }

private:
    static constexpr u32 STACK = Console::SCRATCH + 0x8000;
    const Program& m_program;
    Console m_console;
    u32 m_next = Console::SCRATCH;
};

using Bits = std::vector<float>;

// One function with random arguments: what the original and ours give for the same ones.
struct Check {
    const char* name;
    std::function<void(Maths& maths, u32 function, Random& random, Bits& original, Bits& ours)> run;
};

// Numbers of every size that the game has, and some special ones.
float anyNumber(Random& random) {
    switch (RR_randI(random, 12)) {
        case 0: return 0;
        case 1: return 1;
        case 2: return -1;
        case 3: return RR_randF(random, 40000) - 20000;
        case 4: return (RR_randF(random, 2) - 1) * 1e-4f;
        case 5: return RR_randF(random, 200) - 100;
        default: return RR_randF(random, 2) - 1;
    }
}
Vec3f anyVec3(Random& random) {
    const float x = anyNumber(random), y = anyNumber(random), z = anyNumber(random);
    return {x, y, z};
}
Quat anyQuat(Random& random) {
    const float x = anyNumber(random), y = anyNumber(random), z = anyNumber(random), w = anyNumber(random);
    return {x, y, z, w};
}
// Not (0, 0, 0, 0), which is no rotation: all that comes of it is NaN, and the console has no rule for a NaN
// that becomes a whole number, as in RR_atan2Fast.
Quat anyRotation(Random& random) {
    Quat q = anyQuat(random);
    if (q.x == 0 && q.y == 0 && q.z == 0 && q.w == 0) {
        q.w = 1;
    }
    return RR_quatNormalize(q);
}
float anyAngle(Random& random) { return RR_randF(random, 14) - 7; }

void add(Bits& bits, const Vec3f& v) { bits.insert(bits.end(), {v.x, v.y, v.z}); }
void add(Bits& bits, const Quat& q) { bits.insert(bits.end(), {q.x, q.y, q.z, q.w}); }
void addStored(Bits& bits, Maths& maths, u32 at, int count) {
    for (int i = 0; i < count; i++) {
        bits.push_back(maths.number(at + 4 * static_cast<u32>(i)));
    }
}

template <typename Ours>
Check numberFunction(const char* name, Ours ours, std::function<float(Random&)> argument) {
    return {name, [=](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
                const float x = argument(random);
                maths.call(function, {x});
                a.push_back(maths.result());
                b.push_back(ours(x));
            }};
}

template <typename Ours>
Check numbersFunction(const char* name, Ours ours) {
    return {name, [=](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
                const float x = anyNumber(random), y = anyNumber(random);
                maths.call(function, {x, y});
                a.push_back(maths.result());
                b.push_back(ours(x, y));
            }};
}

// f(a, b, &out)
template <typename Ours>
Check vec3Function(const char* name, Ours ours) {
    return {name, [=](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
                const Vec3f v = anyVec3(random), w = anyVec3(random);
                const u32 v_at = maths.store(v), w_at = maths.store(w), out = maths.room(3);
                maths.call(function, {}, {v_at, w_at, out});
                addStored(a, maths, out, 3);
                add(b, ours(v, w));
            }};
}

// Number f(a, b)
template <typename Ours>
Check vec3Number(const char* name, Ours ours) {
    return {name, [=](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
                const Vec3f v = anyVec3(random), w = anyVec3(random);
                const u32 v_at = maths.store(v), w_at = maths.store(w);
                maths.call(function, {}, {v_at, w_at});
                a.push_back(maths.result());
                b.push_back(ours(v, w));
            }};
}

// f(v, &out, a number)
template <typename Ours>
Check vec3Turned(const char* name, Ours ours) {
    return {name, [=](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
                const Vec3f v = anyVec3(random);
                const float angle = anyAngle(random);
                const u32 v_at = maths.store(v), out = maths.room(3);
                maths.call(function, {}, {v_at, out, std::bit_cast<u32>(angle)});
                addStored(a, maths, out, 3);
                add(b, ours(v, angle));
            }};
}

std::vector<Check> allChecks() {
    const auto any_float = [](Random& random) { return std::bit_cast<float>(static_cast<u32>(RR_randI(random, 0x7F80) << 16 | RR_randI(random, 0x10000))); };
    return {
        numberFunction("sqrtf", [](float x) { return std::sqrt(x); }, [=](Random& random) { return std::abs(any_float(random)); }),
        numberFunction("RR_sqrtfSafe", RR_sqrtfSafe, anyNumber),
        numberFunction("RR_angleWrap", RR_angleWrap, anyAngle),
        numberFunction("asinf", consoleAsin, [](Random& random) { return RR_randF(random, 2.02f) - 1.01f; }),
        numberFunction("acosf", consoleAcos, [](Random& random) { return RR_randF(random, 2.02f) - 1.01f; }),
        numberFunction("atanf", consoleAtan, anyNumber),
        numberFunction("tanf", consoleTan, anyAngle),
        numbersFunction("atan2f", consoleAtan2),
        numbersFunction("RR_atan2Fast", RR_atan2Fast),
        numbersFunction("RR_minF", RR_minF),
        numbersFunction("RR_maxF", RR_maxF),
        numbersFunction("RR_approxHypot", RR_approxHypot),
        {"RR_angleDiff", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const float x = anyAngle(random), y = anyAngle(random);
             maths.call(function, {x, y});
             a.push_back(maths.result());
             b.push_back(RR_angleDiff(x, y));
         }},
        {"RR_clampF", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const float x = anyNumber(random), low = anyNumber(random), high = anyNumber(random);
             maths.call(function, {x, low}, {std::bit_cast<u32>(high)});
             a.push_back(maths.result());
             b.push_back(RR_clampF(x, low, high));
         }},
        {"RR_outsideRange", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const float x = anyNumber(random), low = anyNumber(random), high = anyNumber(random);
             maths.call(function, {x, low}, {std::bit_cast<u32>(high)});
             a.push_back(maths.result());
             b.push_back(RR_outsideRange(x, low, high));
         }},
        {"RR_vec2Normalize", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             Vec2f v = {anyNumber(random), anyNumber(random)};
             const u32 at = maths.store({v.x, v.y});
             maths.call(function, {}, {at});
             a.push_back(maths.result());
             addStored(a, maths, at, 2);
             b.push_back(RR_vec2Normalize(v));
             b.insert(b.end(), {v.x, v.y});
         }},
        {"RR_vec2Rotate", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Vec2f v = {anyNumber(random), anyNumber(random)};
             const float angle = anyAngle(random);
             const u32 at = maths.store({v.x, v.y}), out = maths.room(2);
             maths.call(function, {}, {at, out, std::bit_cast<u32>(angle)});
             addStored(a, maths, out, 2);
             const Vec2f turned = RR_vec2Rotate(v, angle);
             b.insert(b.end(), {turned.x, turned.y});
         }},
        {"RR_vec2SegmentDistance", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Vec2f v = {anyNumber(random), anyNumber(random)}, w = {anyNumber(random), anyNumber(random)}, p = {anyNumber(random), anyNumber(random)};
             const u32 v_at = maths.store({v.x, v.y}), w_at = maths.store({w.x, w.y}), p_at = maths.store({p.x, p.y});
             maths.call(function, {}, {v_at, w_at, p_at});
             a.push_back(maths.result());
             b.push_back(RR_vec2SegmentDistance(v, w, p));
         }},
        {"RR_vec2InTriangleUv", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             Vec2f v[4];
             u32 at[4];
             for (int i = 0; i < 4; i++) {
                 v[i] = {anyNumber(random), anyNumber(random)};
                 at[i] = maths.store({v[i].x, v[i].y});
             }
             maths.call(function, {}, {at[0], at[1], at[2], at[3]});
             a.push_back(static_cast<float>(maths.wholeResult() != 0));
             b.push_back(static_cast<float>(RR_vec2InTriangleUv(v[0], v[1], v[2], v[3])));
         }},
        vec3Function("RR_vec3Add", RR_vec3Add),
        vec3Function("RR_vec3Sub", RR_vec3Sub),
        vec3Function("RR_vec3Cross", RR_vec3Cross),
        vec3Number("RR_vec3Dot", RR_vec3Dot),
        vec3Number("RR_vec3Length", [](const Vec3f& v, const Vec3f&) { return RR_vec3Length(v); }),
        vec3Number("RR_vec3LengthSq", [](const Vec3f& v, const Vec3f&) { return RR_vec3LengthSq(v); }),
        vec3Number("RR_vec3Distance", RR_vec3Distance),
        vec3Number("RR_vec3DistanceSq", RR_vec3DistanceSq),
        vec3Turned("RR_vec3Scale", RR_vec3Scale),
        vec3Turned("RR_vec3RotateX", RR_vec3RotateX),
        vec3Turned("RR_vec3RotateY", RR_vec3RotateY),
        vec3Turned("RR_vec3RotateZ", RR_vec3RotateZ),
        {"RR_vec3Normalize", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             Vec3f v = anyVec3(random);
             const u32 at = maths.store(v);
             maths.call(function, {}, {at});
             a.push_back(maths.result());
             addStored(a, maths, at, 3);
             b.push_back(RR_vec3Normalize(v));
             add(b, v);
         }},
        {"RR_vec3Lerp", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Vec3f v = anyVec3(random), w = anyVec3(random);
             const float t = anyNumber(random);
             const u32 v_at = maths.store(v), w_at = maths.store(w), out = maths.room(3);
             maths.call(function, {}, {v_at, w_at, out, std::bit_cast<u32>(t)});
             addStored(a, maths, out, 3);
             add(b, RR_vec3Lerp(v, w, t));
         }},
        {"RR_vec3Transform", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Vec3f v = anyVec3(random), x = anyVec3(random), y = anyVec3(random), z = anyVec3(random);
             const u32 v_at = maths.store(v), x_at = maths.store(x), y_at = maths.store(y), z_at = maths.store(z), out = maths.room(3);
             maths.call(function, {}, {v_at, x_at, y_at, z_at, out});
             addStored(a, maths, out, 3);
             add(b, RR_vec3Transform(v, x, y, z));
         }},
        {"RR_vec3RotateAxis", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Vec3f v = anyVec3(random), axis = anyVec3(random);
             const float angle = anyAngle(random);
             const u32 v_at = maths.store(v), axis_at = maths.store(axis), out = maths.room(3);
             maths.call(function, {}, {v_at, out, axis_at, std::bit_cast<u32>(angle)});
             addStored(a, maths, out, 3);
             add(b, RR_vec3RotateAxis(v, axis, angle));
         }},
        {"RR_vec3SegmentDistance", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Vec3f v = anyVec3(random), w = anyVec3(random), p = anyVec3(random);
             const u32 v_at = maths.store(v), w_at = maths.store(w), p_at = maths.store(p);
             maths.call(function, {}, {v_at, w_at, p_at});
             a.push_back(maths.result());
             b.push_back(RR_vec3SegmentDistance(v, w, p));
         }},
        {"RR_quatMul", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Quat p = anyQuat(random), q = anyQuat(random);
             const u32 p_at = maths.store(p), q_at = maths.store(q), out = maths.room(4);
             maths.call(function, {}, {p_at, q_at, out});
             addStored(a, maths, out, 4);
             add(b, RR_quatMul(p, q));
         }},
        {"RR_quatAdd", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Quat p = anyQuat(random), q = anyQuat(random);
             const u32 p_at = maths.store(p), q_at = maths.store(q), out = maths.room(4);
             maths.call(function, {}, {p_at, q_at, out});
             addStored(a, maths, out, 4);
             add(b, RR_quatAdd(p, q));
         }},
        {"RR_quatNormalize", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Quat q = anyQuat(random);
             const u32 q_at = maths.store(q), out = maths.room(4);
             maths.call(function, {}, {q_at, out});
             addStored(a, maths, out, 4);
             add(b, RR_quatNormalize(q));
         }},
        {"RR_quatRotate", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Quat q = anyQuat(random);
             const Vec3f v = anyVec3(random);
             const u32 q_at = maths.store(q), v_at = maths.store(v), out = maths.room(3);
             maths.call(function, {}, {q_at, v_at, out});
             addStored(a, maths, out, 3);
             add(b, RR_quatRotate(q, v));
         }},
        {"RR_quatSlerp", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Quat p = RR_quatNormalize(anyQuat(random));
             // Often close to each other, as in an animation.
             Quat q = RR_quatNormalize(RR_randI(random, 2) == 0 ? anyQuat(random) : RR_quatAdd(p, {0.01f, RR_randF(random, 0.1f), 0, 0}));
             const float t = RR_randF(random, 1);
             const u32 p_at = maths.store(p), q_at = maths.store(q), out = maths.room(4);
             maths.call(function, {t}, {p_at, q_at, out});
             addStored(a, maths, out, 4);
             add(b, RR_quatSlerp(t, p, q));
         }},
        {"RR_quatFromAxisAngle", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Vec3f axis = anyVec3(random);
             const float angle = anyAngle(random);
             const u32 axis_at = maths.store(axis), out = maths.room(4);
             maths.call(function, {}, {axis_at, std::bit_cast<u32>(angle), out});
             addStored(a, maths, out, 4);
             add(b, RR_quatFromAxisAngle(axis, angle));
         }},
        {"RR_quatFromDir2", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const float x = anyNumber(random), y = anyNumber(random);
             const u32 out = maths.room(4);
             maths.call(function, {x, y}, {out});
             addStored(a, maths, out, 4);
             add(b, RR_quatFromDir2(x, y));
         }},
        {"RR_eulerToQuat", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Vec3f euler = {anyAngle(random), anyAngle(random), anyAngle(random)};
             const u32 euler_at = maths.store(euler), out = maths.room(4);
             maths.call(function, {}, {euler_at, out});
             addStored(a, maths, out, 4);
             add(b, RR_eulerToQuat(euler));
         }},
        {"RR_quatToAxes", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Quat q = RR_quatNormalize(anyQuat(random));
             const u32 q_at = maths.store(q), out = maths.room(9);
             maths.call(function, {}, {q_at, out, out + 12, out + 24});
             addStored(a, maths, out, 9);
             const Axes axes = RR_quatToAxes(q);
             add(b, axes.x);
             add(b, axes.y);
             add(b, axes.z);
         }},
        {"RR_axesToEuler", [](Maths& maths, u32 function, Random& random, Bits& a, Bits& b) {
             const Axes axes = RR_quatToAxes(anyRotation(random));
             const u32 x_at = maths.store(axes.x), y_at = maths.store(axes.y), z_at = maths.store(axes.z), out = maths.room(3);
             maths.call(function, {}, {x_at, y_at, z_at, out});
             addStored(a, maths, out, 3);
             add(b, RR_axesToEuler(axes));
         }},
    };
}

// Runs work(maths, number) for all numbers below count, on all cores.
void share(const OriginalGame& game, u64 count, const std::function<void(Maths&, u64)>& work) {
    std::atomic<u64> next = 0;
    std::vector<std::jthread> workers;
    for (int i = 0; i < WORKERS; i++) {
        workers.emplace_back([&] {
            const ConsoleFloats floats;
            Maths maths(game);
            for (u64 number = next++; number < count; number = next++) {
                work(maths, number);
            }
        });
    }
}

void testFunctions(const OriginalGame& game) {
    constexpr int PARTS = 16;
    constexpr int CALLS = 6000;
    const std::vector<Check> checks = allChecks();
    std::vector<std::atomic<int>> differences(checks.size());
    std::mutex mutex;
    share(game, checks.size() * PARTS, [&](Maths& maths, u64 number) {
        const std::size_t index = number % checks.size();
        const Check& check = checks[index];
        const u32 function = maths.address(check.name);
        Random random{static_cast<std::uint32_t>(number + 1)};
        Bits original, ours;
        for (int i = 0; i < CALLS; i++) {
            original.clear();
            ours.clear();
            check.run(maths, function, random, original, ours);
            for (std::size_t j = 0; j < original.size(); j++) {
                if (!isSameNumber(original[j], ours[j]) && differences[index]++ < 3) {
                    const std::scoped_lock lock(mutex);
                    std::printf("      %s, number %zu: original %.9g, ours %.9g\n", check.name, j, original[j], ours[j]);
                }
            }
        }
    });
    for (std::size_t i = 0; i < checks.size(); i++) {
        const std::string what = std::string(checks[i].name) + ": " + std::to_string(PARTS * CALLS) + " calls, " + std::to_string(differences[i]) + " differences";
        expect(differences[i] == 0, what.c_str());
    }
}

void testSines(const OriginalGame& game, bool takes_all) {
    constexpr u64 CHUNK = 1 << 20;
    const u64 step = takes_all ? 1 : 1021;
    std::atomic<u64> calls = 0, wrong_sines = 0, wrong_cosines = 0;
    share(game, (1ull << 32) / CHUNK, [&](Maths& maths, u64 number) {
        const u32 sine = maths.address("__sinf"), cosine = maths.address("__cosf");
        u64 count = 0, bad_sines = 0, bad_cosines = 0;
        for (u64 bits = number * CHUNK + number % step; bits < (number + 1) * CHUNK; bits += step) {
            const float angle = std::bit_cast<float>(static_cast<u32>(bits));
            if (!std::isfinite(angle)) {
                continue;
            }
            maths.call(sine, {angle});
            bad_sines += !isSameNumber(maths.result(), consoleSin(angle));
            maths.call(cosine, {angle});
            bad_cosines += !isSameNumber(maths.result(), consoleCos(angle));
            count++;
        }
        calls += count;
        wrong_sines += bad_sines;
        wrong_cosines += bad_cosines;
    });
    std::printf("sines and cosines of %llu angles: %llu and %llu differences\n", static_cast<unsigned long long>(calls.load()),
                static_cast<unsigned long long>(wrong_sines.load()), static_cast<unsigned long long>(wrong_cosines.load()));
    expect(wrong_sines == 0, "__sinf has the original's bits");
    expect(wrong_cosines == 0, "__cosf has the original's bits");
}

}  // namespace

int main(int argc, char** argv) {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        std::printf("maths_test skipped: no ROM\n");
        return 0;
    }
    testFunctions(*game);
    testSines(*game, argc > 1 && std::strcmp(argv[1], "all") == 0);
    return finishTest("maths_test");
}
