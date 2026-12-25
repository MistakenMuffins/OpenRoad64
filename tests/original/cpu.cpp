// The interpreter. One instruction at a time, with branch delay slots, as the VR4300 does it.
#include "cpu.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <immintrin.h>

namespace {

constexpr u32 HOOK_OPCODE = 0x1C;       // no VR4300 instruction uses it: marks a patched function
constexpr u32 FCSR_CONDITION = 1u << 23;
constexpr u32 FCSR_ROUNDING = 3;

u32 rsOf(u32 op) { return op >> 21 & 31; }
u32 rtOf(u32 op) { return op >> 16 & 31; }
u32 rdOf(u32 op) { return op >> 11 & 31; }
u32 shiftOf(u32 op) { return op >> 6 & 31; }
s64 immediateOf(u32 op) { return (s16)op; }
u64 signExtend(u32 value) { return (u64)(s64)(s32)value; }

} // namespace

template <> f32 Cpu::floatReg<f32>(u32 index) const { return std::bit_cast<f32>(regs.fpr[index]); }
template <> f64 Cpu::floatReg<f64>(u32 index) const {
    return std::bit_cast<f64>((u64)regs.fpr[index | 1] << 32 | regs.fpr[index & ~1u]);
}
template <> void Cpu::setFloatReg<f32>(u32 index, f32 value) { regs.fpr[index] = std::bit_cast<u32>(value); }
template <> void Cpu::setFloatReg<f64>(u32 index, f64 value) {
    u64 bits = std::bit_cast<u64>(value);
    regs.fpr[index & ~1u] = (u32)bits;
    regs.fpr[index | 1] = (u32)(bits >> 32);
}

Cpu::Cpu() : was_called(RAM_SIZE / 4), m_ram(RAM_SIZE), m_marked(RAM_SIZE), m_changed(RAM_SIZE >> PAGE_SHIFT), m_written(RAM_SIZE >> PAGE_SHIFT) {
    setHook(HOST_RETURN, [this] { stop(); });
}

f32 Cpu::readFloat(u32 address) { return std::bit_cast<f32>(read32(address)); }
void Cpu::writeFloat(u32 address, f32 value) { write32(address, std::bit_cast<u32>(value)); }

std::string Cpu::readString(u32 address) {
    std::string text;
    while (u8 c = read8(address++)) {
        text += (char)c;
    }
    return text;
}

void Cpu::writeBytes(u32 address, const u8* bytes, u32 size) {
    for (u32 i = 0; i < size; i++) {
        write8(address + i, bytes[i]);
    }
}

bool Cpu::wasWritten(u32 address, u32 size) {
    bool was_written = false;
    const u32 first = (address & (RAM_SIZE - 1)) >> PAGE_SHIFT;
    const u32 last = ((address + size - 1) & (RAM_SIZE - 1)) >> PAGE_SHIFT;
    for (u32 page = first; page <= last; page++) {
        was_written |= m_written[page] != 0;
        m_written[page] = 0;
    }
    return was_written;
}

void Cpu::mark() {
    for (size_t page = 0; page < m_changed.size(); page++) {
        if (m_changed[page]) {
            std::memcpy(&m_marked[page << PAGE_SHIFT], &m_ram[page << PAGE_SHIFT], 1u << PAGE_SHIFT);
            m_changed[page] = 0;
        }
    }
}

void Cpu::rewind() {
    for (size_t page = 0; page < m_changed.size(); page++) {
        if (m_changed[page]) {
            std::memcpy(&m_ram[page << PAGE_SHIFT], &m_marked[page << PAGE_SHIFT], 1u << PAGE_SHIFT);
            m_changed[page] = 0;
            m_written[page] = 1;
        }
    }
}

std::vector<u8> Cpu::saveRam() const {
    std::vector<u8> ram = m_ram;
    for (const Hook& hook : m_hooks) {
        const u32 original = __builtin_bswap32(hook.original);
        std::memcpy(&ram[hook.address & (RAM_SIZE - 1)], &original, sizeof original);
    }
    return ram;
}

void Cpu::loadRam(const std::vector<u8>& ram) {
    m_ram = ram;
    std::fill(m_changed.begin(), m_changed.end(), (u8)1);
    std::fill(m_written.begin(), m_written.end(), (u8)1);
    for (size_t i = 0; i < m_hooks.size(); i++) {
        write32(m_hooks[i].address, HOOK_OPCODE << 26 | (u32)i);
    }
}

u64 Cpu::ramHash() const {
    u64 hash = 0xCBF29CE484222325;
    for (u8 byte : m_ram) {
        hash = (hash ^ byte) * 0x100000001B3;
    }
    return hash;
}

