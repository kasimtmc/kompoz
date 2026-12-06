// The loopback proxy that adds a source's request headers (header_proxy.hpp): a listening socket of
// its own on 127.0.0.1, a thread per connection, each request forwarded with the platform's HTTP
// client.

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wininet.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "header_proxy.hpp"

#include "system.hpp"

#ifdef KOMPOZ_CURL
#include <curl/curl.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace kompoz::platform {

namespace {

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket kNoSocket = INVALID_SOCKET;
void closeSocket(Socket s) { closesocket(s); }
constexpr int kSendFlags = 0;
#else
using Socket = int;
constexpr Socket kNoSocket = -1;
void closeSocket(Socket s) { ::close(s); }
#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;  // (a player that went away: an error, not SIGPIPE)
#else
constexpr int kSendFlags = 0;
#endif
#endif

bool sendAll(Socket s, const void* data, size_t size) {
    const char* p = static_cast<const char*>(data);
    while (size > 0) {
        auto sent = ::send(s, p, int(std::min<size_t>(size, 1 << 20)), kSendFlags);
        if (sent <= 0) return false;
        p += sent, size -= size_t(sent);
    }
    return true;
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

const char* reason(int status) {
    switch (status) {
    case 200: return "OK";
    case 206: return "Partial Content";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 416: return "Range Not Satisfiable";
    default: return status < 400 ? "OK" : "Error";
    }
}

struct Route {
    std::string origin;  // scheme://host[:port]
    std::map<std::string, std::string> headers;
    std::filesystem::path directory;  // (or a stored download's files: servedFileUri)
};

struct Proxy {
    std::mutex lock;
    ProxyFetch fetch;
    std::map<std::string, Route> routes;
    int next = 0;
    int port = 0;  // (0: not listening)
};
Proxy& proxy() {
    static auto* p = new Proxy;  // (for the process: its threads may outlive main)
    return *p;
}

// A file of a route's directory, byte ranges as asked.
void serveFile(Socket client, const std::string& method, const std::filesystem::path& directory, std::string name, const std::string& range) {
    auto answer = [&](int status, const std::string& headers) {
        std::string head = "HTTP/1.1 " + std::to_string(status) + " " + reason(status) + "\r\n" + headers + "Connection: close\r\n\r\n";
        return sendAll(client, head.data(), head.size());
    };
    name = name.substr(0, name.find_first_of("?#"));
    std::ifstream in;
    if (!name.empty() && name.find("..") == std::string::npos && name.find('\\') == std::string::npos)
        in.open(directory / std::filesystem::path(std::u8string(name.begin(), name.end())), std::ios::binary | std::ios::ate);
    if (!in) return void(answer(404, "Content-Length: 0\r\n"));
    int64_t length = int64_t(in.tellg()), from = 0, to = length - 1;
    bool partial = false;
    if (size_t eq = range.find('='); eq != std::string::npos && lower(range.substr(0, eq)) == "bytes") {
        std::string spec = range.substr(eq + 1);
        size_t dash = spec.find('-');
        try {
            if (dash == 0) {
                from = std::max<int64_t>(0, length - std::stoll(spec.substr(1)));
            } else if (dash != std::string::npos) {
                from = std::stoll(spec.substr(0, dash));
                if (dash + 1 < spec.size()) to = std::min(to, int64_t(std::stoll(spec.substr(dash + 1))));
            }
            partial = true;
        } catch (...) {
        }
        if (partial && (from >= length || from > to))
            return void(answer(416, "Content-Range: bytes */" + std::to_string(length) + "\r\nContent-Length: 0\r\n"));
    }
    std::string type = "application/octet-stream";
    std::string lowered = lower(name);
    if (lowered.ends_with(".m3u8")) type = "application/vnd.apple.mpegurl";
    else if (lowered.ends_with(".ts")) type = "video/mp2t";
    else if (lowered.ends_with(".mp4") || lowered.ends_with(".m4s")) type = "video/mp4";
    else if (lowered.ends_with(".aac")) type = "audio/aac";
    else if (lowered.ends_with(".vtt") || lowered.ends_with(".webvtt")) type = "text/vtt";
    std::string headers = "Content-Type: " + type + "\r\nAccept-Ranges: bytes\r\nContent-Length: " + std::to_string(to - from + 1) + "\r\n";
    if (partial) headers += "Content-Range: bytes " + std::to_string(from) + "-" + std::to_string(to) + "/" + std::to_string(length) + "\r\n";
    if (!answer(partial ? 206 : 200, headers) || method == "HEAD") return;
    in.seekg(from);
    char buffer[65536];
    for (int64_t left = to - from + 1; left > 0;) {
        in.read(buffer, std::streamsize(std::min<int64_t>(left, int64_t(sizeof buffer))));
        std::streamsize got = in.gcount();
        if (got <= 0 || !sendAll(client, buffer, size_t(got))) break;
        left -= got;
    }
}

// One connection: its request read, forwarded, its answer written back; then closed.
void serve(Socket client) {
    std::string request;
    char buffer[4096];
    while (request.find("\r\n\r\n") == std::string::npos && request.size() < 65536) {
        auto got = ::recv(client, buffer, int(sizeof buffer), 0);
        if (got <= 0) break;
        request.append(buffer, size_t(got));
    }
    auto fail = [&](int status) {
        std::string head = "HTTP/1.1 " + std::to_string(status) + " " + reason(status) + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        sendAll(client, head.data(), head.size());
        closeSocket(client);
    };
    size_t lineEnd = request.find("\r\n");
    size_t space1 = request.find(' '), space2 = space1 == std::string::npos ? space1 : request.find(' ', space1 + 1);
    if (lineEnd == std::string::npos || space2 == std::string::npos || space2 > lineEnd) return fail(400);
    std::string method = request.substr(0, space1), target = request.substr(space1 + 1, space2 - space1 - 1);
    std::string range;
    for (size_t at = lineEnd + 2; at < request.size();) {
        size_t end = request.find("\r\n", at);
        if (end == std::string::npos || end == at) break;
        std::string line = request.substr(at, end - at);
        if (size_t colon = line.find(':'); colon != std::string::npos && lower(line.substr(0, colon)) == "range") {
            range = line.substr(colon + 1);
            range.erase(0, range.find_first_not_of(" \t"));
        }
        at = end + 2;
    }
    // "/<route>/<the source's path>[?query]"
    size_t first = target.find_first_not_of('/');
    if (first == std::string::npos) return fail(404);
    std::string path = target.substr(first);
    std::string key = path.substr(0, path.find('/'));
    std::string rest = path.find('/') == std::string::npos ? std::string() : path.substr(path.find('/') + 1);
    Route route;
    ProxyFetch fetch;
    {
        std::lock_guard l(proxy().lock);
        auto it = proxy().routes.find(key);
        if (it == proxy().routes.end() || (it->second.directory.empty() && !proxy().fetch)) return fail(404);
        route = it->second;
        fetch = proxy().fetch;
    }
    if (!route.directory.empty()) {
        serveFile(client, method, route.directory, rest, range);
        return closeSocket(client);
    }
    std::map<std::string, std::string> headers = route.headers;
    if (!range.empty()) headers["Range"] = range;
    bool head = method == "HEAD", answered = false;
    bool reached = fetch(
        method, route.origin + "/" + rest, headers,
        [&](const ProxyResponse& r) {
            answered = true;
            std::string out = "HTTP/1.1 " + std::to_string(r.status) + " " + reason(r.status) + "\r\n";
            for (const auto& [name, value] : r.headers) {
                std::string n = lower(name);
                if (n == "content-type" || n == "content-range" || n == "accept-ranges" || n == "content-length")
                    out += name + ": " + value + "\r\n";
            }
            out += "Connection: close\r\n\r\n";
            return sendAll(client, out.data(), out.size());
        },
        [&](const uint8_t* data, size_t size) { return !head && sendAll(client, data, size); });
    // (the origin out of reach: the connection closed unanswered, the player sees it fail as it would)
    if (!reached && !answered) platform::log("kompoz: video: the header proxy couldn't reach " + route.origin);
    closeSocket(client);
}

// Listening (once): 127.0.0.1 on a port of the system's choosing, a thread accepting.
int listening() {
    Proxy& p = proxy();
    if (p.port) return p.port;
#ifdef _WIN32
    static WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 0;
#endif
    Socket server = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server == kNoSocket) return 0;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    socklen_t length = sizeof address;
    if (::bind(server, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 || ::listen(server, 64) != 0 ||
        ::getsockname(server, reinterpret_cast<sockaddr*>(&address), &length) != 0) {
        closeSocket(server);
        return 0;
    }
    p.port = ntohs(address.sin_port);
    std::thread([server] {
        while (true) {
            Socket client = ::accept(server, nullptr, nullptr);
            if (client == kNoSocket) continue;
#ifdef SO_NOSIGPIPE
            int on = 1;
            setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
            std::thread(serve, client).detach();
        }
    }).detach();
    return p.port;
}

#ifdef _WIN32
std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}
std::string narrow(const std::wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

// WinINet's: the request as asked (its redirects followed), its answer streamed.
bool winInetFetch(const std::string& method, const std::string& url, const std::map<std::string, std::string>& headers,
                  const std::function<bool(const ProxyResponse&)>& response, const std::function<bool(const uint8_t*, size_t)>& body) {
    // (a player keeps several answers open at once, reading each as it needs it: a stream's picture and its
    // sound, the segments ahead; WinINet's 2 connections a server held the rest back, a DASH stream's sound
    // never asked for)
    static std::once_flag connections;
    std::call_once(connections, [] {
        DWORD most = 64;
        InternetSetOptionW(nullptr, INTERNET_OPTION_MAX_CONNS_PER_SERVER, &most, sizeof most);
        InternetSetOptionW(nullptr, INTERNET_OPTION_MAX_CONNS_PER_1_0_SERVER, &most, sizeof most);
    });
    std::wstring u = wide(url);
    URL_COMPONENTSW parts{};
    parts.dwStructSize = sizeof parts;
    wchar_t host[256] = {}, path[4096] = {}, extra[4096] = {};
    parts.lpszHostName = host, parts.dwHostNameLength = DWORD(std::size(host));
    parts.lpszUrlPath = path, parts.dwUrlPathLength = DWORD(std::size(path));
    parts.lpszExtraInfo = extra, parts.dwExtraInfoLength = DWORD(std::size(extra));
    if (!InternetCrackUrlW(u.c_str(), DWORD(u.size()), 0, &parts)) return false;
    std::wstring userAgent = L"Kompoz";
    std::wstring lines;
    for (const auto& [name, value] : headers) {
        if (lower(name) == "user-agent") userAgent = wide(value);
        else lines += wide(name) + L": " + wide(value) + L"\r\n";
    }
    HINTERNET net = InternetOpenW(userAgent.c_str(), INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!net) return false;
    bool ok = false;
    if (HINTERNET connection = InternetConnectW(net, host, parts.nPort, nullptr, nullptr, INTERNET_SERVICE_HTTP, 0, 0)) {
        DWORD flags = INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_UI | INTERNET_FLAG_NO_COOKIES;
        if (parts.nScheme == INTERNET_SCHEME_HTTPS) flags |= INTERNET_FLAG_SECURE;
        std::wstring object = std::wstring(path) + extra;
        if (HINTERNET request = HttpOpenRequestW(connection, wide(method).c_str(), object.c_str(), nullptr, nullptr, nullptr, flags, 0)) {
            if (HttpSendRequestW(request, lines.empty() ? nullptr : lines.c_str(), DWORD(lines.size()), nullptr, 0)) {
                ok = true;
                ProxyResponse r;
                DWORD status = 0, size = sizeof status;
                HttpQueryInfoW(request, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, nullptr);
                r.status = int(status);
                const std::pair<DWORD, const char*> wanted[] = {{HTTP_QUERY_CONTENT_TYPE, "Content-Type"},
                                                                {HTTP_QUERY_CONTENT_RANGE, "Content-Range"},
                                                                {HTTP_QUERY_ACCEPT_RANGES, "Accept-Ranges"},
                                                                {HTTP_QUERY_CONTENT_LENGTH, "Content-Length"}};
                for (const auto& [query, name] : wanted) {
                    wchar_t value[512];
                    DWORD bytes = sizeof value;
                    if (HttpQueryInfoW(request, query, value, &bytes, nullptr)) r.headers.emplace_back(name, narrow(std::wstring(value, bytes / sizeof(wchar_t))));
                }
                if (response(r)) {
                    uint8_t chunk[65536];
                    DWORD read = 0;
                    while (InternetReadFile(request, chunk, sizeof chunk, &read) && read > 0)
                        if (!body(chunk, read)) break;
                }
            }
            InternetCloseHandle(request);
        }
        InternetCloseHandle(connection);
    }
    InternetCloseHandle(net);
    return ok;
}
#endif

#ifdef KOMPOZ_CURL
// libcurl's: the request as asked (its redirects followed), its answer's headers told once the last
// of them came, its body streamed.
struct CurlCall {
    const std::function<bool(const ProxyResponse&)>* response;
    const std::function<bool(const uint8_t*, size_t)>* body;
    ProxyResponse r;
    bool told = false, stop = false;
};
size_t curlHeader(char* data, size_t size, size_t count, void* user) {
    auto& c = *static_cast<CurlCall*>(user);
    std::string line(data, size * count);
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
    if (line.rfind("HTTP/", 0) == 0) {  // (a new answer: a redirect's followed by the next)
        c.r = ProxyResponse{};
        size_t space = line.find(' ');
        c.r.status = space == std::string::npos ? 0 : std::atoi(line.c_str() + space + 1);
    } else if (line.empty()) {
        if (c.r.status / 100 != 3 && !c.told) {
            c.told = true;
            if (!(*c.response)(c.r)) return 0;
        }
    } else if (size_t colon = line.find(':'); colon != std::string::npos) {
        std::string value = line.substr(colon + 1);
        value.erase(0, value.find_first_not_of(" \t"));
        c.r.headers.emplace_back(line.substr(0, colon), value);
    }
    return size * count;
}
size_t curlBody(char* data, size_t size, size_t count, void* user) {
    auto& c = *static_cast<CurlCall*>(user);
    return (*c.body)(reinterpret_cast<const uint8_t*>(data), size * count) ? size * count : 0;
}
bool curlFetch(const std::string& method, const std::string& url, const std::map<std::string, std::string>& headers,
               const std::function<bool(const ProxyResponse&)>& response, const std::function<bool(const uint8_t*, size_t)>& body) {
    static std::once_flag init;
    std::call_once(init, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    CURL* curl = curl_easy_init();
    if (!curl) return false;
    CurlCall call{&response, &body};
    curl_slist* list = nullptr;
    for (const auto& [name, value] : headers) list = curl_slist_append(list, (name + ": " + value).c_str());
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    if (method == "HEAD") curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, curlHeader);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &call);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlBody);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &call);
    CURLcode result = curl_easy_perform(curl);
    curl_slist_free_all(list);
    curl_easy_cleanup(curl);
    return call.told || result == CURLE_OK;
}
#endif

