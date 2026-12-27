// The N64's second processor, the RSP, as far as sound needs it: it runs the program that the game gives it with a list
// of sound commands, and leaves the finished sound in the RAM. Only for tests, to compare our sound with the original's.
#pragma once

#include <array>

#include "cpu.hpp"

class Rsp {
public:
    explicit Rsp(Cpu& cpu) : m_cpu(cpu) {}

    // Runs a task (an OSTask in the RAM) to its end, as the real one does after osSpTaskLoad and osSpTaskStartGo.
    void run(u32 task_address);

    u64 instructions = 0;

private:
    static constexpr u32 MEMORY_SIZE = 0x1000;
    using Vector = std::array<u16, 8>;

    u32 readData(u32 address, u32 size) const;
    void writeData(u32 address, u32 value, u32 size);
    void copy(bool to_ram, u32 length);
    void executeScalar(u32 op);
    void executeControl(u32 op);
    void executeVector(u32 op);
    void executeMove(u32 op);
    void loadVector(u32 op);
    void storeVector(u32 op);
    u8 vectorByte(u32 reg, u32 index) const;
    void setVectorByte(u32 reg, u32 index, u8 value);
    void branch(bool taken, u32 op);

    Cpu& m_cpu;
    std::array<u8, MEMORY_SIZE> m_data{};
    std::array<u8, MEMORY_SIZE> m_program{};
    u32 m_regs[32] = {};
    Vector m_vectors[32] = {};
    s64 m_acc[8] = {};      // 48 bits each
    bool m_carry[8] = {};       // VCO, low half
    bool m_not_equal[8] = {};   // VCO, high half
    bool m_compare[8] = {};     // VCC, low half
    bool m_compare_high[8] = {};
    u32 m_pc = 0;
    u32 m_next_pc = 4;
    u32 m_copy_data = 0;    // where the next copy goes in the RSP's memory; bit 12: in its program
    u32 m_copy_ram = 0;
    bool m_is_running = false;
};
