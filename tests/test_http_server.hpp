#pragma once

// A little HTTP server for the platform tests (Linux, Windows, macOS): one file served from
// 127.0.0.1 with byte ranges, as a media server does, the headers of each request kept.

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class TestHttpServer {
public:
    explicit TestHttpServer(std::string body, std::string type = "video/mp4") : body_(std::move(body)), type_(std::move(type)) {
#ifdef _WIN32
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
        server_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t length = sizeof address;
        ::bind(server_, reinterpret_cast<sockaddr*>(&address), sizeof address);
        ::listen(server_, 16);
        ::getsockname(server_, reinterpret_cast<sockaddr*>(&address), &length);
        port_ = ntohs(address.sin_port);
        thread_ = std::thread([this] { run(); });
    }
    ~TestHttpServer() {
        stopping_ = true;
#ifdef _WIN32
        closesocket(server_);
#else
        ::shutdown(server_, SHUT_RDWR);
        ::close(server_);
#endif
        thread_.join();
    }
    std::string url(const std::string& path) const { return "http://127.0.0.1:" + std::to_string(port_) + path; }
    // The value of a header (its name in lower case) of the requests so far, the last one's; empty if none had it.
    std::string header(const std::string& name) {
        std::lock_guard l(lock_);
        for (auto it = requests_.rbegin(); it != requests_.rend(); ++it)
            if (auto h = it->find(name); h != it->end()) return h->second;
        return {};
    }
    std::vector<std::string> paths() {
        std::lock_guard l(lock_);
        return paths_;
    }
    int requests() {
        std::lock_guard l(lock_);
        return int(requests_.size());
    }

    // A whole answer (its head and body) to a GET of `url` (http://127.0.0.1:port/...), with these header lines.
    static std::string get(const std::string& url, const std::string& headerLines = {}) {
        size_t hostStart = url.find("://") + 3, colon = url.find(':', hostStart), pathStart = url.find('/', hostStart);
        int port = std::atoi(url.c_str() + colon + 1);
        auto client = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(uint16_t(port));
        std::string out;
        if (::connect(client, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0) {
            std::string request = "GET " + url.substr(pathStart) + " HTTP/1.1\r\nHost: 127.0.0.1\r\n" + headerLines + "\r\n";
            send(client, request.data(), request.size());
            char buffer[4096];
            while (true) {
                auto got = ::recv(client, buffer, int(sizeof buffer), 0);
                if (got <= 0) break;
                out.append(buffer, size_t(got));
            }
        }
#ifdef _WIN32
        closesocket(client);
#else
        ::close(client);
#endif
        return out;
    }

private:
    void run() {
        while (!stopping_) {
            auto client = ::accept(server_, nullptr, nullptr);
#ifdef _WIN32
            if (client == INVALID_SOCKET) continue;
#else
            if (client < 0) continue;
#endif
#ifdef SO_NOSIGPIPE
            int on = 1;
            setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
            std::thread([this, client] { serve(client); }).detach();
        }
    }
    template <class S>
    void serve(S client) {
        std::string request;
        char buffer[4096];
        while (request.find("\r\n\r\n") == std::string::npos) {
            auto got = ::recv(client, buffer, int(sizeof buffer), 0);
            if (got <= 0) break;
            request.append(buffer, size_t(got));
        }
        std::map<std::string, std::string> headers;
        size_t lineEnd = request.find("\r\n");
        std::string first = request.substr(0, lineEnd);
        size_t s1 = first.find(' '), s2 = first.find(' ', s1 + 1);
        std::string method = first.substr(0, s1), path = first.substr(s1 + 1, s2 - s1 - 1);
        for (size_t at = lineEnd + 2; at < request.size();) {
            size_t end = request.find("\r\n", at);
            if (end == std::string::npos || end == at) break;
            std::string line = request.substr(at, end - at);
            if (size_t colon = line.find(':'); colon != std::string::npos) {
                std::string name = line.substr(0, colon), value = line.substr(colon + 1);
                for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
                value.erase(0, value.find_first_not_of(" \t"));
                headers[name] = value;
            }
            at = end + 2;
        }
        {
            std::lock_guard l(lock_);
            requests_.push_back(headers);
            paths_.push_back(path);
        }
        size_t from = 0, to = body_.size() - 1;
        bool ranged = false;
        if (auto r = headers.find("range"); r != headers.end() && r->second.rfind("bytes=", 0) == 0) {
            ranged = true;
            std::string spec = r->second.substr(6);
            size_t dash = spec.find('-');
            from = std::strtoull(spec.c_str(), nullptr, 10);
            if (dash + 1 < spec.size()) to = std::min<size_t>(to, std::strtoull(spec.c_str() + dash + 1, nullptr, 10));
        }
        std::string head;
        if (from > to || from >= body_.size()) {
            head = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */" + std::to_string(body_.size()) + "\r\nContent-Length: 0\r\n";
            from = 1, to = 0;
        } else if (ranged) {
            head = "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + std::to_string(from) + "-" + std::to_string(to) + "/" +
                   std::to_string(body_.size()) + "\r\n";
        } else {
            head = "HTTP/1.1 200 OK\r\n";
        }
        if (from <= to) head += "Content-Length: " + std::to_string(to - from + 1) + "\r\n";
        head += "Content-Type: " + type_ + "\r\nAccept-Ranges: bytes\r\nConnection: close\r\n\r\n";
        send(client, head.data(), head.size());
        if (method != "HEAD" && from <= to) send(client, body_.data() + from, to - from + 1);
#ifdef _WIN32
        closesocket(client);
#else
        ::close(client);
#endif
    }
    template <class S>
    static void send(S client, const char* data, size_t size) {
        while (size > 0) {
#ifdef MSG_NOSIGNAL
            auto sent = ::send(client, data, int(size), MSG_NOSIGNAL);
#else
            auto sent = ::send(client, data, int(size), 0);
#endif
            if (sent <= 0) return;
            data += sent, size -= size_t(sent);
        }
    }

    std::string body_, type_;
#ifdef _WIN32
    SOCKET server_;
#else
    int server_;
#endif
    int port_ = 0;
    std::atomic<bool> stopping_{false};
    std::thread thread_;
    std::mutex lock_;
    std::vector<std::map<std::string, std::string>> requests_;
    std::vector<std::string> paths_;
};
