#include "callstack.hpp"

#define NOMINMAX
#include <windows.h>
// After windows.h:
#include <dbghelp.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <mutex>
#include <vector>

namespace {

constexpr int MAX_FRAMES = 64;
constexpr std::size_t STACK_COPY_BYTES = 512 * 1024;

// dbghelp works for one thread at a time.
std::timed_mutex s_dbghelp_lock;
HANDLE s_process = nullptr;

// A stopped thread's stack, copied so that the thread can go on before dbghelp reads it.
struct StackCopy {
    std::vector<char> memory;
    DWORD64 address = 0;
    std::size_t size = 0;
};
const StackCopy* s_stack_copy = nullptr;  // the one being read, or null to read the real memory

// Goes on without the lock after 2 seconds: then the thread that has it has crashed, or is stuck.
class DbghelpLock {
public:
    DbghelpLock() : m_locked(s_dbghelp_lock.try_lock_for(std::chrono::seconds(2))) {}
    ~DbghelpLock() {
        if (m_locked) {
            s_dbghelp_lock.unlock();
        }
    }
    DbghelpLock(const DbghelpLock&) = delete;
    DbghelpLock& operator=(const DbghelpLock&) = delete;

private:
    bool m_locked;
};

void startDbghelp() {
    if (s_process != nullptr) {
        return;
    }
    // A handle of our own: dbghelp keeps its data per handle, and other libraries may use it too.
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &s_process, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_FAIL_CRITICAL_ERRORS |
                  SYMOPT_NO_PROMPTS);
    // Look for PDBs only beside the program. The default would follow _NT_SYMBOL_PATH, which on a
    // developer's PC often means downloading from Microsoft.
    static wchar_t folder[1024];
    GetModuleFileNameW(nullptr, folder, static_cast<DWORD>(std::size(folder)));
    if (wchar_t* const slash = std::wcsrchr(folder, L'\\'); slash != nullptr) {
        *slash = L'\0';
    }
    SymInitializeW(s_process, folder, FALSE);
}

// Tells dbghelp about the program or DLL at this address, if there is one. Its own function for
// finding them all waits for the program loader, which a crashed thread may have locked.
void loadModuleAt(DWORD64 address) {
    MEMORY_BASIC_INFORMATION region = {};
    if (SymGetModuleBase64(s_process, address) != 0 ||
        VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof(region)) == 0 ||
        region.Type != MEM_IMAGE) {
        return;
    }
    // Gives a path like \Device\HarddiskVolume3\..., which files can be opened with behind this
    // prefix. GetModuleFileName() would wait for the loader too.
    wchar_t path[1024] = L"\\\\?\\GLOBALROOT";
    const std::size_t prefix = std::wcslen(path);
    if (GetMappedFileNameW(GetCurrentProcess(), region.AllocationBase, path + prefix,
                           static_cast<DWORD>(std::size(path) - prefix)) == 0) {
        return;
    }
    const char* const module = static_cast<const char*>(region.AllocationBase);
    const auto& headers = *reinterpret_cast<const IMAGE_NT_HEADERS*>(
        module + reinterpret_cast<const IMAGE_DOS_HEADER*>(module)->e_lfanew);
    SymLoadModuleExW(s_process, nullptr, path, nullptr, reinterpret_cast<DWORD64>(module),
                     headers.OptionalHeader.SizeOfImage, nullptr, 0);
}

DWORD64 CALLBACK moduleBase(HANDLE process, DWORD64 address) {
    loadModuleAt(address);
    return SymGetModuleBase64(process, address);
}

void* CALLBACK functionTable(HANDLE process, DWORD64 address) {
    loadModuleAt(address);
    return SymFunctionTableAccess64(process, address);
}

