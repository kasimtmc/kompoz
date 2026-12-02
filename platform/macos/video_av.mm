// The video player's engine on macOS (videoplayer.hpp): AVFoundation's AVPlayer, as
// ComposeMediaPlayer plays on macOS. Its pictures come out of an AVPlayerItemVideoOutput (BGRA, at
// the surface's size), read on a queue of their own at the display's pace and handed over as RGBA;
// the sound keeps its pitch at other speeds (the spectral time-pitch algorithm). The controls are
// on the main thread (Kompoz's UI thread); what AVFoundation says (key-value observing, its
// notifications) is told there through `post`.

#include "video_av.hpp"

#include "../common/system.hpp"

#include <kompoz/videoplayer.hpp>

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <QuartzCore/QuartzCore.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace kompoz::video_av {
namespace {
struct Shared;
}
} // namespace kompoz::video_av

// AVFoundation's key-value observing and notifications, to the engine (on the main thread).
@interface KompozVideoObserver : NSObject
- (instancetype)initWithHandler:(std::function<void(NSString*)>)handler;
- (void)stop;
@end

@implementation KompozVideoObserver {
    std::function<void(NSString*)> _handler;
    std::mutex _lock;
}
- (instancetype)initWithHandler:(std::function<void(NSString*)>)handler {
    if ((self = [super init])) _handler = std::move(handler);
    return self;
}
- (void)stop {
    std::lock_guard lock(_lock);
    _handler = nullptr;
}
- (void)tell:(NSString*)what {
    std::lock_guard lock(_lock);
    if (_handler) _handler(what);
}
- (void)observeValueForKeyPath:(NSString*)keyPath ofObject:(id)object change:(NSDictionary*)change context:(void*)context {
    [self tell:keyPath];
}
- (void)ended:(NSNotification*)note {
    [self tell:@"ended"];
}
- (void)failed:(NSNotification*)note {
    [self tell:@"failed"];
}
@end

namespace kompoz::video_av {

namespace {

using detail::VideoEngine;

bool isNetwork(const std::string& uri) {
    return uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0;
}

// AVFoundation's error as the player's kind of error: a local file that isn't there is the
// source's, one that is there the coding's (what AVFoundation can't open); the network's own.
VideoPlayerError errorOf(NSError* e, const std::string& uri) {
    std::string message = e && e.localizedDescription ? std::string(e.localizedDescription.UTF8String) : "playback failed";
    if (e.localizedFailureReason) message += std::string(" (") + e.localizedFailureReason.UTF8String + ")";
    if (!isNetwork(uri)) {
        std::string path = uri.rfind("file://", 0) == 0 ? std::string([NSURL URLWithString:@(uri.c_str())].path.UTF8String ?: "") : uri;
        if (uri.find("://") == std::string::npos || uri.rfind("file://", 0) == 0) {
            if (![NSFileManager.defaultManager fileExistsAtPath:@(path.c_str())]) return VideoPlayerError::SourceError{message};
            return VideoPlayerError::CodecError{message};
        }
    }
    if (!e) return VideoPlayerError::UnknownError{message};
    if ([e.domain isEqualToString:NSURLErrorDomain]) return VideoPlayerError::NetworkError{message};
    if ([e.domain isEqualToString:AVFoundationErrorDomain]) return VideoPlayerError::CodecError{message};
    return VideoPlayerError::UnknownError{message};
}

// What the frames' queue, AVFoundation's callbacks and the engine share: the player's objects, the
// latest frame, and the events (told on the main thread while the engine is there: `alive`).
struct Shared {
    VideoEngine::Events events;
    std::function<void(std::function<void()>)> post;
    AVPlayer* player = nil;
    AVPlayerItem* item = nil;
    std::mutex outputLock;
    AVPlayerItemVideoOutput* output = nil;  // (the frames' queue reads it: under outputLock)
    std::mutex frameLock;
    std::vector<uint8_t> frame;
    int frameWidth = 0, frameHeight = 0;
    std::atomic<bool> framePosted{false}, alive{true};
    std::string uri;
    bool opening = false, seeking = false, buffering = false, failed = false, playing = false;
    float rate = 1;

