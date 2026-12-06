// The media player's engine on Linux (media_playback.hpp): GStreamer's playbin, one pipeline per
// session (as Nucleus's Linux engine). Its pictures come out of an appsink as RGBA frames (scaled
// down to the surface's size: PlaybackSession::setOutputSize), its sound goes through scaletempo
// (the pitch kept at other speeds; unlinked when it shouldn't be) to the system's sound server, a
// selected subtitle track's text into an appsink of its own. No GLib main loop: the bus's messages
// are queued as they are posted (on whichever thread posts them) and a thread of the session's
// takes them and tells its listener (which posts to the UI thread); controls are GStreamer's
// calls made on the UI thread.

#include "../common/audio_effects.hpp"
#include "../common/header_proxy.hpp"
#include "../common/system.hpp"

#include <kompoz/media_playback.hpp>
#include <kompoz/videoplayer.hpp>

#include <gst/app/gstappsink.h>
#include <gst/audio/audio.h>
#include <gst/gst.h>
#include <gst/video/video.h>

#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <tuple>

namespace kompoz::platform {

namespace {

using detail::MediaInfo;
using detail::PlaybackSession;
using detail::SessionErrorKind;
using detail::SessionListener;

constexpr guint kFlagVideo = 1u << 0, kFlagText = 1u << 2;  // (GstPlayFlags': playbin's own header isn't public)

int64_t toMs(gint64 ns) { return ns <= 0 ? 0 : int64_t((ns + GST_MSECOND - 1) / GST_MSECOND); }  // (rounded up: the frame containing it)

bool isNetwork(const std::string& uri) {
    return uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0 || uri.rfind("rtsp://", 0) == 0 || uri.rfind("rtmp://", 0) == 0;
}

// GStreamer's error as the player's kind (Nucleus's contract): what isn't recognised or can't be
// demuxed, and a resource, the source's (the network's for a connection that failed); a missing
// plugin or an undecodable stream the coding's; else not known.
SessionErrorKind kindOf(const GError* e, const std::string& uri) {
    if (!e) return SessionErrorKind::Unknown;
    if (e->domain == GST_STREAM_ERROR) {
        switch (e->code) {
        case GST_STREAM_ERROR_TYPE_NOT_FOUND:
        case GST_STREAM_ERROR_WRONG_TYPE:
        case GST_STREAM_ERROR_FORMAT:
        case GST_STREAM_ERROR_DEMUX: return SessionErrorKind::Source;
        case GST_STREAM_ERROR_CODEC_NOT_FOUND:
        case GST_STREAM_ERROR_DECODE: return SessionErrorKind::Codec;
        default: return SessionErrorKind::Unknown;
        }
    }
    if (e->domain == GST_CORE_ERROR && e->code == GST_CORE_ERROR_MISSING_PLUGIN) return SessionErrorKind::Codec;
    if (e->domain == GST_RESOURCE_ERROR) {
        bool connection = e->code == GST_RESOURCE_ERROR_OPEN_READ || e->code == GST_RESOURCE_ERROR_READ || e->code == GST_RESOURCE_ERROR_BUSY;
        return isNetwork(uri) && connection && !std::strstr(e->message ? e->message : "", "Not Found") ? SessionErrorKind::Network
                                                                                                    : SessionErrorKind::Source;
    }
    return SessionErrorKind::Unknown;
}

// A local file's path (a path, or a file:// URI's); empty for any other source.
std::string localPath(const std::string& uri) {
    if (uri.find("://") == std::string::npos) return uri;
    if (uri.rfind("file://", 0) != 0) return {};
    gchar* path = g_filename_from_uri(uri.c_str(), nullptr, nullptr);
    std::string out = path ? path : "";
    g_free(path);
    return out;
}

// What the bus thread, the streaming threads and the session share: the listener (told while the
// session is there: `alive`), the latest frame, the bus's queued messages, the subtitles' cues.
// GStreamer hands its streaming threads their work (and reuses them from pipeline to pipeline) through
// GLib's own synchronization, which ThreadSanitizer doesn't see: what the session's thread sets up for
// the callbacks is handed over (released) before they can run, and each callback takes it (acquires).
std::atomic<unsigned> handedOver{0};
void handOver() { handedOver.fetch_add(1, std::memory_order_release); }
void received() { (void)handedOver.load(std::memory_order_acquire); }

struct Shared {
    std::shared_ptr<SessionListener> listener;
    std::atomic<bool> alive{true};
    std::mutex frameLock;
    std::vector<uint8_t> frame;  // RGBA, width * 4 a row
    int frameWidth = 0, frameHeight = 0;
    std::atomic<int64_t> frameMs{-1};  // the start of the frame last given, in the stream's time
    std::atomic<int64_t> rendered{0}, dropped{0};  // frames given while playing; dropped late (QoS)
    std::atomic<bool> opening{true}, seeking{false}, wantPlaying{false}, buffering{false}, failed{false}, textOn{false};
    std::atomic<bool> tracksChanged{false};
    // playbin3's streams: its collection, the ones it plays, the ones chosen (empty: its default;
    // reported selected at once: a switch made while paused is applied only once data flows).
    std::mutex streamLock;
    GstCaps* decoded = nullptr;  // (the video decoder's output: the picture's own size and rate)
    GstStreamCollection* collection = nullptr;
    std::vector<std::string> selected;
    std::string chosenAudio, chosenVideo, chosenText;
    // The last seek's number, and that of the last flush the sinks were sent (a seek's flush has its
    // seek's): a preroll done after the seek's flush is the seek's, one before it a pause's.
    std::atomic<guint32> seekSeqnum{GST_SEQNUM_INVALID}, flushSeqnum{GST_SEQNUM_INVALID};
    struct Posted {
        GstMessage* message;
        bool sought;
    };
    std::mutex busLock;
    std::condition_variable busWake;
    std::deque<Posted> messages;
    bool busRunning = true;
    std::string uri;
    struct Cue {
        int64_t startMs, endMs;
        std::string text;
    };
    AudioEffects effects;  // (the loudness and the equalizer, in the sound's way)
    std::mutex cueLock;
    std::vector<Cue> cues;
    std::vector<std::string> shown;

