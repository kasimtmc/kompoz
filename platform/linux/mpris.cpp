// MPRIS (mpris.hpp): the org.mpris.MediaPlayer2 and org.mpris.MediaPlayer2.Player interfaces at
// /org/mpris/MediaPlayer2, their properties read from the session's last state (the position counted
// on while it plays), PropertiesChanged and Seeked sent as it changes, the methods turned into the
// session's commands.

#include "mpris.hpp"

#include "libdbus.hpp"

#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <vector>

namespace kompoz::platform {

namespace {

using namespace dbus;

constexpr const char* kPath = "/org/mpris/MediaPlayer2";
constexpr const char* kRoot = "org.mpris.MediaPlayer2";
constexpr const char* kPlayer = "org.mpris.MediaPlayer2.Player";
constexpr const char* kProperties = "org.freedesktop.DBus.Properties";
constexpr const char* kIntrospectable = "org.freedesktop.DBus.Introspectable";

constexpr const char* kXml = R"xml(<!DOCTYPE node PUBLIC "-//freedesktop//DTD D-BUS Object Introspection 1.0//EN"
"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd">
<node>
<interface name="org.freedesktop.DBus.Introspectable"><method name="Introspect"><arg type="s" name="xml" direction="out"/></method></interface>
<interface name="org.freedesktop.DBus.Properties">
<method name="Get"><arg type="s" name="interface" direction="in"/><arg type="s" name="name" direction="in"/><arg type="v" name="value" direction="out"/></method>
<method name="GetAll"><arg type="s" name="interface" direction="in"/><arg type="a{sv}" name="properties" direction="out"/></method>
<method name="Set"><arg type="s" name="interface" direction="in"/><arg type="s" name="name" direction="in"/><arg type="v" name="value" direction="in"/></method>
<signal name="PropertiesChanged"><arg type="s" name="interface"/><arg type="a{sv}" name="changed"/><arg type="as" name="invalidated"/></signal>
</interface>
<interface name="org.mpris.MediaPlayer2">
<method name="Raise"/><method name="Quit"/>
<property name="CanQuit" type="b" access="read"/><property name="CanRaise" type="b" access="read"/>
<property name="HasTrackList" type="b" access="read"/><property name="Identity" type="s" access="read"/>
<property name="SupportedUriSchemes" type="as" access="read"/><property name="SupportedMimeTypes" type="as" access="read"/>
</interface>
<interface name="org.mpris.MediaPlayer2.Player">
<method name="Next"/><method name="Previous"/><method name="Pause"/><method name="PlayPause"/><method name="Stop"/><method name="Play"/>
<method name="Seek"><arg type="x" name="Offset" direction="in"/></method>
<method name="SetPosition"><arg type="o" name="TrackId" direction="in"/><arg type="x" name="Position" direction="in"/></method>
<method name="OpenUri"><arg type="s" name="Uri" direction="in"/></method>
<signal name="Seeked"><arg type="x" name="Position"/></signal>
<property name="PlaybackStatus" type="s" access="read"/><property name="Rate" type="d" access="read"/>
<property name="Metadata" type="a{sv}" access="read"/><property name="Volume" type="d" access="read"/>
<property name="Position" type="x" access="read"/><property name="MinimumRate" type="d" access="read"/>
<property name="MaximumRate" type="d" access="read"/><property name="CanGoNext" type="b" access="read"/>
<property name="CanGoPrevious" type="b" access="read"/><property name="CanPlay" type="b" access="read"/>
<property name="CanPause" type="b" access="read"/><property name="CanSeek" type="b" access="read"/>
<property name="CanControl" type="b" access="read"/>
</interface>
</node>)xml";

constexpr const char* kRootProperties[] = {"CanQuit", "CanRaise", "HasTrackList", "Identity", "SupportedUriSchemes", "SupportedMimeTypes"};
constexpr const char* kPlayerProperties[] = {"PlaybackStatus", "Rate",    "Metadata",   "Volume", "Position", "MinimumRate", "MaximumRate",
                                             "CanGoNext",      "CanGoPrevious", "CanPlay", "CanPause", "CanSeek",  "CanControl"};

// A bus name's element: letters, digits and _, not starting with a digit.
std::string element(const std::string& name) {
    std::string out;
    for (unsigned char c : name) out += std::isalnum(c) ? char(c) : '_';
    if (out.empty() || std::isdigit(static_cast<unsigned char>(out[0]))) out = "app" + out;
    return out;
}

std::atomic<int>& sessionCount() {
    static std::atomic<int> n{0};
    return n;
}

class MprisSession final : public PlatformMediaSession {
public:
    explicit MprisSession(std::string identity) : identity_(std::move(identity)) {}
    ~MprisSession() override { release(); }

