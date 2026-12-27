#include "rsp.hpp"

#include <algorithm>
#include <cstdio>

namespace {

constexpr u32 TASK_SIZE = 0x40;
constexpr u32 TASK_PLACE = 0xFC0;       // where the RSP's programs look for their task
constexpr u32 TASK_BOOT = 0x08;         // fields of an OSTask
constexpr u32 TASK_BOOT_SIZE = 0x0C;
constexpr u64 MOST_INSTRUCTIONS = 20'000'000;

[[noreturn]] void unknown(const char* what, u32 op) {
    char text[80];
    snprintf(text, sizeof text, "RSP: unknown %s 0x%08X", what, op);
    throw Fault(text);
}

s32 clampSigned(s64 value) { return static_cast<s32>(std::clamp<s64>(value, -0x8000, 0x7FFF)); }

s64 keep48(s64 value) { return static_cast<s64>(static_cast<u64>(value) << 16) >> 16; }

// What an instruction's `element` makes of a vector: all of it, or some of its numbers repeated.
u32 pick(u32 element, u32 i) {
    if (element >= 8) {
        return element & 7;
    }
    if (element >= 4) {
        return (i & ~3u) | (element & 3);
    }
    if (element >= 2) {
        return (i & ~1u) | (element & 1);
    }
    return i;
}

}  // namespace

u32 Rsp::readData(u32 address, u32 size) const {
    u32 value = 0;
    for (u32 i = 0; i < size; i++) {
        value = value << 8 | m_data[(address + i) % MEMORY_SIZE];
    }
    return value;
}

void Rsp::writeData(u32 address, u32 value, u32 size) {
    for (u32 i = 0; i < size; i++) {
        m_data[(address + i) % MEMORY_SIZE] = static_cast<u8>(value >> (8 * (size - 1 - i)));
    }
}

u8 Rsp::vectorByte(u32 reg, u32 index) const {
    const u16 number = m_vectors[reg][(index >> 1) & 7];
    return static_cast<u8>((index & 1) != 0 ? number : number >> 8);
}

void Rsp::setVectorByte(u32 reg, u32 index, u8 value) {
    u16& number = m_vectors[reg][(index >> 1) & 7];
    number = static_cast<u16>((index & 1) != 0 ? (number & 0xFF00) | value : (number & 0x00FF) | value << 8);
}

// Between the RAM and the RSP's memory. Both sides start at a multiple of 8, and so many bytes go over, too.
void Rsp::copy(bool to_ram, u32 length) {
    const u32 row_size = ((length & 0xFFF) | 7) + 1;
    const u32 rows = ((length >> 12) & 0xFF) + 1;
    const u32 gap = (length >> 20) & 0xFFF;
    std::array<u8, MEMORY_SIZE>& memory = (m_copy_data & 0x1000) != 0 ? m_program : m_data;
    u32 at = m_copy_data & 0xFF8;
    u32 ram = 0x80000000 | (m_copy_ram & 0xFFFFF8);
    for (u32 row = 0; row < rows; row++) {
        for (u32 i = 0; i < row_size; i++, at++, ram++) {
            if (to_ram) {
                m_cpu.write8(ram, memory[at % MEMORY_SIZE]);
            } else {
                memory[at % MEMORY_SIZE] = m_cpu.read8(ram);
            }
        }
        ram += gap;
    }
}