    template <class F>
    void say(F&& f) {
        if (alive) f(*listener);
    }
    ~Shared() {
        for (Posted& p : messages) gst_message_unref(p.message);
        if (collection) gst_object_unref(collection);
        if (decoded) gst_caps_unref(decoded);
    }
};

// The appsink's frames: copied (row by row: GStreamer's rows may be padded), the start of each kept
// (the frame shown while paused), the listener told.
void take(Shared& s, GstSample* sample) {
    GstVideoInfo info;
    GstCaps* caps = gst_sample_get_caps(sample);
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    GstVideoFrame frame;
    if (caps && buffer && gst_video_info_from_caps(&info, caps) && gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ)) {
        int w = GST_VIDEO_FRAME_WIDTH(&frame), h = GST_VIDEO_FRAME_HEIGHT(&frame);
        int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
        const auto* pixels = static_cast<const uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0));
        {
            std::lock_guard lock(s.frameLock);
            s.frame.resize(size_t(w) * size_t(h) * 4);
            for (int y = 0; y < h; ++y) std::memcpy(s.frame.data() + size_t(y) * size_t(w) * 4, pixels + size_t(y) * size_t(stride), size_t(w) * 4);
            s.frameWidth = w, s.frameHeight = h;
        }
        gst_video_frame_unmap(&frame);
        if (const GstSegment* segment = gst_sample_get_segment(sample); segment && GST_BUFFER_PTS_IS_VALID(buffer)) {
            guint64 at = 0;
            if (gst_segment_to_stream_time_full(segment, GST_FORMAT_TIME, GST_BUFFER_PTS(buffer), &at) > 0) s.frameMs = toMs(gint64(at));
        }
        s.say([](SessionListener& l) { l.onFrame(); });
    }
    gst_sample_unref(sample);
}
GstFlowReturn onSample(GstAppSink* sink, gpointer data) {
    received();
    Shared& s = **static_cast<std::shared_ptr<Shared>*>(data);
    if (GstSample* sample = gst_app_sink_pull_sample(sink)) ++s.rendered, take(s, sample);
    return GST_FLOW_OK;
}
GstFlowReturn onPreroll(GstAppSink* sink, gpointer data) {
    received();
    if (GstSample* sample = gst_app_sink_pull_preroll(sink)) take(**static_cast<std::shared_ptr<Shared>*>(data), sample);
    return GST_FLOW_OK;
}
// A subtitle's text (its markup left out) and when it shows, kept for the bus thread's clock.
// Each subtitle buffer on its way into the text sink (a fakesink: an appsink there stalls
// playbin3's preroll, Nucleus's), with the segment it plays in: kept as a cue.
GstPadProbeReturn onText(GstPad* pad, GstPadProbeInfo* info, gpointer data) {
    received();
    Shared& s = *static_cast<Shared*>(data);
    GstBuffer* buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    GstEvent* segmentEvent = gst_pad_get_sticky_event(pad, GST_EVENT_SEGMENT, 0);
    const GstSegment* segment = nullptr;
    if (segmentEvent) gst_event_parse_segment(segmentEvent, &segment);
    GstMapInfo map;
    if (buffer && segment && GST_BUFFER_PTS_IS_VALID(buffer) && gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        std::string text(reinterpret_cast<const char*>(map.data), map.size);
        gst_buffer_unmap(buffer, &map);
        std::string plain;
        bool tag = false;
        for (char c : text) {
            if (c == '<') tag = true;
            else if (c == '>') tag = false;
            else if (!tag) plain += c;
        }
        while (!plain.empty() && (plain.back() == '\n' || plain.back() == '\0')) plain.pop_back();
        guint64 start = 0;
        gst_segment_to_stream_time_full(segment, GST_FORMAT_TIME, GST_BUFFER_PTS(buffer), &start);
        guint64 length = GST_BUFFER_DURATION_IS_VALID(buffer) ? GST_BUFFER_DURATION(buffer) : 2 * GST_SECOND;
        std::lock_guard lock(s.cueLock);
        int64_t from = int64_t(start / GST_MSECOND), to = int64_t((start + length) / GST_MSECOND);
        bool known = std::any_of(s.cues.begin(), s.cues.end(), [&](const Shared::Cue& c) { return c.startMs == from && c.text == plain; });
        if (!known && !plain.empty()) s.cues.push_back({from, to, plain});
    }
    if (segmentEvent) gst_event_unref(segmentEvent);
    return GST_PAD_PROBE_OK;
}
// The bus's sync handler, on the thread that posts: the message queued for the bus thread.
GstBusSyncReply onMessage(GstBus*, GstMessage* m, gpointer data) {
    received();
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
    received();
    GstEvent* event = GST_PAD_PROBE_INFO_EVENT(info);
    if (GST_EVENT_TYPE(event) == GST_EVENT_FLUSH_STOP) static_cast<Shared*>(data)->flushSeqnum = gst_event_get_seqnum(event);
    return GST_PAD_PROBE_OK;
}
// The sound on its way to the output (on a streaming thread): the effects applied in place, their
// filters' history let go at a flush (a seek).
GstPadProbeReturn onAudio(GstPad* pad, GstPadProbeInfo* info, gpointer data) {
    received();
    auto& s = *static_cast<Shared*>(data);
    if (info->type & GST_PAD_PROBE_TYPE_EVENT_FLUSH) {
        if (GST_EVENT_TYPE(GST_PAD_PROBE_INFO_EVENT(info)) == GST_EVENT_FLUSH_STOP) s.effects.reset();
        return GST_PAD_PROBE_OK;
    }
    GstAudioInfo format;
    GstCaps* caps = gst_pad_get_current_caps(pad);
    bool known = caps && gst_audio_info_from_caps(&format, caps);
    if (caps) gst_caps_unref(caps);
    if (!known || GST_AUDIO_INFO_FORMAT(&format) != GST_AUDIO_FORMAT_F32LE || GST_AUDIO_INFO_CHANNELS(&format) <= 0) return GST_PAD_PROBE_OK;
    GstBuffer* buffer = gst_buffer_make_writable(GST_PAD_PROBE_INFO_BUFFER(info));
    GST_PAD_PROBE_INFO_DATA(info) = buffer;
    GstMapInfo map;
    if (gst_buffer_map(buffer, &map, GST_MAP_READWRITE)) {
        int channels = GST_AUDIO_INFO_CHANNELS(&format);
        s.effects.process(reinterpret_cast<float*>(map.data), map.size / sizeof(float) / size_t(channels), channels, GST_AUDIO_INFO_RATE(&format));
        gst_buffer_unmap(buffer, &map);
    }
    return GST_PAD_PROBE_OK;
}
// The request headers, given to the source as it is made (souphttpsrc's extra-headers, its user-agent).
void onSourceSetup(GstElement*, GstElement* source, gpointer data) {
    received();
    const auto& headers = *static_cast<const std::map<std::string, std::string>*>(data);
    GObjectClass* type = G_OBJECT_GET_CLASS(source);
    GstStructure* extra = gst_structure_new_empty("extra-headers");
    for (const auto& [name, value] : headers) {
        if (g_ascii_strcasecmp(name.c_str(), "User-Agent") == 0 && g_object_class_find_property(type, "user-agent"))
            g_object_set(source, "user-agent", value.c_str(), nullptr);
        else gst_structure_set(extra, name.c_str(), G_TYPE_STRING, value.c_str(), nullptr);
    }
    if (g_object_class_find_property(type, "extra-headers")) g_object_set(source, "extra-headers", extra, nullptr);
    gst_structure_free(extra);
}
// An element of the pipeline, as it is made: an HTTP 4xx is final (an adaptive demuxer's, a
// source's: no retry of a missing playlist or segment, as on every platform).
// A video decoder's output: its caps kept (the picture's own size and rate, before it is scaled for
// the surface).
GstPadProbeReturn onDecoded(GstPad*, GstPadProbeInfo* info, gpointer data) {
    received();
    GstEvent* event = GST_PAD_PROBE_INFO_EVENT(info);
    if (GST_EVENT_TYPE(event) != GST_EVENT_CAPS) return GST_PAD_PROBE_OK;
    GstCaps* caps = nullptr;
    gst_event_parse_caps(event, &caps);
    auto& s = *static_cast<Shared*>(data);
    std::lock_guard lock(s.streamLock);
    gst_caps_replace(&s.decoded, caps);
    return GST_PAD_PROBE_OK;
}
// An element of the pipeline, as it is made: an HTTP 4xx is final (an adaptive demuxer's, a
// source's: no retry of a missing playlist or segment, as on every platform); a video decoder's
// output watched.
void onElementAdded(GstBin*, GstBin*, GstElement* element, gpointer data) {
    received();
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(element), "max-retries")) g_object_set(element, "max-retries", 0, nullptr);
    const gchar* klass = gst_element_get_metadata(element, GST_ELEMENT_METADATA_KLASS);
    if (klass && std::strstr(klass, "Decoder") && std::strstr(klass, "Video")) {
        if (GstPad* pad = gst_element_get_static_pad(element, "src")) {
            gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, onDecoded, data, nullptr);
            gst_object_unref(pad);
        }
    }
}

