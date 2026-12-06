// The system's media controls (media_session.hpp): a binding follows its player through the
// snapshots' apply notifications (the hosts send them every frame) and shows what changed; the
// platform's commands come back on the UI thread.

#include <kompoz/media_session.hpp>

#include <kompoz/snapshot.hpp>

#include <algorithm>
#include <atomic>
#include <mutex>

namespace kompoz {

namespace {

// Where there is no session of the system's: nothing shown, nothing sent.
class SilentSession final : public PlatformMediaSession {
public:
    void update(const SessionState&) override {}
    void start(std::function<void(SessionCommand)>) override {}
    void release() override {}
};

std::mutex& factoryMutex() {
    static std::mutex m;
    return m;
}
std::function<std::shared_ptr<PlatformMediaSession>()>& factory() {
    static std::function<std::shared_ptr<PlatformMediaSession>()> f;
    return f;
}

} // namespace

std::shared_ptr<PlatformMediaSession> platformMediaSession() {
    std::function<std::shared_ptr<PlatformMediaSession>()> make;
    {
        std::lock_guard lock(factoryMutex());
        make = factory();
    }
    if (std::shared_ptr<PlatformMediaSession> session = make ? make() : nullptr) return session;
    return std::make_shared<SilentSession>();
}

namespace detail {

void setPlatformMediaSessionFactory(std::function<std::shared_ptr<PlatformMediaSession>()> f) {
    std::lock_guard lock(factoryMutex());
    factory() = std::move(f);
}

SessionState sessionStateOf(const MediaPlaybackState& playback) {
    SessionState s;
    std::vector<MediaItem> items = playback.playlist();
    int index = playback.currentIndex();
    const MediaItem* item = index >= 0 && size_t(index) < items.size() ? &items[size_t(index)] : nullptr;
    if (item && item->title) {
        s.title = item->title;
    } else if (std::optional<std::string> title = playback.metadata().title()) {
        s.title = title;
    } else if (item) {
        std::string name = item->uri.substr(item->uri.rfind('/') == std::string::npos ? 0 : item->uri.rfind('/') + 1);
        s.title = name.substr(0, name.find('?'));
    }
    if (item) s.artist = item->artist, s.artworkUri = item->artworkUri;
    s.playing = playback.isPlaying();
    s.positionMs = playback.positionMs() / 1000 * 1000;
    s.durationMs = playback.durationMs();
    s.hasNext = playback.hasNext();
    s.hasPrevious = index > 0;
    return s;
}

struct MediaSessionBindingData : std::enable_shared_from_this<MediaSessionBindingData> {
    MediaPlaybackState playback;
    std::shared_ptr<PlatformMediaSession> session;
    Snapshot::ObserverHandle observer;
    std::optional<SessionState> shown;
    bool closed = false;
    std::atomic<bool> pending{false};  // a look on the UI thread asked for

    MediaSessionBindingData(MediaPlaybackState p, std::shared_ptr<PlatformMediaSession> s) : playback(std::move(p)), session(std::move(s)) {}

    // (UI thread) What it shows now, if it changed.
    void show() {
        if (closed) return;
        SessionState now = sessionStateOf(playback);
        if (shown && *shown == now) return;
        shown = now;
        session->update(now);
    }

    void handle(const SessionCommand& command) {
        if (closed) return;
        const MediaPlaybackState& p = playback;
        std::visit(
            [&](const auto& c) {
                using C = std::decay_t<decltype(c)>;
                if constexpr (std::is_same_v<C, SessionCommand::Play>) p.play();
                else if constexpr (std::is_same_v<C, SessionCommand::Pause>) p.pause();
                else if constexpr (std::is_same_v<C, SessionCommand::Toggle>) p.isPlaying() ? p.pause() : p.play();
                else if constexpr (std::is_same_v<C, SessionCommand::Stop>) p.stop();
                else if constexpr (std::is_same_v<C, SessionCommand::Next>) p.next();
                else if constexpr (std::is_same_v<C, SessionCommand::Previous>) p.previous();
                else if constexpr (std::is_same_v<C, SessionCommand::SeekTo>) p.seekToMillis(c.positionMs);
                else p.seekToMillis(std::max<int64_t>(0, p.positionMs() + c.offsetMs));
            },
            command.kompoz_value);
        show();
    }
};

} // namespace detail

MediaSessionBinding::MediaSessionBinding(MediaPlaybackState playback, std::shared_ptr<PlatformMediaSession> session)
    : data_(std::make_shared<detail::MediaSessionBindingData>(std::move(playback), session ? std::move(session) : platformMediaSession())) {
    std::weak_ptr<detail::MediaSessionBindingData> weak = data_;
    data_->session->start([weak](SessionCommand command) {
        runOnUiThread([weak, command] {
            if (auto d = weak.lock()) d->handle(command);
        });
    });
    // (its states' writes applied, on whichever thread applied them: a look on the UI thread, one at a time)
    data_->observer = Snapshot::registerApplyObserver([weak](const std::vector<const void*>&) {
        auto d = weak.lock();
        if (!d || d->pending.exchange(true)) return;
        runOnUiThread([weak] {
            if (auto d = weak.lock()) {
                d->pending = false;
                d->show();
            }
        });
    });
    data_->show();
}

void MediaSessionBinding::close() const {
    if (data_->closed) return;
    data_->closed = true;
    data_->observer.dispose();
    data_->session->release();
}

namespace detail {

void MediaSessionEffect(const MediaPlaybackState& playback, CallSite site) {
    KompozableScope scope(site);
    DisposableEffect(playback, [playback]() -> std::function<void()> {
        MediaSessionBinding binding(playback);
        return [binding] { binding.close(); };
    });
}

} // namespace detail

} // namespace kompoz