void Cpu::patch(u32 address, std::function<void()> handler, HookKind kind) {
    u32 original = read32(address);
    if (original >> 26 == HOOK_OPCODE) {
        throw Fault("two hooks at one address");
    }
    write32(address, HOOK_OPCODE << 26 | (u32)m_hooks.size());
    m_hooks.push_back({std::move(handler), address, original, kind});
}

void Cpu::runWrapped(u32 address) {
    const u32 original = m_hooks.at(read32(address) & 0xFFFF).original;
    const u64 return_address = regs.gpr[RA];
    regs.gpr[RA] = signExtend(HOST_RETURN);
    jumpTo(address + 4);
    m_current_pc = address;
    instructions++;
    applyRounding();
    execute(original);
    run();
    regs.gpr[RA] = return_address;
    jumpTo((u32)return_address);
}

void Cpu::jumpTo(u32 address) {
    regs.pc = address;
    regs.next_pc = address + 4;
}

void Cpu::returnFromHook(u32 result) {
    regs.gpr[V0] = signExtend(result);
    jumpTo((u32)regs.gpr[RA]);
}

// The first four are in registers, the others on the stack.
u32 Cpu::arg(int index) {
    return index < 4 ? (u32)regs.gpr[A0 + index] : read32((u32)regs.gpr[SP] + 4 * index);
}

// Sets the host's rounding to the current thread's, and flushing of denormal results to 0.
// Denormal inputs count as 0 too; the console stops with an exception for them.
void Cpu::applyRounding() {
    static const u32 MODES[] = {_MM_ROUND_NEAREST, _MM_ROUND_TOWARD_ZERO, _MM_ROUND_UP, _MM_ROUND_DOWN};

    _mm_setcsr(_MM_MASK_MASK | _MM_FLUSH_ZERO_ON | _MM_DENORMALS_ZERO_ON | MODES[regs.fcsr & FCSR_ROUNDING]);
}

void Cpu::run() {
    u32 host_mode = _mm_getcsr();
    m_stop = false;
    applyRounding();
    try {
        while (!m_stop) {
            m_current_pc = regs.pc;
            u32 op = read32(regs.pc);
            regs.pc = regs.next_pc;
            regs.next_pc += 4;
            instructions++;
            execute(op);
            regs.gpr[0] = 0;
        }
        m_stop = false;                 // run() may have been called from a hook of another run()
    } catch (...) {
        regs.pc = m_current_pc;     // so that the report names the instruction
        _mm_setcsr(host_mode);
        throw;
    }
    _mm_setcsr(host_mode);
}

void Cpu::unknownInstruction(u32 op) {
    char text[64];
    snprintf(text, sizeof text, "instruction not known: 0x%08X", op);
    throw Fault(text);
}

// Goes to the target after the next instruction. A "likely" branch that isn't taken skips that one.
void Cpu::branch(bool taken, u32 op, bool likely) {
    if (taken) {
        u32 target = m_current_pc + 4 + (u32)(immediateOf(op) << 2);
        regs.next_pc = target;
        if (target == m_current_pc && on_spin) {
            on_spin();
            applyRounding();            // another thread may run now
        }
    } else if (likely) {
        jumpTo(regs.next_pc);
    }
}

void Cpu::jump(u32 target) {
    regs.next_pc = target;
    if (target == m_current_pc && on_spin) {
        on_spin();
    }
}

