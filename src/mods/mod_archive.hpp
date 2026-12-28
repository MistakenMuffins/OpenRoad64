// Files in one: a ZIP file whose contents aren't compressed. Any tool can open one, or make one with the setting "store".
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct ArchiveFile {
    std::string name;  // with '/' between folders. Never one that leads out of the archive, such as "../x"
    std::string_view contents;
};

// The same files always give the same bytes.
std::string writeArchive(const std::map<std::string, std::string>& files);

// Safe with files from strangers: nothing is read outside of `data`, and it takes no more memory than that. Nothing if it is
// damaged or strange; `problem` then says why. `data` has to stay.
std::optional<std::vector<ArchiveFile>> readArchive(std::string_view data, std::string& problem);