    void start(std::function<void(SessionCommand)> onCommand) override {
        if (thread_.joinable() || released_ || !d_.load()) return;
        {
            std::lock_guard lock(mutex_);
            onCommand_ = std::move(onCommand);
        }
        Error error;
        d_.error_init(&error);
        bus_ = d_.bus_get_private(kSessionBus, &error);
        d_.error_free(&error);
        if (!bus_) return;
        d_.connection_set_exit_on_disconnect(bus_, 0);
        name_ = std::string(kRoot) + "." + element(identity_) + ".instance" + std::to_string(getpid()) + "_" + std::to_string(++sessionCount());
        d_.error_init(&error);
        int owned = d_.bus_request_name(bus_, name_.c_str(), 4, &error);  // (DO_NOT_QUEUE)
        d_.error_free(&error);
        if (owned != 1) return;
        wakeFd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        if (wakeFd_ < 0) return;
        thread_ = std::thread([this] { run(); });
    }

    void update(const SessionState& state) override {
        auto now = std::chrono::steady_clock::now();
        {
            std::lock_guard lock(mutex_);
            // A position where counting on from the last one wouldn't have it: a seek (Seeked).
            int64_t expected = state_.positionMs + (state_.playing ? int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(now - at_).count()) : 0);
            if (hasState_ && std::llabs(state.positionMs - expected) > 1500) seeked_ = true;
            if (!hasState_ || state.title != state_.title || state.durationMs != state_.durationMs || state.artworkUri != state_.artworkUri) ++track_;
            bool shown = hasState_ && state.title == state_.title && state.artist == state_.artist && state.artworkUri == state_.artworkUri &&
                         state.playing == state_.playing && state.durationMs == state_.durationMs && state.hasNext == state_.hasNext &&
                         state.hasPrevious == state_.hasPrevious;
            if (!shown) changed_ = true;
            state_ = state, at_ = now, hasState_ = true;
        }
        wake();
    }

    void release() override {
        if (released_.exchange(true)) return;
        running_ = false;
        wake();
        if (thread_.joinable()) thread_.join();
        if (bus_) {  // (its name goes with the connection)
            d_.connection_close(bus_);
            d_.connection_unref(bus_);
            bus_ = nullptr;
        }
        if (wakeFd_ >= 0) close(wakeFd_), wakeFd_ = -1;
        std::lock_guard lock(mutex_);
        onCommand_ = nullptr;
    }

private:
    void wake() {
        uint64_t one = 1;
        if (wakeFd_ >= 0) [[maybe_unused]] ssize_t n = write(wakeFd_, &one, sizeof one);
    }