void Cpu::execute(u32 op) {
    u64* r = regs.gpr;
    u32 rt = rtOf(op);
    u64 s = r[rsOf(op)];
    u64 t = r[rt];
    s64 immediate = immediateOf(op);
    u32 address = (u32)(s + immediate);
    switch (op >> 26) {
    case 0x00: executeSpecial(op); break;
    case 0x01: executeRegimm(op); break;
    case 0x02: jump((m_current_pc & 0xF0000000) | (op & 0x3FFFFFF) << 2); break;                       // j
    case 0x03: {                                                                                        // jal
        u32 target = (m_current_pc & 0xF0000000) | (op & 0x3FFFFFF) << 2;
        r[RA] = signExtend(m_current_pc + 8);
        was_called[(target & (RAM_SIZE - 1)) >> 2] = 1;
        jump(target);
        break;
    }
    case 0x04: branch(s == t, op, false); break;                                                        // beq
    case 0x05: branch(s != t, op, false); break;                                                        // bne
    case 0x06: branch((s64)s <= 0, op, false); break;                                                   // blez
    case 0x07: branch((s64)s > 0, op, false); break;                                                    // bgtz
    case 0x08:                                                                                          // addi
    case 0x09: r[rt] = signExtend(address); break;                                                      // addiu
    case 0x0A: r[rt] = (s64)s < immediate; break;                                                       // slti
    case 0x0B: r[rt] = s < (u64)immediate; break;                                                       // sltiu
    case 0x0C: r[rt] = s & (u16)op; break;                                                              // andi
    case 0x0D: r[rt] = s | (u16)op; break;                                                              // ori
    case 0x0E: r[rt] = s ^ (u16)op; break;                                                              // xori
    case 0x0F: r[rt] = signExtend(op << 16); break;                                                     // lui
    case 0x11: executeFloat(op); break;
    case 0x14: branch(s == t, op, true); break;                                                         // beql
    case 0x15: branch(s != t, op, true); break;                                                         // bnel
    case 0x16: branch((s64)s <= 0, op, true); break;                                                    // blezl
    case 0x17: branch((s64)s > 0, op, true); break;                                                     // bgtzl
    case 0x18:                                                                                          // daddi
    case 0x19: r[rt] = s + (u64)immediate; break;                                                       // daddiu
    case HOOK_OPCODE: {
        // Copied: a handler may add hooks, which moves the list.
        Hook hook = m_hooks[op & 0xFFFF];
        hook.handler();
        applyRounding();                // the handler may have changed threads
        if (hook.kind == HookKind::LOOKS_ON) {
            execute(hook.original);
        }
        break;
    }
    case 0x20: r[rt] = (u64)(s64)(s8)read8(address); break;                                             // lb
    case 0x21: r[rt] = (u64)(s64)(s16)read16(address); break;                                           // lh
    case 0x22: {                                                                                        // lwl
        u32 shift = 8 * (address & 3);
        r[rt] = signExtend(read32(address & ~3u) << shift | ((u32)t & ((1u << shift) - 1)));
        break;
    }
    case 0x23: r[rt] = signExtend(read32(address)); break;                                              // lw
    case 0x24: r[rt] = read8(address); break;                                                           // lbu
    case 0x25: r[rt] = read16(address); break;                                                          // lhu
    case 0x26: {                                                                                        // lwr
        u32 shift = 8 * (3 - (address & 3));
        u32 kept = shift ? ~0u << (32 - shift) : 0;
        r[rt] = signExtend(read32(address & ~3u) >> shift | ((u32)t & kept));
        break;
    }
    case 0x27: r[rt] = read32(address); break;                                                          // lwu
    case 0x28: write8(address, (u8)t); break;                                                           // sb
    case 0x29: write16(address, (u16)t); break;                                                         // sh
    case 0x2A: {                                                                                        // swl
        u32 shift = 8 * (address & 3);
        u32 kept = shift ? ~0u << (32 - shift) : 0;
        u32 word = address & ~3u;
        write32(word, (u32)t >> shift | (read32(word) & kept));
        break;
    }
    case 0x2B: write32(address, (u32)t); break;                                                         // sw
    case 0x2E: {                                                                                        // swr
        u32 shift = 8 * (3 - (address & 3));
        u32 word = address & ~3u;
        write32(word, (u32)t << shift | (read32(word) & ((1u << shift) - 1)));
        break;
    }
    case 0x2F: break;                                                                                   // cache
    case 0x31: regs.fpr[rt] = read32(address); break;                                                   // lwc1
    case 0x35: setFloatReg(rt, std::bit_cast<f64>(read64(address))); break;                             // ldc1
    case 0x37: r[rt] = read64(address); break;                                                          // ld
    case 0x39: write32(address, regs.fpr[rt]); break;                                                   // swc1
    case 0x3D: write64(address, std::bit_cast<u64>(floatReg<f64>(rt))); break;                          // sdc1
    case 0x3F: write64(address, t); break;                                                              // sd
    default: unknownInstruction(op);
    }
}