void Rsp::run(u32 task_address) {
    for (u32 i = 0; i < TASK_SIZE; i += 4) {
        u32 value = m_cpu.read32(task_address + i);
        // Its pointers are the RAM's own addresses there.
        writeData(TASK_PLACE + i, value >= 0x80000000 ? value & 0x1FFFFFFF : value, 4);
    }
    const u32 boot = m_cpu.read32(task_address + TASK_BOOT);
    const u32 boot_size = std::min(m_cpu.read32(task_address + TASK_BOOT_SIZE), MEMORY_SIZE);
    for (u32 i = 0; i < boot_size; i++) {
        m_program[i] = m_cpu.read8(boot + i);
    }
    m_pc = 0;
    m_next_pc = 4;
    m_is_running = true;
    for (u64 count = 0; m_is_running; count++) {
        if (count == MOST_INSTRUCTIONS) {
            throw Fault("RSP: its program doesn't end");
        }
        const u32 at = m_pc % MEMORY_SIZE;
        const u32 op = u32(m_program[at]) << 24 | u32(m_program[at + 1]) << 16 | u32(m_program[at + 2]) << 8 | m_program[at + 3];
        m_pc = m_next_pc;
        m_next_pc += 4;
        executeScalar(op);
        m_regs[0] = 0;
        instructions++;
    }
}

void Rsp::branch(bool taken, u32 op) {
    if (taken) {
        m_next_pc = m_pc + (static_cast<u32>(static_cast<s32>(static_cast<s16>(op))) << 2);
    }
}

void Rsp::executeScalar(u32 op) {
    const u32 rs = m_regs[(op >> 21) & 31];
    const u32 rt = m_regs[(op >> 16) & 31];
    u32& to_rt = m_regs[(op >> 16) & 31];
    u32& to_rd = m_regs[(op >> 11) & 31];
    const u32 shift = (op >> 6) & 31;
    const u32 plain = op & 0xFFFF;
    const u32 extended = static_cast<u32>(static_cast<s32>(static_cast<s16>(op)));
    switch (op >> 26) {
        case 0x00:
            switch (op & 63) {
                case 0x00: to_rd = rt << shift; break;
                case 0x02: to_rd = rt >> shift; break;
                case 0x03: to_rd = static_cast<u32>(static_cast<s32>(rt) >> shift); break;
                case 0x04: to_rd = rt << (rs & 31); break;
                case 0x06: to_rd = rt >> (rs & 31); break;
                case 0x07: to_rd = static_cast<u32>(static_cast<s32>(rt) >> (rs & 31)); break;
                case 0x08: m_next_pc = rs; break;
                case 0x09: {
                    const u32 back = m_next_pc;
                    m_next_pc = rs;
                    to_rd = back;
                    break;
                }
                case 0x0D: m_is_running = false; break;
                case 0x20:
                case 0x21: to_rd = rs + rt; break;
                case 0x22:
                case 0x23: to_rd = rs - rt; break;
                case 0x24: to_rd = rs & rt; break;
                case 0x25: to_rd = rs | rt; break;
                case 0x26: to_rd = rs ^ rt; break;
                case 0x27: to_rd = ~(rs | rt); break;
                case 0x2A: to_rd = static_cast<s32>(rs) < static_cast<s32>(rt); break;
                case 0x2B: to_rd = rs < rt; break;
                default: unknown("instruction", op);
            }
            break;
        case 0x01: {
            const u32 kind = (op >> 16) & 31;
            const bool is_negative = static_cast<s32>(rs) < 0;
            if ((kind & 0x10) != 0) {
                m_regs[31] = m_next_pc;
            }
            branch((kind & 1) != 0 ? !is_negative : is_negative, op);
            break;
        }
        case 0x02: m_next_pc = (op & 0x3FFFFFF) << 2; break;
        case 0x03:
            m_regs[31] = m_next_pc;
            m_next_pc = (op & 0x3FFFFFF) << 2;
            break;
        case 0x04: branch(rs == rt, op); break;
        case 0x05: branch(rs != rt, op); break;
        case 0x06: branch(static_cast<s32>(rs) <= 0, op); break;
        case 0x07: branch(static_cast<s32>(rs) > 0, op); break;
        case 0x08:
        case 0x09: to_rt = rs + extended; break;
        case 0x0A: to_rt = static_cast<s32>(rs) < static_cast<s32>(extended); break;
        case 0x0B: to_rt = rs < extended; break;
        case 0x0C: to_rt = rs & plain; break;
        case 0x0D: to_rt = rs | plain; break;
        case 0x0E: to_rt = rs ^ plain; break;
        case 0x0F: to_rt = plain << 16; break;
        case 0x10: executeControl(op); break;
        case 0x12: (op & (1u << 25)) != 0 ? executeVector(op) : executeMove(op); break;
        case 0x20: to_rt = static_cast<u32>(static_cast<s32>(static_cast<s8>(readData(rs + extended, 1)))); break;
        case 0x21: to_rt = static_cast<u32>(static_cast<s32>(static_cast<s16>(readData(rs + extended, 2)))); break;
        case 0x23: to_rt = readData(rs + extended, 4); break;
        case 0x24: to_rt = readData(rs + extended, 1); break;
        case 0x25: to_rt = readData(rs + extended, 2); break;
        case 0x28: writeData(rs + extended, rt, 1); break;
        case 0x29: writeData(rs + extended, rt, 2); break;
        case 0x2B: writeData(rs + extended, rt, 4); break;
        case 0x32: loadVector(op); break;
        case 0x3A: storeVector(op); break;
        default: unknown("instruction", op);
    }
}

