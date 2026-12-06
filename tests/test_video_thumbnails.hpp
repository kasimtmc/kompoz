#pragma once

// loadVideoThumbnail's frames on a desktop (Linux, Windows, macOS platform tests; included after the
// test's CHECK): tests/data/frames.mp4 (80x60, 12 fps, 3 s; frame n a gray of 8 + 7n, a key frame a
// second) from its file and over HTTP with request headers: the frame containing each time, between
// key frames too; the last one past the end; none for a file that isn't there.

#include "test_http_server.hpp"

#include <kompoz/videoplayer.hpp>

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>

static void thumbnailsAreTheFramesAtTheirTimes(const std::function<bool(const std::function<bool()>& done, double seconds)>& wait) {
    using namespace kompoz;
    std::printf("  thumbnails\n");
    detail::VideoFrameGrabber grab = detail::videoFrameGrabber();
    CHECK(grab != nullptr);
    if (!grab) return;
    auto frameOf = [&](const std::string& uri, int64_t positionMs, const std::map<std::string, std::string>& headers) {
        auto got = std::make_shared<std::optional<std::optional<detail::VideoFrame>>>();
        auto lock = std::make_shared<std::mutex>();
        grab(uri, positionMs, 320, headers, [got, lock](std::optional<detail::VideoFrame> f) {
            std::lock_guard l(*lock);
            *got = std::move(f);
        });
        wait([&] {
            std::lock_guard l(*lock);
            return got->has_value();
        }, 15);
        std::lock_guard l(*lock);
        return got->value_or(std::nullopt);
    };
    // The frame's number from its middle's gray.
    auto numberOf = [](const detail::VideoFrame& f) {
        int gray = f.rgba[(size_t(f.height / 2) * size_t(f.width) + size_t(f.width / 2)) * 4];
        return int(std::lround((gray - 8) / 7.0));
    };
    std::ifstream in(KOMPOZ_TEST_DATA "frames.mp4", std::ios::binary);
    TestHttpServer server(std::string(std::istreambuf_iterator<char>(in), {}));
    for (const std::string& uri : {std::string(KOMPOZ_TEST_DATA "frames.mp4"), server.url("/frames.mp4")}) {
        bool http = uri.rfind("http", 0) == 0;
        for (int64_t at : {0, 500, 1040, 1500, 2083, 2500, 2950, 9000}) {
            auto t0 = std::chrono::steady_clock::now();
            std::optional<detail::VideoFrame> f = frameOf(uri, at, http ? std::map<std::string, std::string>{{"X-Kompoz", "3"}} : std::map<std::string, std::string>{});
            int ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
            int expected = std::min<int>(35, int(at * 12 / 1000));
            if (f) std::printf("  %s at %lld ms: %dx%d, frame %d (%d expected), %d ms\n", http ? "over HTTP" : "a file", (long long)at, f->width, f->height, numberOf(*f), expected, ms);
            CHECK(f && f->width == 80 && f->height == 60 && f->rgba.size() == 80u * 60 * 4 && numberOf(*f) == expected);
        }
    }
    CHECK(server.header("x-kompoz") == "3");
    CHECK(!frameOf(KOMPOZ_TEST_DATA "missing.mp4", 0, {}));
}
