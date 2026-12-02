// The video player's engine on Linux (videoplayer.hpp): GStreamer's playbin, as ComposeMediaPlayer
// plays on Linux. Its pictures come out of an appsink as RGBA frames (scaled down to the surface's
// size: VideoEngine::setOutputSize), its sound goes through scaletempo (the pitch kept at other
// speeds) to the system's sound server. No GLib main loop: the bus's messages are queued as they
// are posted (on whichever thread posts them), a thread of the engine's takes them and tells the
// UI thread what happened (VideoEngine::Events, through `post`); controls are GStreamer's calls
// made on the UI thread.

#include "../common/system.hpp"

#include <kompoz/videoplayer.hpp>

#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/video/video.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

namespace kompoz::platform {

namespace {

using kompoz::detail::VideoEngine;

// What the bus thread and the streaming threads share with the engine: the latest frame, the
// events (told on the UI thread while the engine is there: `alive`).
struct Shared {
    VideoEngine::Events events;
    std::function<void(std::function<void()>)> post;
    std::mutex frameLock;
    std::vector<uint8_t> frame;  // RGBA, width * 4 a row
    int frameWidth = 0, frameHeight = 0;
    std::atomic<bool> framePosted{false}, tickPosted{false};
    std::atomic<bool> alive{true};
    // What the pipeline is doing, for the bus thread's messages: opening (its first preroll),
    // seeking (a seek's preroll), playing (as the app asked), a network's buffering.
    std::atomic<bool> opening{false}, seeking{false}, wantPlaying{false}, buffering{false};
    std::atomic<bool> failed{false};  // an error told since it was opened (what follows from it isn't)
    // The last seek's number, and that of the last flush the sinks were sent (a seek's flush has its
    // seek's): a preroll done after the seek's flush is the seek's, one before it a pause's.
    std::atomic<guint32> seekSeqnum{GST_SEQNUM_INVALID}, flushSeqnum{GST_SEQNUM_INVALID};
    // The bus's messages as they are posted, for the bus thread (through a lock of ours: what
    // GStreamer's own queue syncs with, ThreadSanitizer doesn't see); whether the last seek's
    // flush had come when each was posted.
    struct Posted {
        GstMessage* message;
        bool sought;
    };
    std::mutex busLock;
    std::condition_variable busWake;
    std::deque<Posted> messages;
    bool busRunning = true;
    // Held by the bus thread while it handles messages, and by open() while it opens: what was
    // posted before it isn't taken for the new media's.
    std::mutex handling;
    std::string uri;  // what was opened (its scheme says whether a failure is the network's; `handling`'s)

    ~Shared() {
        for (Posted& p : messages) gst_message_unref(p.message);
    }