BOOL CALLBACK readMemory(HANDLE process, DWORD64 address, PVOID out, DWORD size, LPDWORD bytes_read) {
    if (s_stack_copy != nullptr && address >= s_stack_copy->address &&
        address + size <= s_stack_copy->address + s_stack_copy->size) {
        std::memcpy(out, s_stack_copy->memory.data() + (address - s_stack_copy->address), size);
        *bytes_read = size;
        return TRUE;
    }
    SIZE_T read = 0;
    const BOOL good = ReadProcessMemory(process, reinterpret_cast<const void*>(address), out, size, &read);
    *bytes_read = static_cast<DWORD>(read);
    return good;
}

const char* fileName(const char* path) {
    const char* const slash = std::max(std::strrchr(path, '\\'), std::strrchr(path, '/'));
    return slash != nullptr ? slash + 1 : path;
}

// "  3  RR_bikeUpdate (bike.cpp:120)", or for code without a PDB "  3  Sleep+0x12 (KERNEL32)".
void addFrame(TextBuffer& out, int number, DWORD64 address, DWORD inline_context) {
    out.add("  {:2}  ", number);

    alignas(SYMBOL_INFO) char memory[sizeof(SYMBOL_INFO) + 512] = {};
    SYMBOL_INFO& symbol = *reinterpret_cast<SYMBOL_INFO*>(memory);
    symbol.SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol.MaxNameLen = 512;
    DWORD64 offset = 0;
    const bool has_name = SymFromInlineContext(s_process, address, inline_context, &offset, &symbol) != FALSE;

    IMAGEHLP_LINE64 line = {};
    line.SizeOfStruct = sizeof(line);
    DWORD line_offset = 0;
    if (has_name && SymGetLineFromInlineContext(s_process, address, inline_context, 0, &line_offset, &line)) {
        out.add("{} ({}:{})\n", static_cast<const char*>(symbol.Name), fileName(line.FileName), line.LineNumber);
        return;
    }
    IMAGEHLP_MODULE64 module = {};
    module.SizeOfStruct = sizeof(module);
    const char* const module_name =
        SymGetModuleInfo64(s_process, address, &module) ? static_cast<const char*>(module.ModuleName) : "no module";
    if (has_name) {
        out.add("{}+{:#x} ({})\n", static_cast<const char*>(symbol.Name), offset, module_name);
    } else {
        out.add("{:#x} ({}+{:#x})\n", address, module_name, address - module.BaseOfImage);
    }
}

// Needs the dbghelp lock.
void addStack(TextBuffer& out, HANDLE thread, CONTEXT context, int skipped) {
    int number = 0;
    if (moduleBase(s_process, context.Rip) == 0) {
        // A call to a bad address, such as a null function pointer: no code there to tell dbghelp
        // how to go back, but the return address is on top of the stack.
        out.add("  {:2}  {:#x} (not code)\n", number++, context.Rip);
        DWORD bytes_read = 0;
        readMemory(s_process, context.Rsp, &context.Rip, sizeof(context.Rip), &bytes_read);
        context.Rsp += sizeof(context.Rip);
        context.Rip--;
    }

    STACKFRAME_EX frame = {};
    frame.StackFrameSize = sizeof(frame);
    frame.AddrPC = {context.Rip, 0, AddrModeFlat};
    frame.AddrStack = {context.Rsp, 0, AddrModeFlat};
    frame.AddrFrame = {context.Rbp, 0, AddrModeFlat};
    frame.InlineFrameContext = INLINE_FRAME_CONTEXT_INIT;
    const DWORD64 first_address = context.Rip;
    while (StackWalkEx(IMAGE_FILE_MACHINE_AMD64, s_process, thread, &frame, &context, readMemory,
                       functionTable, moduleBase, nullptr, SYM_STKWALK_DEFAULT) &&
           frame.AddrPC.Offset != 0) {
        if (skipped > 0) {
            skipped--;
            continue;
        }
        if (number == MAX_FRAMES) {
            out.add("  ... and more\n");
            break;
        }
        // Outer functions have the address they return to, which can already be the next line.
        const DWORD64 address = frame.AddrPC.Offset;
        addFrame(out, number++, address == first_address ? address : address - 1, frame.InlineFrameContext);
    }
}