    void tell(std::function<void(Shared&)> f, const std::shared_ptr<Shared>& self) {
        std::weak_ptr<Shared> weak = self;
        post([weak, f = std::move(f)] {
            auto s = weak.lock();
            if (s && s->alive) f(*s);
        });
    }
};

class AvEngine final : public VideoEngine {
public:
    AvEngine(Events events, std::function<void(std::function<void()>)> post) : shared_(std::make_shared<Shared>()) {
        shared_->events = std::move(events);
        shared_->post = std::move(post);
        shared_->player = [[AVPlayer alloc] init];
        shared_->player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
        shared_->player.automaticallyWaitsToMinimizeStalling = YES;
        std::weak_ptr<Shared> weak = shared_;
        observer_ = [[KompozVideoObserver alloc] initWithHandler:[weak](NSString* what) {
            std::string key = what.UTF8String;
            if (auto s = weak.lock()) s->post([weak, key] {
                    if (auto s = weak.lock(); s && s->alive) onEvent(s, key);
                });
        }];
        [shared_->player addObserver:observer_ forKeyPath:@"timeControlStatus" options:0 context:nullptr];
        // Ten times a second while it plays: the slider and the times move without frames too, a song's.
        ticks_ = [shared_->player addPeriodicTimeObserverForInterval:CMTimeMake(1, 10)
                                                               queue:dispatch_get_main_queue()
                                                          usingBlock:^(CMTime) {
                                                              auto s = weak.lock();
                                                              if (s && s->alive && s->playing && !s->buffering && s->events.tick) s->events.tick();
                                                          }];
        // The frames: looked for at the display's pace.
        frames_ = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_queue_create("kompoz.video.frames", DISPATCH_QUEUE_SERIAL));
        dispatch_source_set_timer(frames_, DISPATCH_TIME_NOW, NSEC_PER_SEC / 60, NSEC_PER_SEC / 240);
        dispatch_source_set_event_handler(frames_, ^{
            if (auto s = weak.lock()) pull(s);
        });
        dispatch_resume(frames_);
    }
    ~AvEngine() override {
        shared_->alive = false;
        dispatch_source_cancel(frames_);
        [observer_ stop];
        [shared_->player removeTimeObserver:ticks_];
        [shared_->player removeObserver:observer_ forKeyPath:@"timeControlStatus"];
        unload();
        [shared_->player pause];
    }

    void open(const std::string& uri) override {
        unload();
        Shared& s = *shared_;
        s.uri = uri;
        s.opening = true;
        s.seeking = s.buffering = s.failed = s.playing = false;
        NSURL* url = uri.find("://") != std::string::npos ? [NSURL URLWithString:@(uri.c_str())] : [NSURL fileURLWithPath:@(uri.c_str())];
        if (!url) {
            s.opening = false;
            VideoPlayerError error = VideoPlayerError::SourceError{"not a URL: " + uri};
            shared_->tell([error](Shared& s) { if (s.events.error) s.events.error(error); }, shared_);
            return;
        }
        AVPlayerItem* item = [AVPlayerItem playerItemWithURL:url];
        item.audioTimePitchAlgorithm = AVAudioTimePitchAlgorithmSpectral;  // (the pitch kept at other speeds)
        [item addObserver:observer_ forKeyPath:@"status" options:0 context:nullptr];
        [item addObserver:observer_ forKeyPath:@"duration" options:0 context:nullptr];
        [item addObserver:observer_ forKeyPath:@"presentationSize" options:0 context:nullptr];
        [NSNotificationCenter.defaultCenter addObserver:observer_ selector:@selector(ended:) name:AVPlayerItemDidPlayToEndTimeNotification object:item];
        [NSNotificationCenter.defaultCenter addObserver:observer_ selector:@selector(failed:) name:AVPlayerItemFailedToPlayToEndTimeNotification object:item];
        s.item = item;
        attachOutput(shared_, outWidth_, outHeight_);
        [s.player replaceCurrentItemWithPlayerItem:item];
    }
    void openAsset(const std::string& fileName) override { open(platform::programDirectory() + fileName); }
    void play() override {
        shared_->playing = true;
        shared_->player.rate = shared_->rate;
    }
    void pause() override {
        shared_->playing = false;
        [shared_->player pause];
    }
    void close() override {
        unload();
        std::lock_guard lock(shared_->frameLock);
        shared_->frame.clear();
        shared_->frameWidth = shared_->frameHeight = 0;
    }
    void seek(double seconds) override {
        Shared& s = *shared_;
        if (!s.item) return;
        s.seeking = true;
        std::weak_ptr<Shared> weak = shared_;
        AVPlayerItem* item = s.item;
        [s.player seekToTime:CMTimeMakeWithSeconds(std::max(0.0, seconds), 90000)
               toleranceBefore:kCMTimeZero
                toleranceAfter:kCMTimeZero
             completionHandler:^(BOOL finished) {
                 if (auto s = weak.lock()) s->post([weak, item] {
                         auto s = weak.lock();
                         if (!s || !s->alive || s->item != item || !s->seeking) return;
                         s->seeking = false;
                         if (s->events.seeked) s->events.seeked();
                     });
             }];
    }
    void setVolume(float volume) override { shared_->player.volume = volume; }
    void setRate(float rate) override {
        shared_->rate = rate;
        if (shared_->playing) shared_->player.rate = rate;
    }
    double position() override {
        double at = CMTimeGetSeconds(shared_->player.currentTime);
        return std::isfinite(at) && at > 0 ? at : 0;
    }
    // A new output, its frames that size (not bigger than the picture: the GPU scales up).
    void setOutputSize(int width, int height) override {
        if (width == outWidth_ && height == outHeight_) return;
        outWidth_ = width, outHeight_ = height;
        if (shared_->item) attachOutput(shared_, width, height);
    }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        std::lock_guard lock(shared_->frameLock);
        if (shared_->frame.empty()) return false;
        rgba = shared_->frame;
        width = shared_->frameWidth, height = shared_->frameHeight;
        return true;
    }

private:
    static void attachOutput(const std::shared_ptr<Shared>& shared, int width, int height) {
        Shared& s = *shared;
        CGSize size = s.item.presentationSize;
        NSMutableDictionary* attributes = [@{(id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA)} mutableCopy];
        if (width > 0 && height > 0 && (size.width <= 0 || (width < size.width && height < size.height))) {
            attributes[(id)kCVPixelBufferWidthKey] = @(width);
            attributes[(id)kCVPixelBufferHeightKey] = @(height);
        }
        AVPlayerItemVideoOutput* output = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:attributes];
        AVPlayerItemVideoOutput* old = nil;
        {
            std::lock_guard lock(s.outputLock);
            old = s.output;
            s.output = output;
        }
        if (old) [s.item removeOutput:old];
        [s.item addOutput:output];
        if (old) {  // (the paused picture again, at the new size)
            [s.player seekToTime:s.player.currentTime toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
        }
    }