    // A call on the UI thread, while the engine is there.
    void tell(std::function<void(Shared&)> f, std::shared_ptr<Shared> self) {
        std::weak_ptr<Shared> weak = self;
        post([weak, f = std::move(f)] {
            auto s = weak.lock();
            if (s && s->alive) f(*s);
        });
    }
};

// The appsink's frames: copied (row by row: GStreamer's rows may be padded) and the UI thread told
// once (until it reads one, the next frames just take this one's place). A preroll's too: the
// frame a paused pipeline shows (opened, sought).
void take(std::shared_ptr<Shared> s, GstSample* sample);
GstFlowReturn onSample(GstAppSink* sink, gpointer data) {
    if (GstSample* sample = gst_app_sink_pull_sample(sink)) take(*static_cast<std::shared_ptr<Shared>*>(data), sample);
    return GST_FLOW_OK;
}
// The bus's sync handler, on the thread that posts: the message queued for the bus thread.
GstBusSyncReply onMessage(GstBus*, GstMessage* m, gpointer data) {
    Shared& s = **static_cast<std::shared_ptr<Shared>*>(data);
    guint32 seek = s.seekSeqnum;
    bool sought = seek != GST_SEQNUM_INVALID && s.flushSeqnum == seek;
    {
        std::lock_guard lock(s.busLock);
        s.messages.push_back({m, sought});  // (dropped from the bus: the message ours to unref)
    }
    s.busWake.notify_one();
    return GST_BUS_DROP;
}
// A flush a sink was sent (on the thread that seeks): its number.
GstPadProbeReturn onFlush(GstPad*, GstPadProbeInfo* info, gpointer data) {
    GstEvent* event = GST_PAD_PROBE_INFO_EVENT(info);
    if (GST_EVENT_TYPE(event) == GST_EVENT_FLUSH_STOP) static_cast<Shared*>(data)->flushSeqnum = gst_event_get_seqnum(event);
    return GST_PAD_PROBE_OK;
}
GstFlowReturn onPreroll(GstAppSink* sink, gpointer data) {
    if (GstSample* sample = gst_app_sink_pull_preroll(sink)) take(*static_cast<std::shared_ptr<Shared>*>(data), sample);
    return GST_FLOW_OK;
}
void take(std::shared_ptr<Shared> s, GstSample* sample) {
    GstVideoInfo info;
    GstCaps* caps = gst_sample_get_caps(sample);
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    GstVideoFrame frame;
    if (caps && buffer && gst_video_info_from_caps(&info, caps) && gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ)) {
        int w = GST_VIDEO_FRAME_WIDTH(&frame), h = GST_VIDEO_FRAME_HEIGHT(&frame);
        int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
        const auto* pixels = static_cast<const uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0));
        {
            std::lock_guard lock(s->frameLock);
            s->frame.resize(size_t(w) * size_t(h) * 4);
            for (int y = 0; y < h; ++y) std::memcpy(s->frame.data() + size_t(y) * size_t(w) * 4, pixels + size_t(y) * size_t(stride), size_t(w) * 4);
            s->frameWidth = w, s->frameHeight = h;
        }
        gst_video_frame_unmap(&frame);
        if (!s->framePosted.exchange(true))
            s->tell(
                [](Shared& s) {
                    s.framePosted = false;
                    if (s.events.frame) s.events.frame();
                },
                s);
    }
    gst_sample_unref(sample);
}

bool isNetwork(const std::string& uri) {
    return uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0 || uri.rfind("rtsp://", 0) == 0 || uri.rfind("rtmp://", 0) == 0;
}

// GStreamer's error as the player's kind of error.
VideoPlayerError errorOf(const GError* e, const std::string& uri) {
    std::string message = e && e->message ? e->message : "playback failed";
    if (!e) return VideoPlayerError::UnknownError{message};
    if (e->domain == GST_STREAM_ERROR) {
        switch (e->code) {
        case GST_STREAM_ERROR_CODEC_NOT_FOUND:
        case GST_STREAM_ERROR_DECODE:
        case GST_STREAM_ERROR_TYPE_NOT_FOUND:
        case GST_STREAM_ERROR_WRONG_TYPE:
        case GST_STREAM_ERROR_FORMAT:
        case GST_STREAM_ERROR_DEMUX: return VideoPlayerError::CodecError{message};
        default: return VideoPlayerError::UnknownError{message};
        }
    }
    if (e->domain == GST_CORE_ERROR && e->code == GST_CORE_ERROR_MISSING_PLUGIN) return VideoPlayerError::CodecError{message};
    if (e->domain == GST_RESOURCE_ERROR)
        return isNetwork(uri) ? VideoPlayerError(VideoPlayerError::NetworkError{message}) : VideoPlayerError(VideoPlayerError::SourceError{message});
    return VideoPlayerError::UnknownError{message};
}

