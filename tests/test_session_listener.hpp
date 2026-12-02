#pragma once

// A media session's listener for the platform tests (Linux, Windows, macOS): what the session says,
// from its threads, kept for the test to wait for.

#include <kompoz/media_playback.hpp>

#include <chrono>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// What a session says, from its threads, kept for the test to wait for.
struct SessionHeard final : kompoz::detail::SessionListener {
    std::mutex lock;
    std::optional<kompoz::detail::MediaInfo> info;
    std::optional<std::pair<kompoz::detail::SessionErrorKind, std::string>> error;
    int frames = 0, seeks = 0, ends = 0, loops = 0;
    int64_t landed = -1;
    std::vector<kompoz::MediaTrack> tracks;
    std::vector<std::string> cues;
    void onReady(kompoz::detail::MediaInfo i) override { std::lock_guard l(lock); info = i; }
    void onBuffering(bool) override {}
    void onSeekCompleted(int64_t at) override { std::lock_guard l(lock); ++seeks, landed = at; }
    void onEnded() override { std::lock_guard l(lock); ++ends; }
    void onItemTransition(kompoz::detail::MediaInfo) override {}
    void onTracks(std::vector<kompoz::MediaTrack> t) override { std::lock_guard l(lock); tracks = std::move(t); }
    void onCues(std::vector<std::string> c) override { std::lock_guard l(lock); cues = std::move(c); }
    void onTimedMetadata(kompoz::TimedMetadata) override {}
    void onLooped() override { std::lock_guard l(lock); ++loops; }
    void onPausedByEngine() override {}
    void onVideoSize(int, int) override {}
    void onError(kompoz::detail::SessionErrorKind k, std::string m) override { std::lock_guard l(lock); error = std::make_pair(k, m); }
    void onFrame() override { std::lock_guard l(lock); ++frames; }
    bool until(const std::function<bool()>& done, double seconds) {
        auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        while (std::chrono::steady_clock::now() < end) {
            {
                std::lock_guard l(lock);
                if (done()) return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        std::lock_guard l(lock);
        return done();
    }
};