// The registers that copy between the RAM and the RSP. A copy is done at once here, so it is never busy.
void Rsp::executeControl(u32 op) {
    const u32 kind = (op >> 21) & 31;
    const u32 reg = (op >> 11) & 31;
    if (kind == 0) {
        m_regs[(op >> 16) & 31] = 0;
        return;
    }
    const u32 value = m_regs[(op >> 16) & 31];
    switch (reg) {
        case 0: m_copy_data = value; break;
        case 1: m_copy_ram = value; break;
        case 2: copy(false, value); break;
        case 3: copy(true, value); break;
        case 4: break;  // signals to the main processor
        case 7: break;
        default: unknown("control register", op);
    }
}

void Rsp::executeMove(u32 op) {
    const u32 kind = (op >> 21) & 31;
    const u32 rt = (op >> 16) & 31;
    const u32 vs = (op >> 11) & 31;
    const u32 element = (op >> 7) & 15;
    if (kind == 0) {
        m_regs[rt] = static_cast<u32>(static_cast<s32>(static_cast<s16>(vectorByte(vs, element) << 8 | vectorByte(vs, (element + 1) & 15))));
    } else if (kind == 4) {
        setVectorByte(vs, element, static_cast<u8>(m_regs[rt] >> 8));
        if (element < 15) {
            setVectorByte(vs, element + 1, static_cast<u8>(m_regs[rt]));
        }
    } else if (kind == 2) {
        u32 flags = 0;
        for (u32 i = 0; i < 8; i++) {
            const bool low = (vs & 3) == 0 ? m_carry[i] : m_compare[i];
            const bool high = (vs & 3) == 0 ? m_not_equal[i] : m_compare_high[i];
            flags |= u32(low) << i | u32(high) << (i + 8);
        }
        m_regs[rt] = flags;
    } else if (kind == 6 && (vs & 3) < 2) {
        for (u32 i = 0; i < 8; i++) {
            const bool low = (m_regs[rt] >> i & 1) != 0;
            const bool high = (m_regs[rt] >> (i + 8) & 1) != 0;
            ((vs & 3) == 0 ? m_carry : m_compare)[i] = low;
            ((vs & 3) == 0 ? m_not_equal : m_compare_high)[i] = high;
        }
    } else {
        unknown("move", op);
    }
}

