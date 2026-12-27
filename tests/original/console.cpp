#include "console.hpp"

#include <algorithm>
#include <cstdio>

namespace {

// One instruction counts as one processor cycle (the real one needs about 1.5 on average, waiting for memory).
constexpr u64 CYCLES_PER_SECOND = 93'750'000;
constexpr u64 CYCLES_PER_RETRACE = CYCLES_PER_SECOND / 60;

constexpr u32 THREAD_RETURN = 0x80000108;       // a thread's function would return to here
constexpr u32 CART_HANDLE = 0x80000200;         // osCartRomInit's result: the game only passes it on
constexpr u32 CALL_STACK = 0x800FF000;          // top of the stack for call()

// Fields of libultra's structs (the decomp's include/ultra.h).
constexpr u32 QUEUE_VALID_COUNT = 0x08;
constexpr u32 QUEUE_FIRST = 0x0C;
constexpr u32 QUEUE_SIZE = 0x10;
constexpr u32 QUEUE_MESSAGES = 0x14;
constexpr u32 IO_RETURN_QUEUE = 0x04;
constexpr u32 IO_RAM_ADDRESS = 0x08;
constexpr u32 IO_ROM_ADDRESS = 0x0C;
constexpr u32 IO_SIZE = 0x10;
constexpr u32 CONTROLLER_PAD_SIZE = 6;

constexpr u32 OS_EVENT_SP = 4;
constexpr u32 OS_EVENT_SI = 5;
constexpr u32 OS_EVENT_DP = 9;
constexpr u32 M_GFXTASK = 1;
constexpr u32 TV_NTSC = 1;
constexpr u32 PFS_ERR_NOPACK = 1;
constexpr u32 AUDIO_CLOCK_NTSC = 48'681'812;
constexpr u32 FAILED = ~0u;

} // namespace

Console::Console(const Program& program, const std::string& rom_path)
    : m_program(program), m_rom(readFile(rom_path)), m_next_retrace(CYCLES_PER_RETRACE) {
    program.loadInto(cpu);
    // What the boot code in the cartridge leaves for the game.
    cpu.write32(program.address("osTvType"), TV_NTSC);
    cpu.write32(program.address("osMemSize"), Cpu::RAM_SIZE);
    installHooks();
    cpu.on_spin = [this] { idle(); };
}

void Console::boot() {
    cpu.regs = Registers();
    cpu.jumpTo(m_program.address("entrypoint"));
}

// ---- Calling one function ----

Registers Console::call(const std::string& name, const std::vector<Argument>& args) {
    Registers before = cpu.regs;
    Thread* thread_before = m_current;
    bool floats_first = true;
    m_current = nullptr;
    m_in_call = true;
    cpu.regs = Registers();
    cpu.regs.gpr[SP] = (u64)(s64)(s32)CALL_STACK;
    cpu.regs.gpr[RA] = (u64)(s64)(s32)Cpu::HOST_RETURN;
    // The calling convention: the first two arguments go in f12 and f14 as long as only floats came before;
    // else the first four go in a0 - a3, the rest on the stack.
    for (u32 i = 0; i < args.size(); i++) {
        floats_first = floats_first && args[i].is_float;
        if (floats_first && i < 2) {
            cpu.regs.fpr[12 + 2 * i] = args[i].bits;
        } else if (i < 4) {
            cpu.regs.gpr[A0 + i] = (u64)(s64)(s32)args[i].bits;
        } else {
            cpu.write32(CALL_STACK + 4 * i, args[i].bits);
        }
    }
    cpu.jumpTo(m_program.address(name));
    cpu.run();

    Registers result = cpu.regs;
    cpu.regs = before;
    m_current = thread_before;
    m_in_call = false;
    return result;
}

void Console::runWrapped(u32 address) {
    const bool was_in_call = m_in_call;
    m_in_call = true;
    try {
        cpu.runWrapped(address);
    } catch (...) {
        m_in_call = was_in_call;  // a variation can end like this, and the race goes on
        throw;
    }
    m_in_call = was_in_call;
}

ConsoleState Console::save() const {
    ConsoleState state;
    state.m_ram = cpu.saveRam();
    state.m_regs = cpu.regs;
    state.m_instructions = cpu.instructions;
    state.m_threads = m_threads;
    for (const auto& [address, thread] : m_threads) {
        if (&thread == m_current) {
            state.m_current = address;
        }
    }
    std::copy(std::begin(m_events), std::end(m_events), std::begin(state.m_events));
    state.m_retrace = m_retrace;
    state.m_time = m_time;
    state.m_next_retrace = m_next_retrace;
    state.m_ready_count = m_ready_count;
    return state;
}