void Cpu::executeSpecial(u32 op) {
    u64* r = regs.gpr;
    u64 s = r[rsOf(op)];
    u64 t = r[rtOf(op)];
    u64& d = r[rdOf(op)];
    u32 shift = shiftOf(op);
    switch (op & 63) {
    case 0x00: d = signExtend((u32)t << shift); break;                                  // sll
    case 0x02: d = signExtend((u32)t >> shift); break;                                  // srl
    case 0x03: d = signExtend((u32)((s32)t >> shift)); break;                           // sra
    case 0x04: d = signExtend((u32)t << (s & 31)); break;                               // sllv
    case 0x06: d = signExtend((u32)t >> (s & 31)); break;                               // srlv
    case 0x07: d = signExtend((u32)((s32)t >> (s & 31))); break;                        // srav
    case 0x09:                                                                          // jalr
        d = signExtend(m_current_pc + 8);
        was_called[((u32)s & (RAM_SIZE - 1)) >> 2] = 1;
        [[fallthrough]];
    case 0x08: jump((u32)s); break;                                                     // jr
    case 0x0D: throw Fault("break instruction (the compiler puts them before divisions: division by 0)");
    case 0x0F: break;                                                                   // sync
    case 0x10: d = regs.hi; break;                                                      // mfhi
    case 0x11: regs.hi = s; break;                                                      // mthi
    case 0x12: d = regs.lo; break;                                                      // mflo
    case 0x13: regs.lo = s; break;                                                      // mtlo
    case 0x14: d = t << (s & 63); break;                                                // dsllv
    case 0x16: d = t >> (s & 63); break;                                                // dsrlv
    case 0x17: d = (u64)((s64)t >> (s & 63)); break;                                    // dsrav
    case 0x18: {                                                                        // mult
        s64 product = (s64)(s32)s * (s32)t;
        regs.lo = signExtend((u32)product);
        regs.hi = signExtend((u32)(product >> 32));
        break;
    }
    case 0x19: {                                                                        // multu
        u64 product = (u64)(u32)s * (u32)t;
        regs.lo = signExtend((u32)product);
        regs.hi = signExtend((u32)(product >> 32));
        break;
    }
    case 0x1A:                                                                          // div
        if ((u32)t == 0) {
            regs.lo = (s32)s < 0 ? 1 : ~0ull;
            regs.hi = signExtend((u32)s);
        } else {
            // In 64 bits: the smallest number divided by -1 doesn't fit in 32.
            regs.lo = signExtend((u32)((s64)(s32)s / (s32)t));
            regs.hi = signExtend((u32)((s64)(s32)s % (s32)t));
        }
        break;
    case 0x1B:                                                                          // divu
        regs.lo = (u32)t ? signExtend((u32)s / (u32)t) : ~0ull;
        regs.hi = (u32)t ? signExtend((u32)s % (u32)t) : signExtend((u32)s);
        break;
    case 0x1D:                                                                          // dmultu
        {
            const unsigned __int128 product = (unsigned __int128)s * t;
            regs.lo = (u64)product;
            regs.hi = (u64)(product >> 64);
        }
        break;
    case 0x1E:                                                                          // ddiv
        if (t == 0 || (t == ~0ull && s == 1ull << 63)) {
            throw Fault("64-bit division without a result");
        }
        regs.lo = (u64)((s64)s / (s64)t);
        regs.hi = (u64)((s64)s % (s64)t);
        break;
    case 0x1F:                                                                          // ddivu
        if (t == 0) {
            throw Fault("64-bit division by 0");
        }
        regs.lo = s / t;
        regs.hi = s % t;
        break;
    case 0x20:                                                                          // add
    case 0x21: d = signExtend((u32)s + (u32)t); break;                                  // addu
    case 0x22:                                                                          // sub
    case 0x23: d = signExtend((u32)s - (u32)t); break;                                  // subu
    case 0x24: d = s & t; break;                                                        // and
    case 0x25: d = s | t; break;                                                        // or
    case 0x26: d = s ^ t; break;                                                        // xor
    case 0x27: d = ~(s | t); break;                                                     // nor
    case 0x2A: d = (s64)s < (s64)t; break;                                              // slt
    case 0x2B: d = s < t; break;                                                        // sltu
    case 0x2C:                                                                          // dadd
    case 0x2D: d = s + t; break;                                                        // daddu
    case 0x2E:                                                                          // dsub
    case 0x2F: d = s - t; break;                                                        // dsubu
    case 0x38: d = t << shift; break;                                                   // dsll
    case 0x3A: d = t >> shift; break;                                                   // dsrl
    case 0x3B: d = (u64)((s64)t >> shift); break;                                       // dsra
    case 0x3C: d = t << (shift + 32); break;                                            // dsll32
    case 0x3E: d = t >> (shift + 32); break;                                            // dsrl32
    case 0x3F: d = (u64)((s64)t >> (shift + 32)); break;                                // dsra32
    default: unknownInstruction(op);
    }
}

void Cpu::executeRegimm(u32 op) {
    s64 s = (s64)regs.gpr[rsOf(op)];
    u32 kind = rtOf(op);
    if ((kind & ~0x13u) != 0) {
        unknownInstruction(op);
    }
    if (kind & 0x10) {                  // bltzal, bgezal and their likely forms
        regs.gpr[RA] = signExtend(m_current_pc + 8);
    }
    branch((kind & 1) ? s >= 0 : s < 0, op, (kind & 2) != 0);
}