class GstEngine final : public VideoEngine {
public:
    GstEngine(Events events, std::function<void(std::function<void()>)> post) : shared_(std::make_shared<Shared>()) {
        shared_->events = std::move(events);
        shared_->post = std::move(post);
        playbin_ = gst_element_factory_make("playbin", nullptr);
        sink_ = gst_element_factory_make("appsink", nullptr);
        if (!playbin_ || !sink_) {
            platform::log("kompoz: video: GStreamer's playbin or appsink is missing (gst-plugins-base)");
            return;
        }
        gst_object_ref_sink(playbin_);
        gst_object_ref_sink(sink_);
        setCaps(0, 0);
        gst_app_sink_set_drop(GST_APP_SINK(sink_), TRUE);  // (a slow UI thread skips frames, not the sound)
        gst_app_sink_set_max_buffers(GST_APP_SINK(sink_), 2);
        holder_ = new std::shared_ptr<Shared>(shared_);
        GstAppSinkCallbacks callbacks{};
        callbacks.new_sample = onSample;
        callbacks.new_preroll = onPreroll;
        gst_app_sink_set_callbacks(GST_APP_SINK(sink_), &callbacks, holder_, [](gpointer h) { delete static_cast<std::shared_ptr<Shared>*>(h); });
        // (a queue before it: the frames' copying doesn't hold the decoder up)
        GstElement* queue = gst_element_factory_make("queue", nullptr);
        if (queue) {
            g_object_set(queue, "max-size-buffers", guint(3), "max-size-bytes", guint(0), "max-size-time", guint64(0), nullptr);
            GstElement* bin = gst_bin_new("kompoz-video");
            gst_bin_add_many(GST_BIN(bin), queue, sink_, nullptr);
            gst_element_link(queue, sink_);
            GstPad* pad = gst_element_get_static_pad(queue, "sink");
            gst_element_add_pad(bin, gst_ghost_pad_new("sink", pad));
            gst_object_unref(pad);
            g_object_set(playbin_, "video-sink", bin, nullptr);
        } else {
            g_object_set(playbin_, "video-sink", sink_, nullptr);
        }
        // The sound at other speeds keeps its pitch (scaletempo), then the system's output (both
        // gst-plugins-good's). Without autoaudiosink, playbin's own choice of an output hangs a
        // pipeline where there is none (its state changes wait on each other): the sound dropped in
        // time instead (a fakesink that syncs), the picture played at its speed.
        GstElement* out = gst_element_factory_make("autoaudiosink", nullptr);
        if (!out) {
            platform::log("kompoz: video: no sound (GStreamer's autoaudiosink is missing: gst-plugins-good)");
            out = gst_element_factory_make("fakesink", nullptr);
            if (out) g_object_set(out, "sync", TRUE, nullptr);
        }
        GstElement* tempo = gst_element_factory_make("scaletempo", nullptr);
        GstElement* audioOut = out;
        if (out) {
            audio_ = gst_bin_new("kompoz-audio");
            gst_bin_add(GST_BIN(audio_), out);
            GstElement* first = out;
            if (tempo) {
                gst_bin_add(GST_BIN(audio_), tempo);
                gst_element_link(tempo, out);
                first = tempo;
            }
            GstPad* pad = gst_element_get_static_pad(first, "sink");
            gst_element_add_pad(audio_, gst_ghost_pad_new("sink", pad));
            gst_object_unref(pad);
            gst_object_ref(audio_);
            g_object_set(playbin_, "audio-sink", audio_, nullptr);
        } else if (tempo) {
            gst_object_unref(tempo);
        }
        // (the flushes the sinks are sent: the picture's, the sound's)
        for (GstElement* e : {sink_, audioOut}) {
            if (GstPad* pad = e ? gst_element_get_static_pad(e, "sink") : nullptr) {
                gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_EVENT_FLUSH, onFlush, shared_.get(), nullptr);
                gst_object_unref(pad);
            }
        }
        GstBus* bus = gst_element_get_bus(playbin_);
        gst_bus_set_sync_handler(bus, onMessage, new std::shared_ptr<Shared>(shared_),
                                 [](gpointer h) { delete static_cast<std::shared_ptr<Shared>*>(h); });
        gst_object_unref(bus);
        bus_ = std::thread([s = shared_, this] { watch(s); });
    }

    ~GstEngine() override {
        shared_->alive = false;
        if (playbin_) gst_element_set_state(playbin_, GST_STATE_NULL);  // (the streaming threads stopped)
        {
            std::lock_guard lock(shared_->busLock);
            shared_->busRunning = false;
        }
        shared_->busWake.notify_one();
        if (bus_.joinable()) bus_.join();
        // (what is left queued holds its sources, the pipeline among them, which holds the bus and
        // with it the handler's Shared that holds the queue: let go, or none of it is freed)
        if (playbin_) {
            GstBus* bus = gst_element_get_bus(playbin_);
            gst_bus_set_sync_handler(bus, nullptr, nullptr, nullptr);
            gst_object_unref(bus);
        }
        {
            std::lock_guard lock(shared_->busLock);
            for (Shared::Posted& p : shared_->messages) gst_message_unref(p.message);
            shared_->messages.clear();
        }
        if (playbin_) gst_object_unref(playbin_);
        if (sink_) gst_object_unref(sink_);
        if (audio_) gst_object_unref(audio_);
    }

    void open(const std::string& uri) override {
        if (!playbin_) return fail(VideoPlayerError::UnknownError{"GStreamer's playbin is missing"});
        std::lock_guard handling(shared_->handling);  // (the bus thread between messages)
        stop();
        std::string resolved = uri;
        if (!gst_uri_is_valid(uri.c_str())) {  // (a path: a file:// URI)
            GError* e = nullptr;
            gchar* made = gst_filename_to_uri(uri.c_str(), &e);
            if (!made) {
                VideoPlayerError error = VideoPlayerError::SourceError{e ? e->message : "not a path: " + uri};
                if (e) g_error_free(e);
                return fail(error);
            }
            resolved = made;
            g_free(made);
        }
        shared_->uri = resolved;
        shared_->opening = true;
        g_object_set(playbin_, "uri", resolved.c_str(), nullptr);
        g_object_set(playbin_, "volume", gdouble(volume_), nullptr);
        // (failing, the bus has the error that says why: told as it comes)
        if (gst_element_set_state(playbin_, GST_STATE_PAUSED) == GST_STATE_CHANGE_FAILURE) shared_->opening = false;
    }
    void openAsset(const std::string& fileName) override { open(programDirectory() + fileName); }

    void play() override {
        if (!playbin_) return;
        shared_->wantPlaying = true;
        if (!shared_->buffering) gst_element_set_state(playbin_, GST_STATE_PLAYING);
    }
    void pause() override {
        if (!playbin_) return;
        shared_->wantPlaying = false;
        gst_element_set_state(playbin_, GST_STATE_PAUSED);
    }
    void close() override {
        if (!playbin_) return;
        std::lock_guard handling(shared_->handling);
        stop();
    }
    void seek(double seconds) override {
        if (!playbin_) return;
        shared_->seeking = true;
        if (!seekAt(gint64(seconds * GST_SECOND))) {
            shared_->seeking = false;
            shared_->tell([](Shared& s) { if (s.events.seeked) s.events.seeked(); }, shared_);
        }
    }
    void setVolume(float volume) override {
        volume_ = volume;
        if (playbin_) g_object_set(playbin_, "volume", gdouble(volume), nullptr);
    }
    // (a seek where it is, at the new rate)
    void setRate(float rate) override {
        if (rate == rate_) return;
        rate_ = rate;
        gint64 at = 0;
        if (playbin_ && gst_element_query_position(playbin_, GST_FORMAT_TIME, &at)) seekAt(at);
    }
    double position() override {
        gint64 at = 0;
        return playbin_ && gst_element_query_position(playbin_, GST_FORMAT_TIME, &at) && at >= 0 ? double(at) / GST_SECOND : 0;
    }
    // Scaled down to it by playbin's converter (the caps the appsink takes), the picture's pixels
    // square; told upstream, which takes them up with the next frame.
    void setOutputSize(int width, int height) override {
        if (!sink_ || (width == outW_ && height == outH_)) return;
        setCaps(width, height);
        GstPad* pad = gst_element_get_static_pad(sink_, "sink");
        gst_pad_push_event(pad, gst_event_new_reconfigure());
        gst_object_unref(pad);
    }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        std::lock_guard lock(shared_->frameLock);
        if (shared_->frame.empty()) return false;
        rgba = shared_->frame;
        width = shared_->frameWidth, height = shared_->frameHeight;
        return true;
    }

