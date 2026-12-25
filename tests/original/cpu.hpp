// The N64's memory and processor: 8 MB of big-endian RAM and an interpreter for the VR4300 instructions the
// game uses. It knows nothing of the game or of libultra; those come in through hooks (setHook, setProbe,
// setWrapper). The short names of the number types are the decomp's.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

using s8 = int8_t;
using u8 = uint8_t;
using s16 = int16_t;
using u16 = uint16_t;
using s32 = int32_t;
using u32 = uint32_t;
using s64 = int64_t;
using u64 = uint64_t;
using f32 = float;
using f64 = double;

// The original code did something the console couldn't: thrown at the instruction where it happens.
struct Fault : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Registers by their usual names.
enum Reg { V0 = 2, A0 = 4, A1 = 5, A2 = 6, A3 = 7, SP = 29, RA = 31 };

// Everything that belongs to one thread.
struct Registers {
    u64 gpr[32] = {};
    u32 fpr[32] = {};           // a double lies in an even register (low half) and the next one (high half)
    u64 hi = 0;
    u64 lo = 0;
    u32 fcsr = 0x01000800;      // libultra's start value: flush denormals to 0, round to nearest
    u32 pc = 0;
    u32 next_pc = 4;            // differs from pc + 4 in a branch's delay slot
};

class Cpu {
public:
    static constexpr u32 RAM_SIZE = 0x800000;

    Cpu();

    // Memory. Addresses are the game's (0x80000000 on); bad ones throw a Fault.
    u8* ramAt(u32 address, u32 size);
    u8 read8(u32 address) { return *ramAt(address, 1); }
    u16 read16(u32 address) { return __builtin_bswap16(load<u16>(address)); }
    u32 read32(u32 address) { return __builtin_bswap32(load<u32>(address)); }
    u64 read64(u32 address) { return __builtin_bswap64(load<u64>(address)); }
    f32 readFloat(u32 address);
    std::string readString(u32 address);
    void write8(u32 address, u8 value) { store(address, value); }
    void write16(u32 address, u16 value) { store(address, __builtin_bswap16(value)); }
    void write32(u32 address, u32 value) { store(address, __builtin_bswap32(value)); }
    void write64(u32 address, u64 value) { store(address, __builtin_bswap64(value)); }
    void writeFloat(u32 address, f32 value);
    void writeBytes(u32 address, const u8* bytes, u32 size);
    u64 ramHash() const;        // FNV-1a of the whole RAM, to compare two runs

    // rewind() puts the RAM back to how it was at the last mark(). Quick: only pages that changed are copied.
    void mark();
    void rewind();
    // Whether anything was written near there (in the same 4 KB) since the last time this was asked.
    bool wasWritten(u32 address, u32 size);
    // The whole RAM without the hooks, and back; the hooks set by now stay in place.
    std::vector<u8> saveRam() const;
    void loadRam(const std::vector<u8>& ram);
    // A hook replaces the function at address: the handler does its work and must set pc (usually returnFromHook).
    // A probe only looks on: the function runs as usual afterwards. A wrapper stands around the function: it has to
    // call runWrapped() at least once. All patch the first instruction, so each function can have only one.
    void setHook(u32 address, std::function<void()> handler) { patch(address, std::move(handler), HookKind::REPLACES); }
    void setProbe(u32 address, std::function<void()> handler) { patch(address, std::move(handler), HookKind::LOOKS_ON); }
    void setWrapper(u32 address, std::function<void()> handler) { patch(address, std::move(handler), HookKind::WRAPS); }
    // Only in a wrapper of that address: runs the function until it returns to its caller. To run it again, put regs
    // back to what they were at the start.
    void runWrapped(u32 address);
    void returnFromHook(u32 result = 0);
    u32 arg(int index);         // argument 0, 1, 2... of the function just called (whole numbers and pointers)
    void run();                 // until stop()
    void stop() { m_stop = true; }
    void jumpTo(u32 address);

    // A function that is called from outside of the game returns to here, which stops run().
    static constexpr u32 HOST_RETURN = 0x80000100;

    Registers regs;
    u64 instructions = 0;       // executed so far: also the machine's clock
    std::function<void()> on_spin;      // called when a thread jumps to itself for ever (the idle thread)

    // Things a console would have crashed on, but x86 has an answer for.
    u64 bad_float_conversions = 0;
    u32 first_bad_conversion_pc = 0;
    std::vector<u8> was_called; // by (address - 0x80000000) / 4: a jal or jalr went there

private:
    enum class HookKind { REPLACES, LOOKS_ON, WRAPS };
    struct Hook {
        std::function<void()> handler;
        u32 address;
        u32 original;           // the instruction the patch replaced
        HookKind kind;
    };
    static constexpr u32 PAGE_SHIFT = 12;

    template <typename T> T load(u32 address) {
        T value;
        std::memcpy(&value, ramAt(address, sizeof(T)), sizeof(T));
        return value;
    }
    template <typename T> void store(u32 address, T value) {
        std::memcpy(ramAt(address, sizeof(T)), &value, sizeof(T));
        m_changed[(address & (RAM_SIZE - 1)) >> PAGE_SHIFT] = 1;
        m_written[(address & (RAM_SIZE - 1)) >> PAGE_SHIFT] = 1;
    }
    void patch(u32 address, std::function<void()> handler, HookKind kind);
    void execute(u32 op);
    void executeSpecial(u32 op);
    void executeRegimm(u32 op);
    void executeFloat(u32 op);
    template <typename T> void executeArithmetic(u32 op);
    template <typename T> T floatReg(u32 index) const;
    template <typename T> void setFloatReg(u32 index, T value);
    template <typename T> s32 toInt(T value, u32 rounding);
    void branch(bool taken, u32 op, bool likely);
    void jump(u32 target);
    void applyRounding();
    [[noreturn]] void unknownInstruction(u32 op);

    std::vector<u8> m_ram;
    std::vector<u8> m_marked;   // the RAM at the last mark()
    std::vector<u8> m_changed;  // by page: written to since then
    std::vector<u8> m_written;  // the same since wasWritten()
    std::vector<Hook> m_hooks;
    u32 m_current_pc = 0;       // of the instruction being executed
    bool m_stop = false;
};

inline u8* Cpu::ramAt(u32 address, u32 size) {
    u32 physical = address & 0x1FFFFFFF;
    if (address - 0x80000000u >= 0x40000000u || physical > RAM_SIZE - size || (address & (size - 1) & 7)) {
        char text[96];
        snprintf(text, sizeof text, "bad memory access: %u bytes at 0x%08X", size, address);
        throw Fault(text);
    }
    return &m_ram[physical];
}