void Console::load(const ConsoleState& state) {
    cpu.loadRam(state.m_ram);
    cpu.regs = state.m_regs;
    cpu.instructions = state.m_instructions;
    m_threads = state.m_threads;
    m_current = state.m_current != 0 ? &m_threads.at(state.m_current) : nullptr;
    std::copy(std::begin(state.m_events), std::end(state.m_events), std::begin(m_events));
    m_retrace = state.m_retrace;
    m_time = state.m_time;
    m_next_retrace = state.m_next_retrace;
    m_ready_count = state.m_ready_count;
}

// ---- Threads and messages ----

bool Console::send(u32 queue, u32 message) {
    u32 count = cpu.read32(queue + QUEUE_VALID_COUNT);
    u32 size = cpu.read32(queue + QUEUE_SIZE);
    if (count >= size) {
        return false;
    }
    u32 slot = (cpu.read32(queue + QUEUE_FIRST) + count) % size;
    cpu.write32(cpu.read32(queue + QUEUE_MESSAGES) + 4 * slot, message);
    cpu.write32(queue + QUEUE_VALID_COUNT, count + 1);
    wake(queue);
    return true;
}

// Lets the threads that wait for this queue try again. Each repeats its osRecvMesg or osSendMesg; those that come
// too late wait again.
void Console::wake(u32 queue) {
    for (auto& [address, thread] : m_threads) {
        if (thread.waiting_for == queue) {
            thread.waiting_for = 0;
            thread.ready_since = ++m_ready_count;
        }
    }
}

// Interrupts come only here, at the end of a system call: always at the same instruction in every run, and never
// between two steps of the game's scheduler that the console protects with priorities.
void Console::afterSystemCall() {
    if (m_in_call) {
        return;
    }
    while (now() >= m_next_retrace) {
        m_next_retrace += CYCLES_PER_RETRACE;
        retraces++;
        raise(m_retrace);
    }
    schedule();
}

// Goes on with the ready thread of the highest priority; the current one keeps running among equals.
void Console::schedule() {
    Thread* best = m_current && m_current->waiting_for == 0 ? m_current : nullptr;
    if (m_threads.empty()) {
        return;
    }
    for (auto& [address, thread] : m_threads) {
        if (thread.waiting_for == 0 && &thread != best
            && (best == nullptr || thread.priority > best->priority
                || (thread.priority == best->priority && best != m_current
                    && thread.ready_since < best->ready_since))) {
            best = &thread;
        }
    }
    if (best == nullptr) {
        throw Fault("every thread waits, even the idle thread");
    }
    if (best != m_current) {
        if (m_current) {
            m_current->regs = cpu.regs;
        }
        cpu.regs = best->regs;
        m_current = best;
    }
}

// The idle thread runs, so nothing happens before the next retrace: skips the time until then.
void Console::idle() {
    if (now() < m_next_retrace) {
        m_time += m_next_retrace - now();
    }
    afterSystemCall();
}

void Console::copyFromRom(u32 rom_address, u32 ram_address, u32 size) {
    rom_address &= 0x0FFFFFFF;
    if ((u64)rom_address + size > m_rom.size() || (ram_address & 0x1FFFFFFF) + size > Cpu::RAM_SIZE) {
        throw Fault("cartridge copy outside of the ROM or RAM");
    }
    cpu.writeBytes(ram_address, &m_rom[rom_address], size);
}

// ---- The hooks ----

void Console::hook(const char* name, std::function<void()> handler) {
    u64* calls = &hook_calls[name];
    cpu.setHook(m_program.address(name), [calls, handler = std::move(handler)] {
        ++*calls;
        handler();
    });
}

void Console::hookReturning(const char* name, u32 result) {
    hook(name, [this, result] { cpu.returnFromHook(result); });
}