private:
    void setCaps(int width, int height) {
        outW_ = width, outH_ = height;
        GstCaps* caps = width > 0 && height > 0
                            ? gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "RGBA", "width", G_TYPE_INT, width, "height",
                                                  G_TYPE_INT, height, "pixel-aspect-ratio", GST_TYPE_FRACTION, 1, 1, nullptr)
                            : gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "RGBA", "pixel-aspect-ratio", GST_TYPE_FRACTION, 1,
                                                  1, nullptr);
        gst_app_sink_set_caps(GST_APP_SINK(sink_), caps);
        gst_caps_unref(caps);
    }
    bool seekAt(gint64 at) {
        GstEvent* seek = gst_event_new_seek(gdouble(rate_), GST_FORMAT_TIME, GstSeekFlags(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
                                            GST_SEEK_TYPE_SET, at, GST_SEEK_TYPE_NONE, GST_CLOCK_TIME_NONE);
        shared_->seekSeqnum = gst_event_get_seqnum(seek);
        return gst_element_send_event(playbin_, seek);
    }
    // Stopped (its threads gone), with what it posted and what it was doing: what comes next is
    // another media's (or none's). With `handling` held.
    void stop() {
        gst_element_set_state(playbin_, GST_STATE_NULL);
        {
            std::lock_guard lock(shared_->busLock);
            for (Shared::Posted& p : shared_->messages) gst_message_unref(p.message);
            shared_->messages.clear();
        }
        shared_->failed = false;
        shared_->opening = shared_->seeking = shared_->wantPlaying = shared_->buffering = false;
        clearFrame();
    }
    void clearFrame() {
        std::lock_guard lock(shared_->frameLock);
        shared_->frame.clear();
        shared_->frameWidth = shared_->frameHeight = 0;
    }
    void fail(VideoPlayerError error) {
        if (shared_->failed.exchange(true)) return;
        shared_->tell([error](Shared& s) { if (s.events.error) s.events.error(error); }, shared_);
    }

    // What is known of the media now (on the bus thread, as the pipeline says it found more).
    static Info infoOf(GstElement* playbin, GstElement* sink, GstElement* audio, const Info& known) {
        Info info = known;
        gint64 duration = 0;
        if (gst_element_query_duration(playbin, GST_FORMAT_TIME, &duration) && duration > 0) info.duration = double(duration) / GST_SECOND;
        GstPad* pad = gst_element_get_static_pad(sink, "sink");
        if (GstCaps* caps = pad ? gst_pad_get_current_caps(pad) : nullptr) {
            GstStructure* s = gst_caps_get_structure(caps, 0);
            gint w = 0, h = 0, n = 0, d = 1;
            // (the decoded picture's own size, not the scaled one: the stream's caps)
            GstPad* video = nullptr;
            g_signal_emit_by_name(playbin, "get-video-pad", 0, &video);
            GstCaps* source = video ? gst_pad_get_current_caps(video) : nullptr;
            GstStructure* own = source ? gst_caps_get_structure(source, 0) : s;
            if (gst_structure_get_int(own, "width", &w) && gst_structure_get_int(own, "height", &h) && w > 0 && h > 0) {
                gint parN = 1, parD = 1;
                gst_structure_get_fraction(own, "pixel-aspect-ratio", &parN, &parD);
                info.width = parD > 0 ? int(int64_t(w) * parN / parD) : w;  // (square pixels: as it shows)
                info.height = h;
            }
            if (gst_structure_get_fraction(own, "framerate", &n, &d) && d > 0 && n > 0) info.frameRate = float(n) / float(d);
            if (source) gst_caps_unref(source);
            if (video) gst_object_unref(video);
            gst_caps_unref(caps);
        }
        if (pad) gst_object_unref(pad);
        if (audio) {
            GstPad* sound = gst_element_get_static_pad(audio, "sink");
            if (GstCaps* caps = sound ? gst_pad_get_current_caps(sound) : nullptr) {
                GstStructure* s = gst_caps_get_structure(caps, 0);
                gint channels = 0, rate = 0;
                if (gst_structure_get_int(s, "channels", &channels)) info.audioChannels = channels;
                if (gst_structure_get_int(s, "rate", &rate)) info.audioSampleRate = rate;
                gst_caps_unref(caps);
            }
            if (sound) gst_object_unref(sound);
        }
        return info;
    }

    // The bus thread: the pipeline's messages, told on the UI thread; time going on while playing.
    void watch(std::shared_ptr<Shared> s) {
        Info known;
        auto tellInfo = [&] {
            known = infoOf(playbin_, sink_, audio_, known);
            Info info = known;
            s->tell([info](Shared& s) { if (s.events.info) s.events.info(info); }, s);
        };
        gint64 lastTick = 0;
        std::deque<Shared::Posted> taken;
        for (;;) {
            {
                std::unique_lock lock(s->busLock);
                s->busWake.wait_for(lock, std::chrono::milliseconds(50), [&] { return !s->messages.empty() || !s->busRunning; });
                if (!s->busRunning) break;
            }
            std::unique_lock handling(s->handling);  // (not while open() drops what was posted before it)
            {
                std::lock_guard lock(s->busLock);
                taken.swap(s->messages);
            }
            for (auto [m, sought] : taken) {
                switch (GST_MESSAGE_TYPE(m)) {
                case GST_MESSAGE_ASYNC_DONE:
                    // A preroll done: the media opened (what is known of it), or a seek's frame shown
                    // (not a pause's that ends after a seek began: done before the seek's flush).
                    if (s->opening.exchange(false)) {
                        known = {};
                        tellInfo();
                    } else if (sought && s->seeking.exchange(false)) {
                        s->tell([](Shared& s) { if (s.events.seeked) s.events.seeked(); }, s);
                    }
                    break;
                case GST_MESSAGE_DURATION_CHANGED:
                    if (!s->opening) tellInfo();
                    break;
                case GST_MESSAGE_TAG: {
                    GstTagList* tags = nullptr;
                    gst_message_parse_tag(m, &tags);
                    if (tags) {
                        gchar* text = nullptr;
                        if (gst_tag_list_get_string(tags, GST_TAG_TITLE, &text)) known.title = text, g_free(text);
                        if (gst_tag_list_get_string(tags, GST_TAG_CONTAINER_FORMAT, &text)) known.mimeType = text, g_free(text);
                        else if (!known.mimeType && gst_tag_list_get_string(tags, GST_TAG_VIDEO_CODEC, &text)) known.mimeType = text, g_free(text);
                        guint bitrate = 0;
                        if (gst_tag_list_get_uint(tags, GST_TAG_BITRATE, &bitrate) || gst_tag_list_get_uint(tags, GST_TAG_NOMINAL_BITRATE, &bitrate))
                            known.bitrate = bitrate;
                        gst_tag_list_unref(tags);
                        if (!s->opening) tellInfo();
                    }
                    break;
                }
                case GST_MESSAGE_BUFFERING: {
                    // The network holding it up: paused until the buffer is full again (GStreamer's way).
                    gint percent = 100;
                    gst_message_parse_buffering(m, &percent);
                    bool held = percent < 100;
                    if (held != s->buffering.exchange(held)) {
                        if (s->wantPlaying) gst_element_set_state(playbin_, held ? GST_STATE_PAUSED : GST_STATE_PLAYING);
                        s->tell([held](Shared& s) { if (s.events.buffering) s.events.buffering(held); }, s);
                    }
                    break;
                }
                case GST_MESSAGE_EOS: s->tell([](Shared& s) { if (s.events.ended) s.events.ended(); }, s); break;
                case GST_MESSAGE_ERROR: {
                    GError* e = nullptr;
                    gchar* debug = nullptr;
                    gst_message_parse_error(m, &e, &debug);
                    VideoPlayerError error = errorOf(e, s->uri);
                    platform::log("kompoz: video: " + error.message() + (debug ? std::string(" (") + debug + ")" : ""));
                    if (e) g_error_free(e);
                    g_free(debug);
                    s->opening = s->seeking = false;
                    if (!s->failed.exchange(true)) s->tell([error](Shared& s) { if (s.events.error) s.events.error(error); }, s);
                    break;
                }
                default: break;
                }
                gst_message_unref(m);
            }
            taken.clear();
            handling.unlock();
            // (ten times a second while it plays: the slider and the times move without frames too, a song's)
            gint64 now = g_get_monotonic_time();
            if (s->wantPlaying && !s->buffering && now - lastTick >= 100'000 && !s->tickPosted.exchange(true)) {
                lastTick = now;
                s->tell(
                    [](Shared& s) {
                        s.tickPosted = false;
                        if (s.events.tick) s.events.tick();
                    },
                    s);
            }
        }
    }

    std::shared_ptr<Shared> shared_;
    std::shared_ptr<Shared>* holder_ = nullptr;  // (the appsink's callbacks' data, freed with them)
    GstElement* playbin_ = nullptr;
    GstElement* sink_ = nullptr;
    GstElement* audio_ = nullptr;
    std::thread bus_;
    float volume_ = 1, rate_ = 1;
    int outW_ = -1, outH_ = -1;
};

} // namespace

// The video player's engine: GStreamer, started with the first player (its plugins looked up then).
void useGstVideoEngine() {
    kompoz::detail::setVideoEngineFactory([](VideoEngine::Options, VideoEngine::Events events, std::function<void(std::function<void()>)> post)
                                              -> std::unique_ptr<VideoEngine> {
        static bool ready = [] {
            GError* e = nullptr;
            if (gst_init_check(nullptr, nullptr, &e)) return true;
            platform::log(std::string("kompoz: video: GStreamer didn't start: ") + (e ? e->message : "?"));
            if (e) g_error_free(e);
            return false;
        }();
        if (!ready) return nullptr;
        return std::make_unique<GstEngine>(std::move(events), std::move(post));
    });
}

} // namespace kompoz::platform
