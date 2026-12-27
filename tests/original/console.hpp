// The console around the processor: stands in for libultra, Nintendo's system library. Threads, message queues,
// the cartridge, controllers and interrupts are done here in C++, by hooks at the library's functions; everything
// above it is the original game's code.
#pragma once

#include "program.hpp"

#include <map>
#include <bit>

// What is held on the controller.
struct Controller {
    static constexpr u16 A = 0x8000;
    static constexpr u16 B = 0x4000;
    static constexpr u16 Z = 0x2000;
    static constexpr u16 START = 0x1000;
    static constexpr u16 L = 0x0020;
    static constexpr u16 R = 0x0010;
    u16 buttons = 0;
    s8 stick_x = 0;                             // -80 left to 80 right
    s8 stick_y = 0;                             // -80 down to 80 up
};

struct ConsoleThread {
    u32 id;
    s32 priority;
    u32 waiting_for = 0;                    // address of a message queue; 0: can run
    u64 ready_since = 0;                    // the first to be ready goes first
    Registers regs;
};
struct ConsoleEvent {
    u32 queue = 0;
    u32 message = 0;
};

// Everything about a console at one moment, to go on from there as often as you like: Console::save and load.
class ConsoleState {
    friend class Console;
    std::vector<u8> m_ram;
    Registers m_regs;
    u64 m_instructions = 0;
    std::map<u32, ConsoleThread> m_threads;
    u32 m_current = 0;                          // the running thread's address; 0: none
    ConsoleEvent m_events[16];
    ConsoleEvent m_retrace;
    u64 m_time = 0;
    u64 m_next_retrace = 0;
    u64 m_ready_count = 0;
};

class Console {
public:
    Console(const Program& program, const std::string& rom_path);

    void boot();                                // sets the game's entry point as the running program
    void run() { cpu.run(); }                   // until cpu.stop()
    ConsoleState save() const;                  // not from within a hook
    void load(const ConsoleState& state);
    void runWrapped(u32 address);               // Cpu::runWrapped, without interrupts and other threads

    // Calls one original function and returns when it does. Whole numbers and pointers go in as u32 / s32, floats
    // as f32; no function that waits for another thread. The result is in v0 (callInt) or f0 (callFloat).
    template <typename... Args> u32 callInt(const std::string& name, Args... args) {
        return (u32)call(name, {toArgument(args)...}).gpr[V0];
    }
    template <typename... Args> f32 callFloat(const std::string& name, Args... args) {
        Registers result = call(name, {toArgument(args)...});
        return std::bit_cast<f32>(result.fpr[0]);
    }

    std::string crashReport() const;            // where the processor is and who called
    static constexpr u32 SCRATCH = 0x800F0000;  // RAM the game leaves alone with 8 MB: for arguments of call*
    Cpu cpu;
    Controller controller;                      // in port 1
    u64 retraces = 0;
    // Nobody makes sound unless these are set: a list of sound commands is ready (its OSTask), and so is a finished piece
    // of sound (16 bits, left and right in turn), as the game hands it to the speakers.
    std::function<void(u32 task)> on_sound_task;
    std::function<void(u32 address, u32 bytes)> on_sound;
    std::map<std::string, u64> hook_calls;      // how often each hook ran

private:
    using Thread = ConsoleThread;
    using Event = ConsoleEvent;
    struct Argument {
        u32 bits;
        bool is_float;
    };
    static Argument toArgument(u32 value) { return {value, false}; }
    static Argument toArgument(s32 value) { return {(u32)value, false}; }
    static Argument toArgument(f32 value) { return {std::bit_cast<u32>(value), true}; }
    Registers call(const std::string& name, const std::vector<Argument>& args);
    void installHooks();
    void hook(const char* name, std::function<void()> handler);
    void hookReturning(const char* name, u32 result);   // does nothing but return result
    bool send(u32 queue, u32 message);                  // false: full
    void wake(u32 queue);
    void raise(const Event& event) { if (event.queue) send(event.queue, event.message); }
    void afterSystemCall();
    void schedule();
    void idle();
    void copyFromRom(u32 rom_address, u32 ram_address, u32 size);

    const Program& m_program;
    std::vector<u8> m_rom;
    std::map<u32, Thread> m_threads;            // by the address of the game's OSThread
    Thread* m_current = nullptr;
    bool m_in_call = false;                     // call() runs: no interrupts, no other threads
    Event m_events[16];                         // by libultra's OS_EVENT_ number
    Event m_retrace;
    u64 m_time = 0;                             // skipped while nothing ran, in instructions
    u64 m_next_retrace;
    u64 m_ready_count = 0;
    u64 now() const { return cpu.instructions + m_time; }
};