    // (under the mutex) The position now: the last one, counted on while it plays.
    int64_t positionUs() const {
        int64_t ms = state_.positionMs;
        if (state_.playing) ms += int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - at_).count());
        if (state_.durationMs > 0) ms = std::min(ms, state_.durationMs);
        return ms * 1000;
    }
    std::string trackId() const { return "/org/kompoz/track/" + std::to_string(track_); }
    bool hasMedia() const { return hasState_ && (state_.title || state_.durationMs > 0); }

    // (under the mutex) A property's value, as a variant.
    void value(Writer& w, std::string_view name) {
        auto boolean = [&](bool b) { w.open(kTypeVariant, "b", [&](Writer& v) { v.boolean(b); }); };
        auto dbl = [&](double x) { w.open(kTypeVariant, "d", [&](Writer& v) { v.dbl(x); }); };
        auto strings = [&] { w.open(kTypeVariant, "as", [](Writer& v) { v.open(kTypeArray, "s", [](Writer&) {}); }); };
        if (name == "CanQuit" || name == "CanRaise" || name == "HasTrackList") return boolean(false);
        if (name == "Identity") return w.open(kTypeVariant, "s", [&](Writer& v) { v.str(identity_); });
        if (name == "SupportedUriSchemes" || name == "SupportedMimeTypes") return strings();
        if (name == "PlaybackStatus")
            return w.open(kTypeVariant, "s", [&](Writer& v) { v.str(!hasMedia() ? "Stopped" : state_.playing ? "Playing" : "Paused"); });
        if (name == "Rate" || name == "Volume" || name == "MinimumRate" || name == "MaximumRate") return dbl(1.0);
        if (name == "Position") return w.open(kTypeVariant, "x", [&](Writer& v) { v.i64(positionUs()); });
        if (name == "CanGoNext") return boolean(state_.hasNext);
        if (name == "CanGoPrevious") return boolean(state_.hasPrevious);
        if (name == "CanPlay" || name == "CanPause") return boolean(hasMedia());
        if (name == "CanSeek") return boolean(state_.durationMs > 0);
        if (name == "CanControl") return boolean(true);
        // Metadata: the track's id, its length, title, artist and picture.
        w.open(kTypeVariant, "a{sv}", [&](Writer& v) {
            v.open(kTypeArray, "{sv}", [&](Writer& a) {
                auto entry = [&](const char* key, const char* signature, const std::function<void(Writer&)>& fill) {
                    a.open(kTypeDictEntry, nullptr, [&](Writer& e) {
                        e.str(key);
                        e.open(kTypeVariant, signature, fill);
                    });
                };
                if (!hasMedia()) return entry("mpris:trackid", "o", [](Writer& x) { x.path("/org/mpris/MediaPlayer2/TrackList/NoTrack"); });
                entry("mpris:trackid", "o", [&](Writer& x) { x.path(trackId()); });
                if (state_.durationMs > 0) entry("mpris:length", "x", [&](Writer& x) { x.i64(state_.durationMs * 1000); });
                if (state_.title) entry("xesam:title", "s", [&](Writer& x) { x.str(*state_.title); });
                if (state_.artist) entry("xesam:artist", "as", [&](Writer& x) { x.open(kTypeArray, "s", [&](Writer& s) { s.str(*state_.artist); }); });
                if (state_.artworkUri) entry("mpris:artUrl", "s", [&](Writer& x) { x.str(*state_.artworkUri); });
            });
        });
    }

    void reply(Message* call, const std::function<void(Writer&)>& fill = {}) {
        if (d_.message_get_no_reply(call)) return;
        Message* r = d_.message_new_method_return(call);
        if (!r) return;
        if (fill) {
            Writer w(d_, r);
            fill(w);
        }
        d_.connection_send(bus_, r, nullptr);
        d_.message_unref(r);
    }
    void fail(Message* call, const char* name, const char* message) {
        Message* r = d_.message_new_error(call, name, message);
        if (!r) return;
        d_.connection_send(bus_, r, nullptr);
        d_.message_unref(r);
    }

    void handle(Message* m) {
        std::string_view path = d_.message_get_path(m) ? d_.message_get_path(m) : "";
        std::string_view interface = d_.message_get_interface(m) ? d_.message_get_interface(m) : "";
        std::string_view member = d_.message_get_member(m) ? d_.message_get_member(m) : "";
        if (path != kPath) return fail(m, "org.freedesktop.DBus.Error.UnknownObject", "no such object");
        if (interface == kIntrospectable && member == "Introspect") return reply(m, [](Writer& w) { w.str(kXml); });
        std::optional<SessionCommand> command;
        {
            std::lock_guard lock(mutex_);
            if (interface == kProperties) {
                Reader r(d_, m);
                std::string of = r.str(), name = member == "GetAll" ? "" : r.str();
                auto known = [&](std::string_view p) {
                    if (of == kRoot) return std::find(std::begin(kRootProperties), std::end(kRootProperties), p) != std::end(kRootProperties);
                    if (of == kPlayer) return std::find(std::begin(kPlayerProperties), std::end(kPlayerProperties), p) != std::end(kPlayerProperties);
                    return false;
                };
                if (member == "Get") {
                    if (!known(name)) return fail(m, "org.freedesktop.DBus.Error.UnknownProperty", "no such property");
                    return reply(m, [&](Writer& w) { value(w, name); });
                }
                if (member == "GetAll")
                    return reply(m, [&](Writer& w) {
                        w.open(kTypeArray, "{sv}", [&](Writer& a) {
                            auto each = [&](const auto& names) {
                                for (const char* p : names)
                                    a.open(kTypeDictEntry, nullptr, [&](Writer& e) {
                                        e.str(p);
                                        value(e, p);
                                    });
                            };
                            if (of == kRoot) each(kRootProperties);
                            if (of == kPlayer) each(kPlayerProperties);
                        });
                    });
                if (member == "Set") return fail(m, "org.freedesktop.DBus.Error.PropertyReadOnly", "read only");
                return fail(m, "org.freedesktop.DBus.Error.UnknownMethod", "no such method");
            }
            if (interface == kRoot && (member == "Raise" || member == "Quit")) return reply(m);
            if (interface != kPlayer) return fail(m, "org.freedesktop.DBus.Error.UnknownMethod", "no such method");
            if (member == "Play") command = SessionCommand::Play{};
            else if (member == "Pause") command = SessionCommand::Pause{};
            else if (member == "PlayPause") command = SessionCommand::Toggle{};
            else if (member == "Stop") command = SessionCommand::Stop{};
            else if (member == "Next") command = SessionCommand::Next{};
            else if (member == "Previous") command = SessionCommand::Previous{};
            else if (member == "Seek") {
                Reader r(d_, m);
                int64_t offset = r.i64();
                if (r.ok) command = SessionCommand::SeekBy{offset / 1000};
            } else if (member == "SetPosition") {
                Reader r(d_, m);
                std::string track = r.path();
                int64_t at = r.i64();
                // (another track's, or past the end: ignored, as the spec says)
                if (r.ok && track == trackId() && at >= 0 && (state_.durationMs <= 0 || at <= state_.durationMs * 1000))
                    command = SessionCommand::SeekTo{at / 1000};
            } else if (member != "OpenUri") {
                return fail(m, "org.freedesktop.DBus.Error.UnknownMethod", "no such method");
            }
        }
        reply(m);
        std::function<void(SessionCommand)> send;
        {
            std::lock_guard lock(mutex_);
            send = onCommand_;
        }
        if (command && send) send(*command);
    }

    // What changed sent: PropertiesChanged with the player's properties (not Position: the spec's
    // clients count it on), Seeked where the position jumped.
    void publish() {
        std::lock_guard lock(mutex_);
        if (changed_) {
            changed_ = false;
            if (Message* s = d_.message_new_signal(kPath, kProperties, "PropertiesChanged")) {
                Writer w(d_, s);
                w.str(kPlayer);
                w.open(kTypeArray, "{sv}", [&](Writer& a) {
                    for (const char* p : kPlayerProperties) {
                        if (std::string_view(p) == "Position") continue;
                        a.open(kTypeDictEntry, nullptr, [&](Writer& e) {
                            e.str(p);
                            value(e, p);
                        });
                    }
                });
                w.open(kTypeArray, "s", [](Writer&) {});
                d_.connection_send(bus_, s, nullptr);
                d_.message_unref(s);
            }
        }
        if (seeked_) {
            seeked_ = false;
            if (Message* s = d_.message_new_signal(kPath, kPlayer, "Seeked")) {
                Writer(d_, s).i64(positionUs());
                d_.connection_send(bus_, s, nullptr);
                d_.message_unref(s);
            }
        }
    }

    void run() {
        while (running_.load()) {
            publish();
            if (!d_.connection_read_write(bus_, 0)) break;  // the bus went away
            while (Message* m = d_.connection_pop_message(bus_)) {
                if (d_.message_get_type(m) == kMessageMethodCall) handle(m);
                d_.message_unref(m);
            }
            d_.connection_flush(bus_);
            int fd = -1;
            d_.connection_get_unix_fd(bus_, &fd);
            pollfd fds[2] = {{fd, POLLIN, 0}, {wakeFd_, POLLIN, 0}};
            poll(fds, 2, -1);
            uint64_t count;
            if (fds[1].revents & POLLIN) [[maybe_unused]] ssize_t n = read(wakeFd_, &count, sizeof count);
        }
    }

    std::string identity_, name_;
    Lib d_;
    Connection* bus_ = nullptr;
    int wakeFd_ = -1;
    std::thread thread_;
    std::atomic<bool> running_{true}, released_{false};
    std::mutex mutex_;  // what follows: the bus's thread's and the UI thread's
    std::function<void(SessionCommand)> onCommand_;
    SessionState state_;
    bool hasState_ = false, changed_ = false, seeked_ = false;
    uint64_t track_ = 0;
    std::chrono::steady_clock::time_point at_ = std::chrono::steady_clock::now();
};

} // namespace

std::shared_ptr<PlatformMediaSession> mprisSession(const std::string& identity) { return std::make_shared<MprisSession>(identity); }

} // namespace kompoz::platform