    void unload() {
        Shared& s = *shared_;
        if (!s.item) return;
        [s.item removeObserver:observer_ forKeyPath:@"status"];
        [s.item removeObserver:observer_ forKeyPath:@"duration"];
        [s.item removeObserver:observer_ forKeyPath:@"presentationSize"];
        [NSNotificationCenter.defaultCenter removeObserver:observer_ name:nil object:s.item];
        {
            std::lock_guard lock(s.outputLock);
            if (s.output) [s.item removeOutput:s.output];
            s.output = nil;
        }
        [s.player pause];
        [s.player replaceCurrentItemWithPlayerItem:nil];
        s.item = nil;
        s.opening = s.seeking = s.buffering = s.playing = false;
    }

    // On the main thread.
    static void onEvent(const std::shared_ptr<Shared>& shared, const std::string& key) {
        Shared& s = *shared;
        AVPlayerItem* item = s.item;
        if (!item) return;
        if (key == "status") {
            if (item.status == AVPlayerItemStatusReadyToPlay && s.opening) {
                // Opened: what is known of it; its first picture shown (a seek to it gives it to the output).
                s.opening = false;
                tellInfo(shared);
                [s.player seekToTime:kCMTimeZero toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
            } else if (item.status == AVPlayerItemStatusFailed) {
                fail(shared, item.error);
            }
        } else if (key == "duration" || key == "presentationSize") {
            if (!s.opening && item.status == AVPlayerItemStatusReadyToPlay) tellInfo(shared);
        } else if (key == "timeControlStatus") {
            bool held = s.player.timeControlStatus == AVPlayerTimeControlStatusWaitingToPlayAtSpecifiedRate && !s.opening && !s.seeking;
            if (held != s.buffering) {
                s.buffering = held;
                if (s.events.buffering) s.events.buffering(held);
            }
        } else if (key == "ended") {
            s.playing = false;
            if (s.events.ended) s.events.ended();
        } else if (key == "failed") {
            fail(shared, item.error);
        }
    }

    static void fail(const std::shared_ptr<Shared>& shared, NSError* error) {
        Shared& s = *shared;
        s.opening = s.seeking = false;
        if (s.failed) return;  // (one error an opening)
        s.failed = true;
        VideoPlayerError e = errorOf(error, s.uri);
        platform::log("kompoz: video: " + e.message());
        if (s.events.error) s.events.error(e);
    }

    // What is known of the media: the picture's size, the duration, the tracks' rate, bitrate and
    // kind, the sound's channels and rate, the title.
    static void tellInfo(const std::shared_ptr<Shared>& shared) {
        Shared& s = *shared;
        AVPlayerItem* item = s.item;
        Info info;
        CGSize size = item.presentationSize;
        if (size.width > 0 && size.height > 0) info.width = int(std::lround(size.width)), info.height = int(std::lround(size.height));
        double duration = CMTimeGetSeconds(item.duration);
        if (std::isfinite(duration) && duration > 0) info.duration = duration;
        for (AVPlayerItemTrack* t in item.tracks) {
            AVAssetTrack* track = t.assetTrack;
            if (!track) continue;
            CMFormatDescriptionRef format = track.formatDescriptions.count ? (__bridge CMFormatDescriptionRef)track.formatDescriptions.firstObject : nullptr;
            if ([track.mediaType isEqualToString:AVMediaTypeVideo]) {
                if (track.nominalFrameRate > 0) info.frameRate = track.nominalFrameRate;
                if (track.estimatedDataRate > 0) info.bitrate = int64_t(track.estimatedDataRate);
                if (format) {
                    FourCharCode codec = CMFormatDescriptionGetMediaSubType(format);
                    if (codec == kCMVideoCodecType_H264) info.mimeType = "video/avc";
                    else if (codec == kCMVideoCodecType_HEVC) info.mimeType = "video/hevc";
                    else {
                        char text[5] = {char(codec >> 24), char(codec >> 16), char(codec >> 8), char(codec), 0};
                        info.mimeType = std::string("video/") + text;
                    }
                }
            } else if ([track.mediaType isEqualToString:AVMediaTypeAudio] && format) {
                if (const AudioStreamBasicDescription* d = CMAudioFormatDescriptionGetStreamBasicDescription(format)) {
                    info.audioChannels = int(d->mChannelsPerFrame);
                    info.audioSampleRate = int(std::lround(d->mSampleRate));
                }
            }
        }
        for (AVMetadataItem* m in [AVMetadataItem metadataItemsFromArray:item.asset.commonMetadata withKey:AVMetadataCommonKeyTitle keySpace:AVMetadataKeySpaceCommon])
            if (m.stringValue) info.title = m.stringValue.UTF8String;
        if (s.events.info) s.events.info(info);
    }

    // On the frames' queue: a new picture, as RGBA, the main thread told once until it reads one.
    static void pull(const std::shared_ptr<Shared>& shared) {
        Shared& s = *shared;
        AVPlayerItemVideoOutput* output = nil;
        {
            std::lock_guard lock(s.outputLock);
            output = s.output;
        }
        if (!output) return;
        CMTime time = [output itemTimeForHostTime:CACurrentMediaTime()];
        if (![output hasNewPixelBufferForItemTime:time]) return;
        CVPixelBufferRef buffer = [output copyPixelBufferForItemTime:time itemTimeForDisplay:nullptr];
        if (!buffer) return;
        CVPixelBufferLockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);
        int width = int(CVPixelBufferGetWidth(buffer)), height = int(CVPixelBufferGetHeight(buffer));
        size_t stride = CVPixelBufferGetBytesPerRow(buffer);
        auto* pixels = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(buffer));
        if (pixels && width > 0 && height > 0) {
            std::lock_guard lock(s.frameLock);
            s.frame.resize(size_t(width) * size_t(height) * 4);
            for (int y = 0; y < height; ++y) {
                const uint8_t* in = pixels + size_t(y) * stride;
                uint8_t* out = s.frame.data() + size_t(y) * size_t(width) * 4;
                for (int x = 0; x < width; ++x, in += 4, out += 4) out[0] = in[2], out[1] = in[1], out[2] = in[0], out[3] = 255;
            }
            s.frameWidth = width, s.frameHeight = height;
        }
        CVPixelBufferUnlockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);
        CVBufferRelease(buffer);
        if (!s.framePosted.exchange(true))
            s.tell(
                [](Shared& s) {
                    s.framePosted = false;
                    if (s.events.frame) s.events.frame();
                },
                shared);
    }

    std::shared_ptr<Shared> shared_;
    KompozVideoObserver* observer_ = nil;
    id ticks_ = nil;
    dispatch_source_t frames_ = nil;
    int outWidth_ = 0, outHeight_ = 0;
};

} // namespace

void init() {
    detail::setVideoEngineFactory([](VideoEngine::Options, VideoEngine::Events events, std::function<void(std::function<void()>)> post)
                                      -> std::unique_ptr<VideoEngine> { return std::make_unique<AvEngine>(std::move(events), std::move(post)); });
}

} // namespace kompoz::video_av
