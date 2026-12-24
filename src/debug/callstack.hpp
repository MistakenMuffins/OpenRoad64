// Call stacks as text, with function names, files and lines. One .cpp per system.
#pragma once

#include <cstddef>
#include <format>
#include <string_view>

// Collects text in memory made beforehand, because after a crash the heap may be broken.
// What doesn't fit is left out.
class TextBuffer {
public:
    TextBuffer(char* memory, std::size_t size) : m_memory(memory), m_size(size) {}

    template <typename... Args>
    void add(std::format_string<Args...> format, Args&&... args) {
        const auto left = static_cast<std::ptrdiff_t>(m_size - m_used);
        const auto result = std::format_to_n(m_memory + m_used, left, format, std::forward<Args>(args)...);
        m_used = static_cast<std::size_t>(result.out - m_memory);
    }
    void clear() { m_used = 0; }
    std::string_view text() const { return {m_memory, m_used}; }

private:
    char* m_memory;
    std::size_t m_size;
    std::size_t m_used = 0;
};

// Loads the program's function names, so that a crash later has less left to do.
void prepareCallStacks();

// The calling thread's stack, without the innermost skipped functions.
void addThisCallStack(TextBuffer& out, int skipped);

// The stack of a thread that crashed and now waits. The registers are the system's own record of
// the moment of the crash; on Windows a CONTEXT.
void addCrashedCallStack(TextBuffer& out, const void* registers);

// The stacks of all threads but the calling one. Each is stopped only while its stack is copied.
void addOtherCallStacks(TextBuffer& out);