class GstSession final : public PlaybackSession {
public:
    GstSession(const std::string& uri, std::shared_ptr<SessionListener> listener, const std::map<std::string, std::string>& headers, bool audioOnly)
        : shared_(std::make_shared<Shared>()), headers_(headers) {
        shared_->listener = std::move(listener);
        // A local file that isn't there: said before GStreamer sees it (it would say less).
        if (std::string path = localPath(uri); !path.empty()) {
            struct stat info{};
            if (stat(path.c_str(), &info) != 0) {
                fail(SessionErrorKind::Source, "No such file: " + path);
                return;
            }
        }
        // Request headers through the loopback proxy (header_proxy.hpp, as Nucleus's): an adaptive
        // stream's playlists and segments, fetched by its demuxer, get them too; without it (no
        // libcurl) the source's own request only (source-setup).
        std::string resolved = platform::proxiedUri(uri, headers);
        if (resolved != uri) headers_.clear();
        if (!gst_uri_is_valid(resolved.c_str())) {  // (a path: a file:// URI)
            GError* e = nullptr;
            gchar* made = gst_filename_to_uri(uri.c_str(), &e);
            if (!made) {
                fail(SessionErrorKind::Source, e ? e->message : "not a path: " + uri);
                if (e) g_error_free(e);
                return;
            }
            resolved = made;
            g_free(made);
        }
        shared_->uri = resolved;
        // (playbin3: the streams-aware one an adaptive demuxer, hlsdemux2's, dashdemux2's, needs)
        playbin_ = gst_element_factory_make("playbin3", nullptr);
        sink_ = audioOnly ? nullptr : gst_element_factory_make("appsink", nullptr);
        if (!playbin_ || (!audioOnly && !sink_)) {
            fail(SessionErrorKind::Unknown, "GStreamer's playbin or appsink is missing (gst-plugins-base)");
            return;
        }
        gst_object_ref_sink(playbin_);
        // (subtitles decoded into the text sink, not drawn over the picture: their text told once a
        // track is chosen; playbin applies a flag changed while it plays only at its next start)
        guint flags = 0;
        g_object_get(playbin_, "flags", &flags, nullptr);
        flags |= kFlagText;
        if (audioOnly) flags &= ~kFlagVideo;
        g_object_set(playbin_, "flags", flags, nullptr);
        if (sink_) {
            gst_object_ref_sink(sink_);
            setCaps(0, 0);
            gst_app_sink_set_drop(GST_APP_SINK(sink_), TRUE);  // (a slow UI thread skips frames, not the sound)
            gst_app_sink_set_max_buffers(GST_APP_SINK(sink_), 2);
            g_object_set(sink_, "qos", TRUE, nullptr);  // (late frames dropped upstream and counted: QoS messages)
            GstAppSinkCallbacks callbacks{};
            callbacks.new_sample = onSample;
            callbacks.new_preroll = onPreroll;
            gst_app_sink_set_callbacks(GST_APP_SINK(sink_), &callbacks, new std::shared_ptr<Shared>(shared_),
                                       [](gpointer h) { delete static_cast<std::shared_ptr<Shared>*>(h); });
            // (a queue before it: the frames' copying doesn't hold the decoder up)
            GstElement* queue = gst_element_factory_make("queue", nullptr);
            GstElement* bin = gst_bin_new("kompoz-video");
            g_object_set(queue, "max-size-buffers", guint(3), "max-size-bytes", guint(0), "max-size-time", guint64(0), nullptr);
            gst_bin_add_many(GST_BIN(bin), queue, sink_, nullptr);
            gst_element_link(queue, sink_);
            GstPad* pad = gst_element_get_static_pad(queue, "sink");
            gst_element_add_pad(bin, gst_ghost_pad_new("sink", pad));
            gst_object_unref(pad);
            g_object_set(playbin_, "video-sink", bin, nullptr);
        }
        // A selected subtitle track's text: a sink of its own, read as it arrives (not drawn over the
        // picture by GStreamer).
        if (GstElement* text = gst_element_factory_make("fakesink", nullptr)) {
            g_object_set(text, "sync", FALSE, "async", FALSE, "enable-last-sample", FALSE, nullptr);
            if (GstPad* pad = gst_element_get_static_pad(text, "sink")) {
                gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, onText, shared_.get(), nullptr);
                gst_object_unref(pad);
            }
            g_object_set(playbin_, "text-sink", text, nullptr);
        }
        buildAudio();
        // (the flushes the sinks are sent: the picture's, the sound's)
        for (GstElement* e : {sink_, out_}) {
            if (GstPad* pad = e ? gst_element_get_static_pad(e, "sink") : nullptr) {
                gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_EVENT_FLUSH, onFlush, shared_.get(), nullptr);
                gst_object_unref(pad);
            }
        }
        if (!headers_.empty()) g_signal_connect(playbin_, "source-setup", G_CALLBACK(onSourceSetup), &headers_);
        g_signal_connect(playbin_, "deep-element-added", G_CALLBACK(onElementAdded), shared_.get());
        GstBus* bus = gst_element_get_bus(playbin_);
        gst_bus_set_sync_handler(bus, onMessage, new std::shared_ptr<Shared>(shared_), [](gpointer h) { delete static_cast<std::shared_ptr<Shared>*>(h); });
        gst_object_unref(bus);
        bus_ = std::thread([s = shared_, this] { watch(s); });
        g_object_set(playbin_, "uri", resolved.c_str(), nullptr);
        handOver();
        // (failing, the bus has the error that says why: told as it comes)
        gst_element_set_state(playbin_, GST_STATE_PAUSED);
    }
    ~GstSession() override { release(); }

    void release() override {
        if (released_) return;
        released_ = true;
        shared_->alive = false;
        if (playbin_) {
            g_signal_handlers_disconnect_by_data(playbin_, shared_.get());
            gst_element_set_state(playbin_, GST_STATE_NULL);  // (the streaming threads stopped)
        }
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
            g_signal_handlers_disconnect_by_data(playbin_, &headers_);
        }
        {
            std::lock_guard lock(shared_->busLock);
            for (Shared::Posted& p : shared_->messages) gst_message_unref(p.message);
            shared_->messages.clear();
        }
        if (playbin_) gst_object_unref(playbin_);
        if (sink_) gst_object_unref(sink_);
        if (audio_) gst_object_unref(audio_);
        playbin_ = sink_ = audio_ = nullptr;
    }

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
    void seekTo(int64_t positionMs) override {
        if (!playbin_) return;
        shared_->seeking = true;
        if (!seekAt(gint64(positionMs) * GST_MSECOND)) {
            shared_->seeking = false;
            int64_t at = this->positionMs();
            shared_->say([at](SessionListener& l) { l.onSeekCompleted(at); });
        }
    }
    void setSeekMode(SeekMode mode) override { keyFrames_ = mode == SeekMode::CLOSEST_SYNC; }
    bool seeksToKeyFrames() const override { return true; }
    void setVolume(float volume) override {
        if (playbin_) g_object_set(playbin_, "volume", gdouble(volume), nullptr);
    }
    // (a seek where it is, at the new rate: the rate is the segment's)
    void setRate(float rate) override {
        if (rate == rate_) return;
        rate_ = rate;
        gint64 at = 0;
        if (playbin_ && gst_element_query_position(playbin_, GST_FORMAT_TIME, &at)) seekAt(at, true);
    }
    void setPreservesPitch(bool preserves) override {
        if (!tempo_ || preserves == pitchKept_) return;
        pitchKept_ = preserves;
        relinkTempo();
    }
    // "<audio|video|text>:<index>" among the collection's streams of that kind.
    void selectTrack(const std::string& id) override {
        if (!playbin_) return;
        size_t colon = id.find(':');
        if (colon == std::string::npos) return;
        std::string kind = id.substr(0, colon);
        GstStreamType type = kind == "audio" ? GST_STREAM_TYPE_AUDIO : kind == "video" ? GST_STREAM_TYPE_VIDEO : GST_STREAM_TYPE_TEXT;
        bool otherText = false;
        {
            std::lock_guard lock(shared_->streamLock);
            std::string stream = streamOf(*shared_, type, std::atoi(id.c_str() + colon + 1));
            if (stream.empty()) return;
            if (type == GST_STREAM_TYPE_TEXT) {
                std::string before = !shared_->chosenText.empty() ? shared_->chosenText : streamOf(*shared_, type, 0);
                otherText = stream != before;
                shared_->textOn = true;
            }
            (type == GST_STREAM_TYPE_AUDIO ? shared_->chosenAudio : type == GST_STREAM_TYPE_VIDEO ? shared_->chosenVideo : shared_->chosenText) = stream;
        }
        applySelection(*shared_, playbin_);
        // Other subtitles than the ones read so far: theirs, read again from the position on.
        if (otherText) {
            {
                std::lock_guard lock(shared_->cueLock);
                shared_->cues.clear();
                shared_->shown.clear();
            }
            gst_element_seek_simple(playbin_, GST_FORMAT_TIME, GstSeekFlags(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE), positionMs() * GST_MSECOND);
        }
        shared_->tracksChanged = true;
    }
    // The player's own choice again (no subtitles).
    void clearTrackSelection(TrackType type) override {
        if (!playbin_) return;
        {
            std::lock_guard lock(shared_->streamLock);
            if (type == TrackType::TEXT) shared_->textOn = false;  // (still read: told again once chosen)
            else (type == TrackType::AUDIO ? shared_->chosenAudio : shared_->chosenVideo).clear();
        }
        if (type == TrackType::TEXT) {
            {
                std::lock_guard lock(shared_->cueLock);
                shared_->shown.clear();
            }
            shared_->say([](SessionListener& l) { l.onCues({}); });
        }
        applySelection(*shared_, playbin_);
        shared_->tracksChanged = true;
    }
    int64_t positionMs() override {
        gint64 at = 0;
        return playbin_ && gst_element_query_position(playbin_, GST_FORMAT_TIME, &at) && at >= 0 ? int64_t(at / GST_MSECOND) : 0;
    }
    // A live stream's window: where the pipeline says it can seek.
    std::optional<std::pair<int64_t, int64_t>> seekableMs() override {
        if (!playbin_) return std::nullopt;
        GstQuery* query = gst_query_new_seeking(GST_FORMAT_TIME);
        std::optional<std::pair<int64_t, int64_t>> window;
        if (gst_element_query(playbin_, query)) {
            gboolean seekable = FALSE;
            gint64 start = 0, end = 0;
            gst_query_parse_seeking(query, nullptr, &seekable, &start, &end);
            if (seekable && start >= 0 && end > start) window = std::make_pair(int64_t(start / GST_MSECOND), int64_t(end / GST_MSECOND));
        }
        gst_query_unref(query);
        return window;
    }
    std::optional<int64_t> displayedFrameMs() override {
        int64_t at = shared_->frameMs;
        return at >= 0 ? std::optional<int64_t>(at) : std::nullopt;
    }
    void setAudioEffects(float loudnessGainDb, const std::vector<EqualizerBand>& bands) override { shared_->effects.set(loudnessGainDb, bands); }
    std::optional<float> outputLevelDb() const override { return shared_->effects.levelDb(); }
    PlaybackStats stats() override {
        PlaybackStats out;
        if (!playbin_) return out;
        out.renderedFrames = shared_->rendered;
        out.droppedFrames = shared_->dropped;
        GstQuery* query = gst_query_new_buffering(GST_FORMAT_TIME);
        if (gst_element_query(playbin_, query)) {
            gint64 start = 0, stop = 0, total = 0;
            gst_query_parse_buffering_range(query, nullptr, &start, &stop, &total);
            int64_t position = positionMs();
            if (stop > 0) out.bufferedAheadMs = std::max<int64_t>(0, int64_t(stop / GST_MSECOND) - position);
        }
        gst_query_unref(query);
        return out;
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
    // The sound at other speeds keeps its pitch (scaletempo), then the system's output (both
    // gst-plugins-good's). Without autoaudiosink, playbin's own choice of an output hangs a
    // pipeline where there is none (its state changes wait on each other): the sound dropped in
    // time instead (a fakesink that syncs), the picture played at its speed.
    void buildAudio() {
        out_ = gst_element_factory_make("autoaudiosink", nullptr);
        if (!out_) {
            platform::log("kompoz: video: no sound (GStreamer's autoaudiosink is missing: gst-plugins-good)");
            out_ = gst_element_factory_make("fakesink", nullptr);
            if (out_) g_object_set(out_, "sync", TRUE, nullptr);
        }
        if (!out_) return;
        convert_ = gst_element_factory_make("audioconvert", nullptr);
        float_ = gst_element_factory_make("capsfilter", nullptr);
        tempo_ = gst_element_factory_make("scaletempo", nullptr);
        audio_ = gst_bin_new("kompoz-audio");
        gst_bin_add(GST_BIN(audio_), out_);
        GstElement* first = out_;
        if (convert_ && float_ && tempo_) {
            // (32-bit float, interleaved: what the effects process in place, on float_'s way out)
            GstCaps* caps = gst_caps_new_simple("audio/x-raw", "format", G_TYPE_STRING, "F32LE", "layout", G_TYPE_STRING, "interleaved", nullptr);
            g_object_set(float_, "caps", caps, nullptr);
            gst_caps_unref(caps);
            gst_bin_add_many(GST_BIN(audio_), convert_, float_, tempo_, nullptr);
            gst_element_link_many(convert_, float_, tempo_, out_, nullptr);
            first = convert_;
            if (GstPad* pad = gst_element_get_static_pad(float_, "src")) {
                gst_pad_add_probe(pad, GstPadProbeType(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_EVENT_FLUSH), onAudio, shared_.get(), nullptr);
                gst_object_unref(pad);
            }
        } else {
            for (GstElement* e : {convert_, float_, tempo_})
                if (e) gst_object_unref(e);
            convert_ = float_ = tempo_ = nullptr;
        }
        GstPad* pad = gst_element_get_static_pad(first, "sink");
        gst_element_add_pad(audio_, gst_ghost_pad_new("sink", pad));
        gst_object_unref(pad);
        gst_object_ref(audio_);
        g_object_set(playbin_, "audio-sink", audio_, nullptr);
    }
    // scaletempo in the sound's way or out of it, relinked once nothing flows through (an idle probe).
    void relinkTempo() {
        GstPad* src = gst_element_get_static_pad(float_, "src");
        handOver();
        gst_pad_add_probe(
            src, GST_PAD_PROBE_TYPE_IDLE,
            [](GstPad*, GstPadProbeInfo*, gpointer data) -> GstPadProbeReturn {
                received();
                auto* self = static_cast<GstSession*>(data);
                if (self->pitchKept_) {
                    gst_element_unlink(self->float_, self->out_);
                    gst_element_link_many(self->float_, self->tempo_, self->out_, nullptr);
                    gst_element_sync_state_with_parent(self->tempo_);
                } else {
                    gst_element_unlink_many(self->float_, self->tempo_, self->out_, nullptr);
                    gst_element_link(self->float_, self->out_);
                }
                return GST_PAD_PROBE_REMOVE;
            },
            this, nullptr);
        gst_object_unref(src);
    }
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
    // A flushing seek: to the frame containing the target (accurate), or to the nearest key frame;
    // a rate change's where it is, exactly.
    bool seekAt(gint64 at, bool exact = false) {
        auto flags = GstSeekFlags(GST_SEEK_FLAG_FLUSH | (keyFrames_ && !exact ? GST_SEEK_FLAG_KEY_UNIT | GST_SEEK_FLAG_SNAP_NEAREST : GST_SEEK_FLAG_ACCURATE));
        GstEvent* seek = gst_event_new_seek(gdouble(rate_), GST_FORMAT_TIME, flags, GST_SEEK_TYPE_SET, at, GST_SEEK_TYPE_NONE, GST_CLOCK_TIME_NONE);
        shared_->seekSeqnum = gst_event_get_seqnum(seek);
        return gst_element_send_event(playbin_, seek);
    }
    void fail(SessionErrorKind kind, std::string message) {
        if (shared_->failed.exchange(true)) return;
        platform::log("kompoz: video: " + message);
        shared_->say([kind, message](SessionListener& l) { l.onError(kind, message); });
    }

    // What is known of the media (on the bus thread, once it is ready).
    static MediaInfo infoOf(GstElement* playbin, GstElement* audio, Shared& shared, MediaInfo info) {
        gint64 duration = 0;
        info.durationMs = gst_element_query_duration(playbin, GST_FORMAT_TIME, &duration) && duration > 0 ? int64_t(duration / GST_MSECOND) : 0;
        // (the decoded picture's own size, not the scaled one: the decoder's caps)
        GstCaps* decoded = nullptr;
        {
            std::lock_guard lock(shared.streamLock);
            if (shared.decoded) decoded = gst_caps_ref(shared.decoded);
        }
        if (GstCaps* caps = decoded) {
            GstStructure* s = gst_caps_get_structure(caps, 0);
            gint w = 0, h = 0, n = 0, d = 1;
            if (gst_structure_get_int(s, "width", &w) && gst_structure_get_int(s, "height", &h) && w > 0 && h > 0) {
                gint parN = 1, parD = 1;
                gst_structure_get_fraction(s, "pixel-aspect-ratio", &parN, &parD);
                info.width = parD > 0 ? int(int64_t(w) * parN / parD) : w;  // (square pixels: as it shows)
                info.height = h;
            }
            if (gst_structure_get_fraction(s, "framerate", &n, &d) && d > 0 && n > 0) info.frameRate = float(n) / float(d);
            gst_caps_unref(caps);
        }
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
    // The id of the collection's `index`-th stream of a kind (empty: none); streamLock held.
    static std::string streamOf(const Shared& s, GstStreamType type, int index) {
        if (!s.collection) return {};
        for (guint i = 0, n = gst_stream_collection_get_size(s.collection); i < n; ++i) {
            GstStream* stream = gst_stream_collection_get_stream(s.collection, i);
            if (!(gst_stream_get_stream_type(stream) & type)) continue;
            if (index-- == 0) return gst_stream_get_stream_id(stream) ? gst_stream_get_stream_id(stream) : "";
        }
        return {};
    }
    // What playbin3 is to play: the picture, the sound and the subtitles chosen, else its first of
    // each. (A subtitle stream is always among them, read but not told until chosen: playbin3 doesn't
    // link one selected after it prerolled.)
    static void applySelection(Shared& s, GstElement* playbin) {
        GList* ids = nullptr;
        {
            std::lock_guard lock(s.streamLock);
            if (!s.collection) return;
            for (GstStreamType type : {GST_STREAM_TYPE_VIDEO, GST_STREAM_TYPE_AUDIO, GST_STREAM_TYPE_TEXT}) {
                const std::string& chosen = type == GST_STREAM_TYPE_AUDIO ? s.chosenAudio : type == GST_STREAM_TYPE_VIDEO ? s.chosenVideo : s.chosenText;
                std::string id = !chosen.empty() ? chosen : streamOf(s, type, 0);
                if (!id.empty()) ids = g_list_append(ids, g_strdup(id.c_str()));
            }
        }
        if (ids) gst_element_send_event(playbin, gst_event_new_select_streams(ids));
        g_list_free_full(ids, g_free);
    }
    // The media's tracks: its audio languages, its pictures, its subtitles, and which of them play.
    static std::vector<MediaTrack> tracksOf(Shared& s) {
        std::vector<MediaTrack> tracks;
        std::lock_guard lock(s.streamLock);
        if (!s.collection) return tracks;
        for (auto [type, kind, kindName] : {std::tuple{GST_STREAM_TYPE_AUDIO, TrackType::AUDIO, "audio"}, std::tuple{GST_STREAM_TYPE_VIDEO, TrackType::VIDEO, "video"},
                                            std::tuple{GST_STREAM_TYPE_TEXT, TrackType::TEXT, "text"}}) {
            const std::string& chosen = type == GST_STREAM_TYPE_AUDIO ? s.chosenAudio : type == GST_STREAM_TYPE_VIDEO ? s.chosenVideo : s.chosenText;
            int index = 0;
            for (guint i = 0, n = gst_stream_collection_get_size(s.collection); i < n; ++i) {
                GstStream* stream = gst_stream_collection_get_stream(s.collection, i);
                if (!(gst_stream_get_stream_type(stream) & type)) continue;
                MediaTrack t(std::string(kindName) + ":" + std::to_string(index++), kind);
                if (GstTagList* tags = gst_stream_get_tags(stream)) {
                    gchar* text = nullptr;
                    if (gst_tag_list_get_string(tags, GST_TAG_LANGUAGE_CODE, &text)) t.language = text, g_free(text);
                    if (gst_tag_list_get_string(tags, GST_TAG_TITLE, &text)) t.label = text, g_free(text);
                    else if (gst_tag_list_get_string(tags, GST_TAG_LANGUAGE_NAME, &text)) t.label = text, g_free(text);
                    guint bitrate = 0;
                    if (gst_tag_list_get_uint(tags, GST_TAG_BITRATE, &bitrate)) t.bitrate = int(bitrate);
                    gst_tag_list_unref(tags);
                }
                if (GstCaps* caps = gst_stream_get_caps(stream)) {
                    if (gst_caps_get_size(caps) > 0) {
                        gint w = 0, h = 0;
                        GstStructure* st = gst_caps_get_structure(caps, 0);
                        if (gst_structure_get_int(st, "width", &w) && gst_structure_get_int(st, "height", &h)) t.width = w, t.height = h;
                    }
                    gst_caps_unref(caps);
                }
                std::string id = gst_stream_get_stream_id(stream) ? gst_stream_get_stream_id(stream) : "";
                if (type == GST_STREAM_TYPE_TEXT) t.selected = s.textOn && id == chosen;
                else if (!chosen.empty()) t.selected = id == chosen;
                else t.selected = std::find(s.selected.begin(), s.selected.end(), id) != s.selected.end();
                tracks.push_back(std::move(t));
            }
        }
        return tracks;
    }
    static bool hasAudio(Shared& s) {
        std::lock_guard lock(s.streamLock);
        if (!s.collection) return true;
        for (guint i = 0, n = gst_stream_collection_get_size(s.collection); i < n; ++i)
            if (gst_stream_get_stream_type(gst_stream_collection_get_stream(s.collection, i)) & GST_STREAM_TYPE_AUDIO) return true;
        return false;
    }

    // The bus thread: the pipeline's messages, told to the listener; the subtitles' text as the position
    // reaches it (every 40 ms).
    void watch(std::shared_ptr<Shared> s) {
        MediaInfo known;
        std::deque<Shared::Posted> taken;
        for (;;) {
            {
                std::unique_lock lock(s->busLock);
                s->busWake.wait_for(lock, std::chrono::milliseconds(40), [&] { return !s->messages.empty() || !s->busRunning; });
                if (!s->busRunning) break;
                taken.swap(s->messages);
            }
            for (auto [m, sought] : taken) {
                switch (GST_MESSAGE_TYPE(m)) {
                case GST_MESSAGE_ASYNC_DONE:
                    // A preroll done: the media opened (what is known of it), or a seek's frame shown
                    // (not a pause's that ends after a seek began: done before the seek's flush).
                    if (s->opening.exchange(false)) {
                        MediaInfo info = infoOf(playbin_, audio_, *s, known);
                        info.hasAudio = hasAudio(*s);
                        s->say([info](SessionListener& l) { l.onReady(info); });
                        s->tracksChanged = true;
                    } else if (sought && s->seeking.exchange(false)) {
                        int64_t at = positionMs();
                        s->say([at](SessionListener& l) { l.onSeekCompleted(at); });
                    }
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
                        s->say([held](SessionListener& l) { l.onBuffering(held); });
                    }
                    break;
                }
                case GST_MESSAGE_EOS: s->say([](SessionListener& l) { l.onEnded(); }); break;
                case GST_MESSAGE_STREAM_COLLECTION: {
                    // The media's streams (again for an adaptive stream's new variants): ours chosen
                    // from them (the subtitles off until one is).
                    GstStreamCollection* collection = nullptr;
                    gst_message_parse_stream_collection(m, &collection);
                    if (collection) {
                        {
                            std::lock_guard lock(s->streamLock);
                            if (s->collection) gst_object_unref(s->collection);
                            s->collection = collection;
                        }
                        applySelection(*s, playbin_);
                        s->tracksChanged = true;
                    }
                    break;
                }
                case GST_MESSAGE_STREAMS_SELECTED: {
                    std::vector<std::string> ids;
                    for (guint i = 0, n = gst_message_streams_selected_get_size(m); i < n; ++i) {
                        GstStream* stream = gst_message_streams_selected_get_stream(m, i);
                        if (stream && gst_stream_get_stream_id(stream)) ids.push_back(gst_stream_get_stream_id(stream));
                        if (stream) gst_object_unref(stream);
                    }
                    {
                        std::lock_guard lock(s->streamLock);
                        s->selected = std::move(ids);
                    }
                    s->tracksChanged = true;
                    break;
                }
                case GST_MESSAGE_QOS: {
                    guint64 processed = 0, dropped = 0;
                    gst_message_parse_qos_stats(m, nullptr, &processed, &dropped);
                    if (GST_MESSAGE_SRC(m) == GST_OBJECT(sink_) && dropped != guint64(-1)) s->dropped = int64_t(dropped);
                    break;
                }
                case GST_MESSAGE_ERROR: {
                    GError* e = nullptr;
                    gchar* debug = nullptr;
                    gst_message_parse_error(m, &e, &debug);
                    SessionErrorKind kind = kindOf(e, s->uri);
                    std::string message = e && e->message ? e->message : "playback failed";
                    if (debug) platform::log(std::string("kompoz: video: (") + debug + ")");
                    if (e) g_error_free(e);
                    g_free(debug);
                    s->opening = s->seeking = false;
                    fail(kind, message);
                    break;
                }
                default: break;
                }
                gst_message_unref(m);
            }
            taken.clear();
            if (s->tracksChanged.exchange(false) && !s->opening && playbin_) {
                std::vector<MediaTrack> tracks = tracksOf(*s);
                s->say([tracks](SessionListener& l) { l.onTracks(tracks); });
            }
            // The selected subtitles' text showing now.
            if (s->textOn) {
                int64_t at = positionMs();
                std::vector<std::string> now;
                {
                    std::lock_guard lock(s->cueLock);
                    for (const Shared::Cue& c : s->cues)
                        if (at >= c.startMs && at < c.endMs) now.push_back(c.text);
                    if (now == s->shown) continue;
                    s->shown = now;
                }
                s->say([now](SessionListener& l) { l.onCues(now); });
            }
        }
    }

    std::shared_ptr<Shared> shared_;
    std::map<std::string, std::string> headers_;
    GstElement* playbin_ = nullptr;
    GstElement* sink_ = nullptr;
    GstElement* audio_ = nullptr;
    GstElement* out_ = nullptr;      // (the sound's output, in audio_)
    GstElement* convert_ = nullptr;  // (in audio_)
    GstElement* float_ = nullptr;    // (in audio_: its way out the effects')
    GstElement* tempo_ = nullptr;    // (in audio_)
    std::thread bus_;
    float rate_ = 1;
    bool keyFrames_ = false, pitchKept_ = true, released_ = false;
    int outW_ = -1, outH_ = -1;
};

