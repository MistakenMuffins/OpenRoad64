// Reads a small text from a web server, over HTTPS only.
#pragma once

#include <optional>
#include <string>

// Waits for it, some seconds at most for each step. Nothing if it can't be had, or if there is another answer than 200.
std::optional<std::string> readWebText(const std::string& host, const std::string& path);