void Rsp::loadVector(u32 op) {
    const u32 kind = (op >> 11) & 31;
    const u32 vt = (op >> 16) & 31;
    const u32 element = (op >> 7) & 15;
    const s32 offset = static_cast<s32>(op << 25) >> 25;
    const u32 base = m_regs[(op >> 21) & 31];
    if (kind <= 3) {  // 1, 2, 4 or 8 bytes
        const u32 address = base + static_cast<u32>(offset * (1 << kind));
        for (u32 i = 0; i < (1u << kind) && element + i < 16; i++) {
            setVectorByte(vt, element + i, m_data[(address + i) % MEMORY_SIZE]);
        }
        return;
    }
    const u32 address = base + static_cast<u32>(offset * 16);
    if (kind == 4) {  // from there to the end of its 16 bytes
        for (u32 i = 0; (address & 15) + i < 16 && element + i < 16; i++) {
            setVectorByte(vt, element + i, m_data[(address + i) % MEMORY_SIZE]);
        }
    } else if (kind == 5) {  // the rest of them: what is before there
        for (u32 i = 0; i < (address & 15); i++) {
            const u32 to = 16 - (address & 15) + element + i;
            if (to < 16) {
                setVectorByte(vt, to, m_data[((address & ~15u) + i) % MEMORY_SIZE]);
            }
        }
    } else {
        unknown("vector load", op);
    }
}

void Rsp::storeVector(u32 op) {
    const u32 kind = (op >> 11) & 31;
    const u32 vt = (op >> 16) & 31;
    const u32 element = (op >> 7) & 15;
    const s32 offset = static_cast<s32>(op << 25) >> 25;
    const u32 base = m_regs[(op >> 21) & 31];
    if (kind <= 3) {
        const u32 address = base + static_cast<u32>(offset * (1 << kind));
        for (u32 i = 0; i < (1u << kind); i++) {
            m_data[(address + i) % MEMORY_SIZE] = vectorByte(vt, (element + i) & 15);
        }
        return;
    }
    const u32 address = base + static_cast<u32>(offset * 16);
    if (kind == 4) {
        for (u32 i = 0; (address & 15) + i < 16; i++) {
            m_data[(address + i) % MEMORY_SIZE] = vectorByte(vt, (element + i) & 15);
        }
    } else if (kind == 5) {
        for (u32 i = 0; i < (address & 15); i++) {
            m_data[((address & ~15u) + i) % MEMORY_SIZE] = vectorByte(vt, (element + 16 - (address & 15) + i) & 15);
        }
    } else {
        unknown("vector store", op);
    }
}