class GstEngine final : public detail::PlaybackEngine {
public:
    explicit GstEngine(bool audioOnly) : audioOnly_(audioOnly) {}
    std::unique_ptr<PlaybackSession> open(const std::string& uri, std::shared_ptr<SessionListener> listener,
                                          const std::map<std::string, std::string>& headers) override {
        return std::make_unique<GstSession>(uri, std::move(listener), headers, audioOnly_);
    }
    std::optional<std::string> assetUri(const std::string& fileName) override { return programDirectory() + fileName; }

private:
    bool audioOnly_;
};

} // namespace

namespace {

// GStreamer started (once: its plugins looked up then).
bool gstReady() {
    static bool ready = [] {
        GError* e = nullptr;
        if (gst_init_check(nullptr, nullptr, &e)) return true;
        platform::log(std::string("kompoz: video: GStreamer didn't start: ") + (e ? e->message : "?"));
        if (e) g_error_free(e);
        return false;
    }();
    return ready;
}

// loadVideoThumbnail's frame: a playbin3 of its own, its picture only, into an appsink as RGBA, paused,
// sought accurately (the frame containing the time: the decoder drops those ending before it), its
// preroll read; a time past the end, the last frame's.
std::optional<detail::VideoFrame> grabFrame(const std::string& uri, int64_t positionMs, const std::map<std::string, std::string>& headers) {
    std::string resolved = platform::proxiedUri(uri, headers);
    if (!gst_uri_is_valid(resolved.c_str())) {  // (a path: a file:// URI)
        gchar* made = gst_filename_to_uri(uri.c_str(), nullptr);
        if (!made) return std::nullopt;
        resolved = made;
        g_free(made);
    }
    GstElement* playbin = gst_element_factory_make("playbin3", nullptr);
    GstElement* sink = gst_element_factory_make("appsink", nullptr);
    if (!playbin || !sink) {
        if (playbin) gst_object_unref(playbin);
        if (sink) gst_object_unref(sink);
        return std::nullopt;
    }
    GstCaps* caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "RGBA", "pixel-aspect-ratio", GST_TYPE_FRACTION, 1, 1, nullptr);
    gst_app_sink_set_caps(GST_APP_SINK(sink), caps);
    gst_caps_unref(caps);
    g_object_set(sink, "sync", FALSE, nullptr);
    g_object_set(playbin, "uri", resolved.c_str(), "video-sink", sink, "flags", kFlagVideo, nullptr);
    std::optional<detail::VideoFrame> out;
    auto settled = [&] {
        GstState state;
        return gst_element_get_state(playbin, &state, nullptr, 15 * GST_SECOND) == GST_STATE_CHANGE_SUCCESS;
    };
    if (gst_element_set_state(playbin, GST_STATE_PAUSED) != GST_STATE_CHANGE_FAILURE && settled()) {
        gint64 at = positionMs * GST_MSECOND, duration = -1;
        if (gst_element_query_duration(playbin, GST_FORMAT_TIME, &duration) && duration > 0) at = std::min(at, duration - GST_MSECOND);
        if (gst_element_seek_simple(playbin, GST_FORMAT_TIME, GstSeekFlags(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE), std::max<gint64>(0, at)) && settled()) {
            if (GstSample* sample = gst_app_sink_try_pull_preroll(GST_APP_SINK(sink), 5 * GST_SECOND)) {
                GstVideoInfo info;
                GstVideoFrame frame;
                GstCaps* got = gst_sample_get_caps(sample);
                GstBuffer* buffer = gst_sample_get_buffer(sample);
                if (got && buffer && gst_video_info_from_caps(&info, got) && gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ)) {
                    int w = GST_VIDEO_FRAME_WIDTH(&frame), h = GST_VIDEO_FRAME_HEIGHT(&frame), stride = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
                    const auto* pixels = static_cast<const uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0));
                    detail::VideoFrame f{std::vector<uint8_t>(size_t(w) * size_t(h) * 4), w, h};
                    for (int y = 0; y < h; ++y) std::memcpy(f.rgba.data() + size_t(y) * size_t(w) * 4, pixels + size_t(y) * size_t(stride), size_t(w) * 4);
                    out = std::move(f);
                    gst_video_frame_unmap(&frame);
                }
                gst_sample_unref(sample);
            }
        }
    }
    gst_element_set_state(playbin, GST_STATE_NULL);
    gst_object_unref(playbin);
    return out;
}

} // namespace

// The media player's engine: GStreamer, started with the first player (its plugins looked up then);
// loadVideoThumbnail's frames, each on a thread of its own.
void useGstVideoEngine() {
    detail::setPlaybackEngineFactory([](detail::PlaybackOptions options) -> std::unique_ptr<detail::PlaybackEngine> {
        if (!gstReady()) return nullptr;
        return std::make_unique<GstEngine>(options.audioOnly);
    });
    detail::setVideoFrameGrabber([](const std::string& uri, int64_t positionMs, int, const std::map<std::string, std::string>& headers,
                                    std::function<void(std::optional<detail::VideoFrame>)> done) {
        std::thread([uri, positionMs, headers, done = std::move(done)] {
            done(gstReady() ? grabFrame(uri, positionMs, headers) : std::nullopt);
        }).detach();
    });
}

} // namespace kompoz::platform