// To a whole number, rounding: 0 nearest, 1 towards 0, 2 up, 3 down.
// The console stops with an exception if the result doesn't fit; here that is counted and gives 0x80000000.
template <typename T> s32 Cpu::toInt(T value, u32 rounding) {
    f64 rounded = value;
    switch (rounding) {
    case 0: rounded = _mm_cvtsd_f64(_mm_round_sd(_mm_setzero_pd(), _mm_set_sd(value), 8)); break;
    case 1: rounded = std::trunc(rounded); break;
    case 2: rounded = std::ceil(rounded); break;
    case 3: rounded = std::floor(rounded); break;
    }
    if (!(rounded >= -2147483648.0 && rounded <= 2147483647.0)) {
        if (bad_float_conversions++ == 0) {
            first_bad_conversion_pc = m_current_pc;
        }
        return INT32_MIN;
    }
    return (s32)rounded;
}

template <typename T> void Cpu::executeArithmetic(u32 op) {
    u32 fd = shiftOf(op);
    T s = floatReg<T>(rdOf(op));
    T t = floatReg<T>(rtOf(op));
    u32 function = op & 63;
    if (function >= 0x30) {             // c.cond: the low bits say which of unordered, equal, less count
        bool unordered = std::isnan(s) || std::isnan(t);
        bool condition = unordered ? (function & 1) != 0 : ((function & 2) && s == t) || ((function & 4) && s < t);
        regs.fcsr = condition ? regs.fcsr | FCSR_CONDITION : regs.fcsr & ~FCSR_CONDITION;
        return;
    }
    switch (function) {
    case 0x00: setFloatReg<T>(fd, s + t); break;
    case 0x01: setFloatReg<T>(fd, s - t); break;
    case 0x02: setFloatReg<T>(fd, s * t); break;
    case 0x03: setFloatReg<T>(fd, s / t); break;
    case 0x04:
        if constexpr (sizeof(T) == 4) {
            setFloatReg<T>(fd, _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(s))));
        } else {
            setFloatReg<T>(fd, _mm_cvtsd_f64(_mm_sqrt_pd(_mm_set_sd(s))));
        }
        break;
    case 0x05: setFloatReg<T>(fd, std::fabs(s)); break;
    case 0x06: setFloatReg<T>(fd, s); break;
    case 0x07: setFloatReg<T>(fd, -s); break;
    case 0x0C:                                                                          // round.w
    case 0x0D:                                                                          // trunc.w
    case 0x0E:                                                                          // ceil.w
    case 0x0F: regs.fpr[fd] = (u32)toInt(s, function & 3); break;                       // floor.w
    case 0x20: setFloatReg<f32>(fd, (f32)s); break;                                     // cvt.s
    case 0x21: setFloatReg<f64>(fd, (f64)s); break;                                     // cvt.d
    case 0x24: regs.fpr[fd] = (u32)toInt(s, regs.fcsr & FCSR_ROUNDING); break;          // cvt.w
    default: unknownInstruction(op);
    }
}

void Cpu::executeFloat(u32 op) {
    u32 rt = rtOf(op);
    u32 fs = rdOf(op);
    switch (rsOf(op)) {
    case 0x00: regs.gpr[rt] = signExtend(regs.fpr[fs]); break;                          // mfc1
    case 0x02: regs.gpr[rt] = fs == 31 ? signExtend(regs.fcsr) : 0; break;              // cfc1
    case 0x04: regs.fpr[fs] = (u32)regs.gpr[rt]; break;                                 // mtc1
    case 0x06:                                                                          // ctc1
        if (fs == 31) {
            regs.fcsr = (u32)regs.gpr[rt];
            applyRounding();
        }
        break;
    case 0x08:                                                                          // bc1f, bc1t, bc1fl, bc1tl
        branch(((regs.fcsr & FCSR_CONDITION) != 0) == ((rt & 1) != 0), op, (rt & 2) != 0);
        break;
    case 0x10: executeArithmetic<f32>(op); break;
    case 0x11: executeArithmetic<f64>(op); break;
    case 0x14:                                                                          // from a whole number
        if ((op & 63) == 0x20) {
            setFloatReg<f32>(shiftOf(op), (f32)(s32)regs.fpr[fs]);
        } else if ((op & 63) == 0x21) {
            setFloatReg<f64>(shiftOf(op), (f64)(s32)regs.fpr[fs]);
        } else {
            unknownInstruction(op);
        }
        break;
    default: unknownInstruction(op);
    }
}
