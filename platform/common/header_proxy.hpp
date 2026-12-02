#pragma once

// The request headers of a source the platform's player can't be given them (Media Foundation's
// Media Engine, AVFoundation's AVPlayer), as Nucleus's HeaderProxy: its URL through a loopback
// proxy that adds them to every request it forwards. The proxied URL keeps the source's path under
// a prefix of its own, so the relative URLs an HLS playlist holds (its variants, segments, keys)
// resolve to the proxy too and carry the headers; byte ranges, status codes and the body pass
// through as they are.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace kompoz::platform {

// One request forwarded: its answer's status and headers, then its body as it comes (each false
// from the callbacks stops it: the player went away). False when the server couldn't be reached.
struct ProxyResponse {
    int status = 0;
    std::vector<std::pair<std::string, std::string>> headers;
};
using ProxyFetch = std::function<bool(const std::string& method, const std::string& url, const std::map<std::string, std::string>& headers,
                                      const std::function<bool(const ProxyResponse&)>& response,
                                      const std::function<bool(const uint8_t*, size_t)>& body)>;

// The platform's HTTP client (Windows': WinINet, set here; macOS': NSURLSession, set by its video
// engine; elsewhere libcurl's where Kompoz has it).
void setProxyFetch(ProxyFetch fetch);

// The URI itself without headers or when it isn't http(s); else its URL through the proxy (started
// on the first).
std::string proxiedUri(const std::string& uri, const std::map<std::string, std::string>& headers);

} // namespace kompoz::platform