ProxyFetch defaultFetch() {
#if defined(_WIN32)
    return winInetFetch;
#elif defined(KOMPOZ_CURL)
    return curlFetch;
#else
    return nullptr;
#endif
}

} // namespace

void setProxyFetch(ProxyFetch fetch) {
    std::lock_guard l(proxy().lock);
    proxy().fetch = std::move(fetch);
}

ProxyFetch proxyFetch() {
    std::lock_guard l(proxy().lock);
    if (!proxy().fetch) proxy().fetch = defaultFetch();
    return proxy().fetch;
}

detail::MediaFetch proxyMediaFetch() {
    return [](const std::string& url, const std::map<std::string, std::string>& headers,
              const std::function<bool(const detail::MediaFetchResponse&)>& response, const std::function<bool(const uint8_t*, size_t)>& body) {
        ProxyFetch fetch = proxyFetch();
        if (!fetch) throw std::runtime_error("no HTTP client here to download with");
        return fetch("GET", url, headers, [&](const ProxyResponse& r) { return response({r.status, r.headers}); }, body);
    };
}

std::string servedFileUri(const std::filesystem::path& file) {
    Proxy& p = proxy();
    std::lock_guard l(p.lock);
    std::u8string name = file.filename().u8string();
    int port = listening();
    if (!port) {
        std::u8string path = file.u8string();
        return std::string(path.begin(), path.end());
    }
    std::string key;
    for (const auto& [k, route] : p.routes)
        if (route.directory == file.parent_path()) key = k;
    if (key.empty()) {
        key = "d" + std::to_string(++p.next);
        p.routes[key] = Route{{}, {}, file.parent_path()};
    }
    return "http://127.0.0.1:" + std::to_string(port) + "/" + key + "/" + std::string(name.begin(), name.end());
}

std::string proxiedUri(const std::string& uri, const std::map<std::string, std::string>& headers) {
    bool http = uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0;
    if (headers.empty() || !http) return uri;
    Proxy& p = proxy();
    std::lock_guard l(p.lock);
    if (!p.fetch) p.fetch = defaultFetch();
    int port = p.fetch ? listening() : 0;
    if (!port) {
        platform::log("kompoz: video: no header proxy here: " + uri + " opened without its headers");
        return uri;
    }
    size_t hostStart = uri.find("://") + 3;
    size_t pathStart = uri.find_first_of("/?#", hostStart);
    std::string origin = uri.substr(0, pathStart == std::string::npos ? uri.size() : pathStart);
    std::string rest = pathStart == std::string::npos ? std::string() : uri.substr(pathStart);
    if (size_t hash = rest.find('#'); hash != std::string::npos) rest.erase(hash);
    if (!rest.empty() && rest[0] == '?') rest = "/" + rest;
    std::string key = "r" + std::to_string(++p.next);
    p.routes[key] = Route{origin, headers};
    return "http://127.0.0.1:" + std::to_string(port) + "/" + key + (rest.empty() ? "/" : rest);
}

} // namespace kompoz::platform