// Between stopping the thread and letting it go on, use only plain system calls: it may hold the
// lock of the heap or of Windows' program loader, and waiting for that would never end.
bool copyStoppedThread(HANDLE thread, CONTEXT& context, StackCopy& copy) {
    if (SuspendThread(thread) == static_cast<DWORD>(-1)) {
        return false;
    }
    copy.size = 0;
    const bool has_context = GetThreadContext(thread, &context) != FALSE;
    MEMORY_BASIC_INFORMATION region = {};
    if (has_context && VirtualQuery(reinterpret_cast<const void*>(context.Rsp), &region, sizeof(region)) != 0) {
        const DWORD64 end = reinterpret_cast<DWORD64>(region.BaseAddress) + region.RegionSize;
        SIZE_T bytes_read = 0;
        ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(context.Rsp), copy.memory.data(),
                          std::min<std::size_t>(end - context.Rsp, copy.memory.size()), &bytes_read);
        copy.address = context.Rsp;
        copy.size = bytes_read;
    }
    ResumeThread(thread);
    return has_context;
}

void addThreadTitle(TextBuffer& out, HANDLE thread, DWORD id) {
    char name[64] = "";
    wchar_t* wide_name = nullptr;
    if (SUCCEEDED(GetThreadDescription(thread, &wide_name))) {
        WideCharToMultiByte(CP_UTF8, 0, wide_name, -1, name, sizeof(name), nullptr, nullptr);
        LocalFree(wide_name);
    }
    out.add("Thread {} {}\n", id, static_cast<const char*>(name));
}

}  // namespace

void prepareCallStacks() {
    const DbghelpLock lock;
    startDbghelp();
    // Asking for any name loads the program's PDB.
    const DWORD64 address = reinterpret_cast<DWORD64>(&prepareCallStacks);
    loadModuleAt(address);
    alignas(SYMBOL_INFO) char memory[sizeof(SYMBOL_INFO) + 1] = {};
    SYMBOL_INFO& symbol = *reinterpret_cast<SYMBOL_INFO*>(memory);
    symbol.SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol.MaxNameLen = 1;
    SymFromAddr(s_process, address, nullptr, &symbol);
}

__declspec(noinline) void addThisCallStack(TextBuffer& out, int skipped) {
    const DbghelpLock lock;
    startDbghelp();
    CONTEXT context = {};
    RtlCaptureContext(&context);
    addStack(out, GetCurrentThread(), context, skipped + 1);
}

void addCrashedCallStack(TextBuffer& out, const void* registers) {
    const DbghelpLock lock;
    s_stack_copy = nullptr;
    startDbghelp();
    // The thread handle is only used to read registers, which the context already has.
    addStack(out, GetCurrentThread(), *static_cast<const CONTEXT*>(registers), 0);
}

void addOtherCallStacks(TextBuffer& out) {
    const DbghelpLock lock;
    startDbghelp();
    StackCopy copy;
    copy.memory.resize(STACK_COPY_BYTES);
    const HANDLE threads = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (threads == INVALID_HANDLE_VALUE) {
        return;
    }
    THREADENTRY32 entry = {};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Thread32First(threads, &entry); more; more = Thread32Next(threads, &entry)) {
        if (entry.th32OwnerProcessID != GetCurrentProcessId() || entry.th32ThreadID == GetCurrentThreadId()) {
            continue;
        }
        const HANDLE thread = OpenThread(THREAD_ALL_ACCESS, FALSE, entry.th32ThreadID);
        if (thread == nullptr) {
            continue;
        }
        CONTEXT context = {};
        context.ContextFlags = CONTEXT_FULL;
        addThreadTitle(out, thread, entry.th32ThreadID);
        if (copyStoppedThread(thread, context, copy)) {
            s_stack_copy = &copy;
            addStack(out, thread, context, 0);
            s_stack_copy = nullptr;
        }
        CloseHandle(thread);
    }
    CloseHandle(threads);
}