void Console::installHooks() {
    cpu.setHook(THREAD_RETURN, [] { throw Fault("a thread's function returned"); });

    // Threads.
    hookReturning("osInitialize", 0);
    hook("osCreateThread", [this] {             // (thread, id, function, argument, stack, priority)
        Thread thread;
        thread.id = cpu.arg(1);
        thread.priority = (s32)cpu.arg(5);
        thread.waiting_for = FAILED;            // until osStartThread
        thread.regs.gpr[A0] = (u64)(s64)(s32)cpu.arg(3);
        thread.regs.gpr[SP] = (u64)(s64)(s32)(cpu.arg(4) - 16);
        thread.regs.gpr[RA] = (u64)(s64)(s32)THREAD_RETURN;
        thread.regs.pc = cpu.arg(2);
        thread.regs.next_pc = cpu.arg(2) + 4;
        m_threads[cpu.arg(0)] = thread;
        cpu.returnFromHook();
    });
    hook("osStartThread", [this] {
        Thread& thread = m_threads.at(cpu.arg(0));
        thread.waiting_for = 0;
        thread.ready_since = ++m_ready_count;
        cpu.returnFromHook();
        // RR_bootMain runs before there are threads: it goes on to its end and isn't resumed.
        afterSystemCall();
    });
    hook("osSetThreadPri", [this] {
        Thread* thread = cpu.arg(0) ? &m_threads.at(cpu.arg(0)) : m_current;
        thread->priority = (s32)cpu.arg(1);
        cpu.returnFromHook();
        afterSystemCall();
    });
    hookReturning("osSetIntMask", 0);           // interrupts only come in afterSystemCall
    hook("osGetCount", [this] { cpu.returnFromHook((u32)(now() / 2)); });

    // Messages.
    hook("osCreateMesgQueue", [this] {
        u32 queue = cpu.arg(0);
        cpu.write32(queue + QUEUE_VALID_COUNT, 0);
        cpu.write32(queue + QUEUE_FIRST, 0);
        cpu.write32(queue + QUEUE_SIZE, cpu.arg(2));
        cpu.write32(queue + QUEUE_MESSAGES, cpu.arg(1));
        cpu.returnFromHook();
    });
    // A thread that has to wait stays at the function's first instruction and calls it again when it wakes.
    auto wait = [this](u32 queue) {
        if (m_current == nullptr || m_in_call) {
            throw Fault("a function called from outside the game waits for a message");
        }
        cpu.jumpTo(cpu.regs.pc - 4);
        m_current->waiting_for = queue;
        afterSystemCall();
    };
    hook("osRecvMesg", [this, wait] {           // (queue, where to put the message, 1: wait for one)
        u32 queue = cpu.arg(0);
        u32 count = cpu.read32(queue + QUEUE_VALID_COUNT);
        if (count == 0) {
            if (cpu.arg(2)) {
                wait(queue);
            } else {
                cpu.returnFromHook(FAILED);
                afterSystemCall();
            }
            return;
        }
        u32 first = cpu.read32(queue + QUEUE_FIRST);
        if (cpu.arg(1)) {
            cpu.write32(cpu.arg(1), cpu.read32(cpu.read32(queue + QUEUE_MESSAGES) + 4 * first));
        }
        cpu.write32(queue + QUEUE_FIRST, (first + 1) % cpu.read32(queue + QUEUE_SIZE));
        cpu.write32(queue + QUEUE_VALID_COUNT, count - 1);
        wake(queue);
        cpu.returnFromHook(0);
        afterSystemCall();
    });
    hook("osSendMesg", [this, wait] {           // (queue, message, 1: wait for room)
        if (send(cpu.arg(0), cpu.arg(1))) {
            cpu.returnFromHook(0);
            afterSystemCall();
        } else if (cpu.arg(2)) {
            wait(cpu.arg(0));
        } else {
            cpu.returnFromHook(FAILED);
            afterSystemCall();
        }
    });
    hook("osSetEventMesg", [this] {
        m_events[cpu.arg(0) & 15] = {cpu.arg(1), cpu.arg(2)};
        cpu.returnFromHook();
    });
    hook("osSyncPrintf", [this] {
        fprintf(stderr, "game says: %s", cpu.readString(cpu.arg(0)).c_str());
        cpu.returnFromHook();
    });

    // Memory: there is no cache to look after.
    hookReturning("osInvalDCache", 0);
    hookReturning("osWritebackDCacheAll", 0);
    hook("osVirtualToPhysical", [this] { cpu.returnFromHook(cpu.arg(0) & 0x1FFFFFFF); });

    // The cartridge: copies are done at once.
    hookReturning("osCreatePiManager", 0);
    hookReturning("osCartRomInit", CART_HANDLE);
    hook("osPiStartDma", [this] {               // (request, priority, direction, rom, ram, size, queue)
        copyFromRom(cpu.arg(3), cpu.arg(4), cpu.arg(5));
        send(cpu.arg(6), cpu.arg(0));
        cpu.returnFromHook(0);
        afterSystemCall();
    });
    hook("osEPiStartDma", [this] {              // (cartridge, request, direction)
        u32 io = cpu.arg(1);
        copyFromRom(cpu.read32(io + IO_ROM_ADDRESS), cpu.read32(io + IO_RAM_ADDRESS), cpu.read32(io + IO_SIZE));
        send(cpu.read32(io + IO_RETURN_QUEUE), io);
        cpu.returnFromHook(0);
        afterSystemCall();
    });

    // Drawing and sound: the display and audio lists are built by the game, but nobody carries them out. Every
    // task is done as soon as it starts.
    hookReturning("osSpTaskLoad", 0);
    hookReturning("osSpTaskYield", 0);
    hookReturning("osSpTaskYielded", 0);        // "was already done"
    hook("osSpTaskStartGo", [this] {
        raise(m_events[OS_EVENT_SP]);
        if (cpu.read32(cpu.arg(0)) == M_GFXTASK) {
            raise(m_events[OS_EVENT_DP]);
        } else if (on_sound_task) {
            on_sound_task(cpu.arg(0));
        }
        cpu.returnFromHook();
        afterSystemCall();
    });
    hookReturning("osCreateViManager", 0);
    hookReturning("osViSetMode", 0);
    hookReturning("osViSetSpecialFeatures", 0);
    hookReturning("osViSwapBuffer", 0);
    hookReturning("osViBlack", 0);
    hook("osViSetEvent", [this] {               // (queue, message, every how many retraces: always 1)
        m_retrace = {cpu.arg(0), cpu.arg(1)};
        cpu.returnFromHook();
    });
    hookReturning("osAiGetStatus", 0);
    hookReturning("osAiGetLength", 0);
    hook("osAiSetNextBuffer", [this] {          // (sound, bytes)
        if (on_sound) {
            on_sound(cpu.arg(0), cpu.arg(1));
        }
        cpu.returnFromHook(0);
    });
    hook("osAiSetFrequency", [this] {           // the rate the console can really play
        u32 divisor = (u32)((f32)AUDIO_CLOCK_NTSC / (f32)cpu.arg(0) + 0.5f);
        cpu.returnFromHook(AUDIO_CLOCK_NTSC / divisor);
    });

    // One standard controller in port 1, without a pak in it.
    hook("osContInit", [this] {                 // (queue, bit pattern, status[4])
        u32 status = cpu.arg(2);
        cpu.write8(cpu.arg(1), 1);
        for (u32 i = 0; i < 4; i++) {
            cpu.write16(status + 4 * i, i == 0 ? 5 : 0);
            cpu.write8(status + 4 * i + 2, 0);
            cpu.write8(status + 4 * i + 3, i == 0 ? 0 : 8);
        }
        cpu.returnFromHook(0);
    });
    hook("osContStartReadData", [this] {
        raise(m_events[OS_EVENT_SI]);
        cpu.returnFromHook(0);
        afterSystemCall();
    });
    hook("osContGetReadData", [this] {
        for (u32 i = 0; i < 4; i++) {
            const u32 pad = cpu.arg(0) + i * CONTROLLER_PAD_SIZE;
            cpu.write16(pad, i == 0 ? controller.buttons : 0);
            cpu.write8(pad + 2, i == 0 ? (u8)controller.stick_x : 0);
            cpu.write8(pad + 3, i == 0 ? (u8)controller.stick_y : 0);
            cpu.write8(pad + 4, 0);     // no error
        }
        cpu.returnFromHook();
    });
    for (const char* name : {"osMotorInit", "osMotorStart", "osMotorStop", "osPfsInitPak", "osPfsRepairId",
                             "osPfsNumFiles", "osPfsFreeBlocks", "osPfsFileState", "osPfsFindFile",
                             "osPfsAllocateFile", "osPfsDeleteFile", "osPfsReadWriteFile"}) {
        hookReturning(name, PFS_ERR_NOPACK);
    }
}

// ---- Reports ----

std::string Console::crashReport() const {
    Cpu& machine = const_cast<Cpu &>(cpu);
    std::string text = "  at     " + m_program.describe(cpu.regs.pc) + "\n  caller "
                       + m_program.describe((u32)cpu.regs.gpr[RA]) + "\n";
    char line[80];
    u32 sp = (u32)cpu.regs.gpr[SP];
    if (m_current) {
        snprintf(line, sizeof line, "  thread %u, priority %d\n", m_current->id, m_current->priority);
        text += line;
    }
    // Every word on the stack that follows a jal or jalr in the code: the callers, and maybe a few old ones.
    for (u32 at = sp; at < sp + 0x400; at += 4) {
        try {
            u32 address = machine.read32(at);
            if (address >= 0x80000400 && address < 0x8009CB40) {
                u32 before = machine.read32(address - 8);
                if (before >> 26 == 3 || (before >> 26 == 0 && (before & 63) == 9)) {
                    text += "  stack  " + m_program.describe(address) + "\n";
                }
            }
        } catch (const Fault &) {
            break;
        }
    }
    return text;
}
