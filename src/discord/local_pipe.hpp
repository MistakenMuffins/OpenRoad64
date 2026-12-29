// A connection to another program on this PC, through one of Windows' named pipes. Nothing here waits longer than a second,
// whatever the other program does.
#pragma once

#include <memory>
#include <string>
#include <string_view>

class LocalPipe {
public:
    // `name` is without Windows' "\\.\pipe\". Null if there is no such pipe, and always on other systems than Windows.
    static std::unique_ptr<LocalPipe> open(const std::string& name);

    virtual ~LocalPipe() = default;
    // Both are false once the other program has gone, or doesn't take anything any more.
    virtual bool write(std::string_view bytes) = 0;
    virtual bool readWhatIsThere(std::string& bytes) = 0;  // adds it, perhaps nothing
};