void Rsp::executeVector(u32 op) {
    const u32 element = (op >> 21) & 15;
    const Vector left = m_vectors[(op >> 11) & 31];
    const Vector whole = m_vectors[(op >> 16) & 31];
    Vector& to = m_vectors[(op >> 6) & 31];
    const u32 kind = op & 63;
    if (kind == 0x37) {
        return;
    }
    if (kind == 0x33) {  // moves one number
        const u32 at = (op >> 11) & 7;
        for (u32 i = 0; i < 8; i++) {
            m_acc[i] = (m_acc[i] & ~0xFFFFLL) | whole[pick(element, i)];
        }
        to[at] = whole[pick(element, at)];
        return;
    }
    for (u32 i = 0; i < 8; i++) {
        const u16 a = left[i];
        const u16 b = whole[pick(element, i)];
        const s64 sa = static_cast<s16>(a);
        const s64 sb = static_cast<s16>(b);
        s64& acc = m_acc[i];
        const auto setLow = [&](u32 value) { acc = (acc & ~0xFFFFLL) | (value & 0xFFFF); };
        const auto middle = [&] { return static_cast<u16>(clampSigned(acc >> 16)); };
        // The low 16 bits, or their end if the whole is too large for 32.
        const auto low = [&] {
            const s64 high = acc >> 16;
            return static_cast<u16>(high < -0x8000 ? 0 : high > 0x7FFF ? 0xFFFF : acc & 0xFFFF);
        };
        switch (kind) {
            case 0x00:
                acc = sa * sb * 2 + 0x8000;
                to[i] = middle();
                break;
            case 0x01:
                acc = sa * sb * 2 + 0x8000;
                to[i] = static_cast<u16>(acc < 0 ? 0 : (acc >> 16) > 0x7FFF ? 0xFFFF : acc >> 16);
                break;
            case 0x04:
                acc = (s64(a) * b) >> 16;
                to[i] = static_cast<u16>(acc);
                break;
            case 0x05:
                acc = sa * b;
                to[i] = static_cast<u16>(acc >> 16);
                break;
            case 0x06:
                acc = s64(a) * sb;
                to[i] = static_cast<u16>(acc);
                break;
            case 0x07:
                acc = sa * sb * 65536;
                to[i] = middle();
                break;
            case 0x08:
                acc = keep48(acc + sa * sb * 2);
                to[i] = middle();
                break;
            case 0x09:
                acc = keep48(acc + sa * sb * 2);
                to[i] = static_cast<u16>(acc < 0 ? 0 : (acc >> 16) > 0x7FFF ? 0xFFFF : acc >> 16);
                break;
            case 0x0C:
                acc = keep48(acc + ((s64(a) * b) >> 16));
                to[i] = low();
                break;
            case 0x0D:
                acc = keep48(acc + sa * b);
                to[i] = middle();
                break;
            case 0x0E:
                acc = keep48(acc + s64(a) * sb);
                to[i] = low();
                break;
            case 0x0F:
                acc = keep48(acc + sa * sb * 65536);
                to[i] = middle();
                break;
            case 0x10: {
                const s64 sum = sa + sb + (m_carry[i] ? 1 : 0);
                setLow(static_cast<u32>(sum));
                to[i] = static_cast<u16>(clampSigned(sum));
                m_carry[i] = m_not_equal[i] = false;
                break;
            }
            case 0x11: {
                const s64 rest = sa - sb - (m_carry[i] ? 1 : 0);
                setLow(static_cast<u32>(rest));
                to[i] = static_cast<u16>(clampSigned(rest));
                m_carry[i] = m_not_equal[i] = false;
                break;
            }
            case 0x13: {
                const s64 value = sa > 0 ? sb : sa < 0 ? -sb : 0;
                setLow(static_cast<u32>(value));
                to[i] = static_cast<u16>(clampSigned(value));
                break;
            }
            case 0x14: {
                const u32 sum = u32(a) + b;
                setLow(sum);
                to[i] = static_cast<u16>(sum);
                m_carry[i] = sum > 0xFFFF;
                m_not_equal[i] = false;
                break;
            }
            case 0x15: {
                const s32 rest = s32(a) - b;
                setLow(static_cast<u32>(rest));
                to[i] = static_cast<u16>(rest);
                m_carry[i] = rest < 0;
                m_not_equal[i] = rest != 0;
                break;
            }
            case 0x1D:
                to[i] = static_cast<u16>(element == 8 ? acc >> 32 : element == 9 ? acc >> 16 : element == 10 ? acc : 0);
                break;
            case 0x20:
            case 0x21:
            case 0x22:
            case 0x23: {
                const bool is_equal = a == b;
                const bool both = m_carry[i] && m_not_equal[i];
                const bool is_left = kind == 0x20   ? sa < sb || (is_equal && both)
                                     : kind == 0x21 ? is_equal && !m_not_equal[i]
                                     : kind == 0x22 ? !is_equal || m_not_equal[i]
                                                    : sa > sb || (is_equal && !both);
                to[i] = is_left ? a : b;
                setLow(to[i]);
                m_compare[i] = is_left;
                m_compare_high[i] = false;
                m_carry[i] = m_not_equal[i] = false;
                break;
            }
            case 0x27:
                to[i] = m_compare[i] ? a : b;
                setLow(to[i]);
                break;
            case 0x28: to[i] = a & b; setLow(to[i]); break;
            case 0x29: to[i] = static_cast<u16>(~(a & b)); setLow(to[i]); break;
            case 0x2A: to[i] = a | b; setLow(to[i]); break;
            case 0x2B: to[i] = static_cast<u16>(~(a | b)); setLow(to[i]); break;
            case 0x2C: to[i] = a ^ b; setLow(to[i]); break;
            case 0x2D: to[i] = static_cast<u16>(~(a ^ b)); setLow(to[i]); break;
            default: unknown("vector instruction", op);
        }
    }
}
