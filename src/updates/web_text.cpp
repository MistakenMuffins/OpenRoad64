#include "updates/web_text.hpp"

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>

#include <memory>

namespace {

constexpr int LONGEST_WAIT_MS = 5000;
constexpr std::size_t MOST_BYTES = 1024 * 1024;

struct CloseWeb {
    void operator()(void* handle) const { WinHttpCloseHandle(handle); }
};
using WebHandle = std::unique_ptr<void, CloseWeb>;

// Our addresses have only plain letters.
std::wstring wide(const std::string& text) { return {text.begin(), text.end()}; }

}  // namespace

std::optional<std::string> readWebText(const std::string& host, const std::string& path) {
    const WebHandle session(WinHttpOpen(L"OpenRoad64", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session || !WinHttpSetTimeouts(session.get(), LONGEST_WAIT_MS, LONGEST_WAIT_MS, LONGEST_WAIT_MS, LONGEST_WAIT_MS)) {
        return std::nullopt;
    }
    const WebHandle connection(WinHttpConnect(session.get(), wide(host).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connection) {
        return std::nullopt;
    }
    const WebHandle request(WinHttpOpenRequest(connection.get(), L"GET", wide(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                               WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!request || !WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) {
        return std::nullopt;
    }
    DWORD status = 0;
    DWORD size = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                             WINHTTP_NO_HEADER_INDEX) || status != HTTP_STATUS_OK) {
        return std::nullopt;
    }
    std::string text;
    char part[4096];
    DWORD count = 0;
    do {
        if (!WinHttpReadData(request.get(), part, sizeof(part), &count) || text.size() + count > MOST_BYTES) {
            return std::nullopt;
        }
        text.append(part, count);
    } while (count > 0);
    return text;
}

#else

std::optional<std::string> readWebText(const std::string&, const std::string&) { return std::nullopt; }

#endif
