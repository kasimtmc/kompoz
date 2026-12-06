#pragma once

// MediaDownloads on a desktop's own player (Linux, Windows, macOS platform tests; included after the
// test's CHECK): the HLS copy and red.mp4 downloaded with Kompoz's downloader through the platform's
// HTTP client (their headers on every request), the server gone, then played from the device: the
// file from its path, the stream from the loopback server. `wait` waits for its condition (polling, or
// with the app's events where the player speaks on the main thread: macOS').

#include "../platform/common/header_proxy.hpp"
#include "test_http_server.hpp"
#include "test_session_listener.hpp"

#include <kompoz/media_downloads.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using OfflineWait = std::function<bool(const std::function<bool()>& done, double seconds)>;
static bool pollUntil(const std::function<bool()>& done, double seconds) {
    auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (!done() && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return done();
}

static void downloadsArePlayedOffline(kompoz::detail::PlaybackEngine& engine, const std::filesystem::path& directory, const OfflineWait& wait = pollUntil) {
    using namespace kompoz;
    std::printf("  offline downloads\n");
    detail::setMediaDownloadsPlatform({directory, platform::proxyMediaFetch(), platform::servedFileUri});
    std::string streamUri, fileUri;
    {
        auto files = TestHttpServer::folder(KOMPOZ_TEST_DATA "hls", "/hls");
        std::ifstream in(KOMPOZ_TEST_DATA "red.mp4", std::ios::binary);
        files["/red.mp4"] = {std::string(std::istreambuf_iterator<char>(in), {}), "video/mp4"};
        TestHttpServer server(std::move(files));
        streamUri = server.url("/hls/master.m3u8"), fileUri = server.url("/red.mp4");
        MediaDownloads::download(streamUri, {{"X-Kompoz", "2"}});
        MediaDownloads::download(fileUri, {{"X-Kompoz", "2"}});
        auto done = [] {
            auto list = MediaDownloads::downloads.value();
            return list.size() == 2 && std::all_of(list.begin(), list.end(), [](const MediaDownload& d) {
                       return d.state == DownloadState::COMPLETED || d.state == DownloadState::FAILED;
                   });
        };
        wait(done, 10);
        for (const MediaDownload& d : MediaDownloads::downloads.value()) {
            std::printf("  downloaded %s: %lld bytes %s\n", d.uri.c_str(), (long long)d.bytesDownloaded, d.error.value_or("").c_str());
            CHECK(d.state == DownloadState::COMPLETED && d.bytesDownloaded == d.totalBytes && d.bytesDownloaded > 0);
        }
        std::vector<std::string> paths = server.paths();
        CHECK(std::count(paths.begin(), paths.end(), std::string("/hls/red1.ts")) == 1 && server.header("x-kompoz") == "2");
    }
    std::optional<std::string> storedStream = detail::storedMediaUri(streamUri), storedFile = detail::storedMediaUri(fileUri);
    CHECK(storedStream && storedStream->rfind("http://127.0.0.1:", 0) == 0 && storedStream->ends_with("/index.m3u8"));
    CHECK(storedFile && std::filesystem::exists(std::filesystem::path(std::u8string(storedFile->begin(), storedFile->end()))));
    for (const std::optional<std::string>& source : {storedStream, storedFile}) {
        if (!source) continue;
        auto heard = std::make_shared<SessionHeard>();
        auto until = [&](const std::function<bool()>& done, double seconds) {
            return wait([&] {
                std::lock_guard l(heard->lock);
                return done();
            }, seconds);
        };
        std::unique_ptr<detail::PlaybackSession> session = engine.open(*source, heard, {});
        CHECK(until([&] { return (heard->info && heard->frames > 0) || heard->error; }, 10));
        if (heard->error) std::printf("  %s: %s\n", source->c_str(), heard->error->second.c_str());
        std::vector<uint8_t> rgba;
        int w = 0, h = 0;
        CHECK(until([&] { return session->lastFrame(rgba, w, h) && rgba.size() >= 4 && rgba[0] > 200 && rgba[1] < 60 && rgba[2] < 60; }, 3));
        session->play();
        CHECK(until([&] { return heard->ends > 0; }, 6));
        CHECK(!heard->error);
        session->release();
    }
    MediaDownloads::remove(streamUri);
    MediaDownloads::remove(fileUri);
    CHECK(MediaDownloads::downloads.value().empty() && !detail::storedMediaUri(fileUri));
    detail::setMediaDownloadsPlatform({});
}
