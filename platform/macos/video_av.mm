// The video player's engine on macOS (media_playback.hpp's PlaybackEngine, as Nucleus's
// MacPlaybackEngine): a session per source, each AVFoundation's AVPlayer. Its pictures come out of an
// AVPlayerItemVideoOutput (BGRA, at the surface's size), read on a queue of their own and handed
// over as RGBA; the sound keeps its pitch at other speeds (the spectral time-pitch algorithm) unless
// asked not to. The commands come on the main thread (Kompoz's UI thread), and what AVFoundation
// says (key-value observing, its notifications, its outputs' delegates) is taken there too; the
// session's listener hears it from there. The media's own tracks are its media selection groups
// (the sound's languages, the subtitles, whose text comes from a legible output), its timed ID3
// from a metadata output. Request headers go through the loopback proxy (header_proxy.hpp, its
// requests made with NSURLSession): AVPlayer sends none of an app's.

#include "video_av.hpp"

#include "../common/audio_effects.hpp"
#include "../common/header_proxy.hpp"
#include "../common/system.hpp"

#include <kompoz/media_session.hpp>
#include <kompoz/videoplayer.hpp>

#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <MediaPlayer/MediaPlayer.h>
#import <MediaToolbox/MediaToolbox.h>
#import <QuartzCore/QuartzCore.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// What AVFoundation says of a session, on the main thread: key-value observing, notifications, the
// legible and metadata outputs' delegates.
@interface KompozVideoObserver : NSObject <AVPlayerItemLegibleOutputPushDelegate, AVPlayerItemMetadataOutputPushDelegate>
- (instancetype)initWithHandler:(std::function<void(NSString*, id)>)handler;
- (void)stop;
@end

@implementation KompozVideoObserver {
    std::function<void(NSString*, id)> _handler;
}
- (instancetype)initWithHandler:(std::function<void(NSString*, id)>)handler {
    if ((self = [super init])) _handler = std::move(handler);
    return self;
}
- (void)stop {
    _handler = nullptr;
}
// (on the main thread; what arrives elsewhere goes there first)
- (void)tell:(NSString*)what with:(id)object {
    if (NSThread.isMainThread) {
        if (_handler) _handler(what, object);
        return;
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        if (self->_handler) self->_handler(what, object);
    });
}
- (void)observeValueForKeyPath:(NSString*)keyPath ofObject:(id)object change:(NSDictionary*)change context:(void*)context {
    [self tell:keyPath with:nil];
}
- (void)legibleOutput:(AVPlayerItemLegibleOutput*)output
    didOutputAttributedStrings:(NSArray<NSAttributedString*>*)strings
           nativeSampleBuffers:(NSArray*)nativeSamples
                   forItemTime:(CMTime)itemTime {
    [self tell:@"cues" with:strings];
}
- (void)metadataOutput:(AVPlayerItemMetadataOutput*)output
    didOutputTimedMetadataGroups:(NSArray<AVTimedMetadataGroup*>*)groups
             fromPlayerItemTrack:(AVPlayerItemTrack*)track {
    [self tell:@"metadata" with:groups];
}
@end

// One request of the header proxy (header_proxy.hpp), made with NSURLSession: its answer and body
// handed over as they come, on a queue of their own.
@interface KompozProxyRequest : NSObject <NSURLSessionDataDelegate>
@property(nonatomic) const std::function<bool(const kompoz::platform::ProxyResponse&)>* response;
@property(nonatomic) const std::function<bool(const uint8_t*, size_t)>* body;
@property(nonatomic) BOOL answered;
@property(nonatomic, strong) dispatch_semaphore_t done;
@end

@implementation KompozProxyRequest
- (void)URLSession:(NSURLSession*)session
              dataTask:(NSURLSessionDataTask*)task
    didReceiveResponse:(NSURLResponse*)response
     completionHandler:(void (^)(NSURLSessionResponseDisposition))completion {
    kompoz::platform::ProxyResponse r;
    if (auto* http = [response isKindOfClass:NSHTTPURLResponse.class] ? (NSHTTPURLResponse*)response : nil) {
        r.status = int(http.statusCode);
        for (NSString* name in @[@"Content-Type", @"Content-Range", @"Accept-Ranges", @"Content-Length"])
            if (NSString* value = [http valueForHTTPHeaderField:name]) r.headers.emplace_back(name.UTF8String, value.UTF8String);
    }
    self.answered = YES;
    completion((*self.response)(r) ? NSURLSessionResponseAllow : NSURLSessionResponseCancel);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)data {
    __block bool more = true;
    [data enumerateByteRangesUsingBlock:^(const void* bytes, NSRange range, BOOL* stop) {
        if (!(*self.body)(static_cast<const uint8_t*>(bytes), range.length)) more = false, *stop = YES;
    }];
    if (!more) [task cancel];
}
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error {
    dispatch_semaphore_signal(self.done);
}
@end

namespace kompoz::video_av {

// ---- The audio effects: an MTAudioProcessingTap on the item's audio mix (Nucleus's), on Core
// Audio's thread; AVFoundation applies an audio mix to file-based assets only (not HLS) ----

namespace {
struct Tap {
    std::shared_ptr<platform::AudioEffects> effects;
    double rate = 0;  // (0: not 32-bit float PCM, passed as it is)
};
void tapInit(MTAudioProcessingTapRef, void* clientInfo, void** storage) {
    *storage = new Tap{*static_cast<std::shared_ptr<platform::AudioEffects>*>(clientInfo)};
}
void tapFinalize(MTAudioProcessingTapRef tap) { delete static_cast<Tap*>(MTAudioProcessingTapGetStorage(tap)); }
void tapPrepare(MTAudioProcessingTapRef tap, CMItemCount, const AudioStreamBasicDescription* format) {
    auto* t = static_cast<Tap*>(MTAudioProcessingTapGetStorage(tap));
    bool floats = format->mFormatID == kAudioFormatLinearPCM && (format->mFormatFlags & kAudioFormatFlagIsFloat) && format->mBitsPerChannel == 32;
    t->rate = floats ? format->mSampleRate : 0;
}
void tapUnprepare(MTAudioProcessingTapRef) {}
void tapProcess(MTAudioProcessingTapRef tap, CMItemCount frames, MTAudioProcessingTapFlags, AudioBufferList* buffers, CMItemCount* framesOut,
                MTAudioProcessingTapFlags* flagsOut) {
    if (MTAudioProcessingTapGetSourceAudio(tap, frames, buffers, flagsOut, nullptr, framesOut) != noErr) return;
    auto* t = static_cast<Tap*>(MTAudioProcessingTapGetStorage(tap));
    if (t->rate <= 0 || *framesOut <= 0) return;
    int channels = 0;
    for (UInt32 b = 0; b < buffers->mNumberBuffers; ++b) channels += int(std::max<UInt32>(1, buffers->mBuffers[b].mNumberChannels));
    platform::AudioEffects& fx = *t->effects;
    fx.begin(channels, t->rate);
    double sum = 0;
    size_t samples = 0;
    int channel = 0;
    for (UInt32 b = 0; b < buffers->mNumberBuffers; ++b) {
        AudioBuffer& buffer = buffers->mBuffers[b];
        size_t stride = std::max<UInt32>(1, buffer.mNumberChannels), n = buffer.mDataByteSize / sizeof(float) / stride;
        for (size_t c = 0; c < stride; ++c, ++channel) {
            sum += fx.channel(static_cast<float*>(buffer.mData) + c, n, stride, channel);
            samples += n;
        }
    }
    fx.end(sum, samples);
}
} // namespace

// An audio mix running the effects on `track` (and `others`: a media's other sound tracks, the
// one chosen of them playing), or nil when the tap can't be made (video_av.hpp).
AVAudioMix* effectsMix(std::shared_ptr<platform::AudioEffects>& effects, AVAssetTrack* track, NSArray<AVAssetTrack*>* others) {
    MTAudioProcessingTapCallbacks callbacks = {.version = kMTAudioProcessingTapCallbacksVersion_0,
                                               .clientInfo = &effects,
                                               .init = tapInit,
                                               .finalize = tapFinalize,
                                               .prepare = tapPrepare,
                                               .unprepare = tapUnprepare,
                                               .process = tapProcess};
    NSMutableArray* inputs = [NSMutableArray array];
    NSMutableArray<AVAssetTrack*>* tracks = [NSMutableArray arrayWithObject:track];
    for (AVAssetTrack* t in others)
        if (![t isEqual:track]) [tracks addObject:t];
    for (AVAssetTrack* t in tracks) {
        MTAudioProcessingTapRef tap = nullptr;
        if (MTAudioProcessingTapCreate(kCFAllocatorDefault, &callbacks, kMTAudioProcessingTapCreationFlag_PostEffects, &tap) != noErr || !tap) return nil;
        AVMutableAudioMixInputParameters* parameters = [AVMutableAudioMixInputParameters audioMixInputParametersWithTrack:t];
        parameters.audioTapProcessor = tap;
        CFRelease(tap);
        [inputs addObject:parameters];
    }
    AVMutableAudioMix* mix = [AVMutableAudioMix audioMix];
    mix.inputParameters = inputs;
    return mix;
}

namespace {

using detail::MediaInfo;
using detail::PlaybackSession;
using detail::SessionErrorKind;
using detail::SessionListener;

bool fetchWithUrlSession(const std::string& method, const std::string& url, const std::map<std::string, std::string>& headers,
                         const std::function<bool(const platform::ProxyResponse&)>& response, const std::function<bool(const uint8_t*, size_t)>& body) {
    @autoreleasepool {
        NSURL* target = [NSURL URLWithString:@(url.c_str())];
        if (!target) return false;
        NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:target];
        request.HTTPMethod = @(method.c_str());
        request.cachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
        for (const auto& [name, value] : headers) [request setValue:@(value.c_str()) forHTTPHeaderField:@(name.c_str())];
        KompozProxyRequest* call = [[KompozProxyRequest alloc] init];
        call.response = &response;
        call.body = &body;
        call.done = dispatch_semaphore_create(0);
        NSOperationQueue* queue = [[NSOperationQueue alloc] init];
        queue.maxConcurrentOperationCount = 1;
        NSURLSession* session = [NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.ephemeralSessionConfiguration delegate:call delegateQueue:queue];
        [[session dataTaskWithRequest:request] resume];
        dispatch_semaphore_wait(call.done, DISPATCH_TIME_FOREVER);
        [session finishTasksAndInvalidate];  // (the session lets its delegate go)
        return call.answered;
    }
}

// AVFoundation's error as a kind (Nucleus's classify): the first error of the underlying chain that
// says what it is.
SessionErrorKind classify(NSError* error) {
    for (NSError* e = error; e; e = e.userInfo[NSUnderlyingErrorKey]) {
        NSInteger code = e.code;
        if ([e.domain isEqualToString:NSURLErrorDomain]) {
            switch (code) {
            // (the server answered: 404 is NSURLErrorFileDoesNotExist here; or the URL is unusable)
            case NSURLErrorFileDoesNotExist:
            case NSURLErrorBadServerResponse:
            case NSURLErrorUnsupportedURL:
            case NSURLErrorBadURL:
            case NSURLErrorNoPermissionsToReadFile:
            case NSURLErrorResourceUnavailable:
            case NSURLErrorUserAuthenticationRequired:
            case NSURLErrorFileIsDirectory: return SessionErrorKind::Source;
            default: return SessionErrorKind::Network;
            }
        }
        if ([e.domain isEqualToString:AVFoundationErrorDomain]) {
            switch (code) {
            case AVErrorFileFormatNotRecognized:
            case AVErrorFileFailedToParse:
            case AVErrorFailedToParse:
            case AVErrorNoDataCaptured:
            case AVErrorContentIsUnavailable:
            case AVErrorContentIsNotAuthorized: return SessionErrorKind::Source;
            case AVErrorDecodeFailed:
            case AVErrorDecoderNotFound:
            case AVErrorDecoderTemporarilyUnavailable:
            case AVErrorFormatUnsupported: return SessionErrorKind::Codec;
            default: break;  // (AVErrorUnknown and the like: the underlying error says more)
            }
        }
        // (CoreMedia's HTTP statuses: -12938 is a 404)
        if ([e.domain isEqualToString:NSOSStatusErrorDomain] && code <= -12930 && code >= -12949) return SessionErrorKind::Source;
    }
    return SessionErrorKind::Unknown;
}

int64_t millisDown(CMTime t) { return CMTIME_IS_NUMERIC(t) ? CMTimeConvertScale(t, 1000, kCMTimeRoundingMethod_RoundTowardZero).value : 0; }
int64_t millisUp(CMTime t) {  // (rounded up: the frame containing that millisecond is the one starting there)
    return CMTIME_IS_NUMERIC(t) ? CMTimeConvertScale(t, 1000, kCMTimeRoundingMethod_RoundAwayFromZero).value : -1;
}

// Options a user would choose: not the machine-translated subtitles the system adds.
NSArray<AVMediaSelectionOption*>* offered(AVMediaSelectionGroup* group) {
    NSMutableArray* out = [NSMutableArray array];
    for (AVMediaSelectionOption* o in group.options)
        if (![o hasMediaCharacteristic:@"public.machine-generated"]) [out addObject:o];
    return out;
}

// What the frames' queue shares with the session: the output, the latest frame, its time.
struct Frames {
    std::mutex outputLock;
    AVPlayerItemVideoOutput* output = nil;
    std::mutex frameLock;
    std::vector<uint8_t> frame;
    int frameWidth = 0, frameHeight = 0;
    std::atomic<int64_t> presented{-1}, rendered{0};
    std::shared_ptr<SessionListener> listener;
    std::atomic<bool> alive{true};
};

class AvSession final : public PlaybackSession {
public:
    AvSession(const std::string& uri, std::shared_ptr<SessionListener> listener, const std::map<std::string, std::string>& headers, bool audioOnly)
        : listener_(std::move(listener)), frames_(std::make_shared<Frames>()), audioOnly_(audioOnly) {
        frames_->listener = listener_;
        std::string source = platform::proxiedUri(uri, headers);
        NSURL* url = source.find("://") != std::string::npos ? [NSURL URLWithString:@(source.c_str())] : [NSURL fileURLWithPath:@(source.c_str())];
        if (!url) {
            fail(SessionErrorKind::Source, "Not a URL or a path: " + uri);
            return;
        }
        // (a missing file AVFoundation calls an unspecific AVErrorUnknown: said as what it is)
        if (url.isFileURL && ![NSFileManager.defaultManager fileExistsAtPath:url.path]) {
            fail(SessionErrorKind::Source, "No such file: " + std::string(url.path.UTF8String));
            return;
        }
        // (precise timing: exact durations and frame-exact seeks on every container)
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:@{AVURLAssetPreferPreciseDurationAndTimingKey: @YES}];
        item_ = [AVPlayerItem playerItemWithAsset:asset];
        item_.audioTimePitchAlgorithm = AVAudioTimePitchAlgorithmSpectral;  // (the pitch kept at other speeds)
        player_ = [AVPlayer playerWithPlayerItem:item_];
        player_.actionAtItemEnd = AVPlayerActionAtItemEndPause;  // (setLooping's)
        player_.automaticallyWaitsToMinimizeStalling = YES;
        // (the stream's default sound and no subtitles, as everywhere: not the system's languages)
        player_.appliesMediaSelectionCriteriaAutomatically = NO;
        observer_ = [[KompozVideoObserver alloc] initWithHandler:[this](NSString* what, id object) { onEvent(what, object); }];
        [item_ addObserver:observer_ forKeyPath:@"status" options:0 context:nullptr];
        [item_ addObserver:observer_ forKeyPath:@"presentationSize" options:0 context:nullptr];
        [player_ addObserver:observer_ forKeyPath:@"timeControlStatus" options:0 context:nullptr];
        NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
        KompozVideoObserver* observer = observer_;
        notes_ = @[
            [center addObserverForName:AVPlayerItemDidPlayToEndTimeNotification object:item_ queue:nil usingBlock:^(NSNotification*) {
                [observer tell:@"ended" with:nil];
            }],
            [center addObserverForName:AVPlayerItemFailedToPlayToEndTimeNotification object:item_ queue:nil usingBlock:^(NSNotification* note) {
                [observer tell:@"failed" with:note.userInfo[AVPlayerItemFailedToPlayToEndTimeErrorKey]];
            }],
            // (HLS: a segment the server refuses is only an error log entry; AVPlayer would retry it)
            [center addObserverForName:AVPlayerItemNewErrorLogEntryNotification object:item_ queue:nil usingBlock:^(NSNotification*) {
                [observer tell:@"errorLog" with:nil];
            }],
            [center addObserverForName:AVPlayerItemMediaSelectionDidChangeNotification object:item_ queue:nil usingBlock:^(NSNotification*) {
                [observer tell:@"selection" with:nil];
            }],
        ];
        // Timed ID3 of an HLS stream, as playback reaches it.
        metadataOutput_ = [[AVPlayerItemMetadataOutput alloc] initWithIdentifiers:nil];
        [metadataOutput_ setDelegate:observer_ queue:dispatch_get_main_queue()];
        [item_ addOutput:metadataOutput_];
        if (!audioOnly_) {
            attachOutput(0, 0);
            // The frames: looked for at twice the display's pace.
            std::weak_ptr<Frames> weak = frames_;
            framesQueue_ = dispatch_queue_create("kompoz.video.frames", DISPATCH_QUEUE_SERIAL);
            timer_ = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, framesQueue_);
            dispatch_source_set_timer(timer_, DISPATCH_TIME_NOW, NSEC_PER_SEC / 120, NSEC_PER_MSEC);
            dispatch_source_set_event_handler(timer_, ^{
                if (auto f = weak.lock()) pull(*f);
            });
            dispatch_resume(timer_);
        }
    }
    ~AvSession() override { release(); }

    void play() override {
        if (!player_) return;
        playing_ = true;
        player_.rate = rate_;
    }
    void pause() override {
        if (!player_) return;
        playing_ = false;
        [player_ pause];
    }
    void seekTo(int64_t positionMs) override {
        if (!player_) return;
        unsigned token = ++seekToken_;
        if (closestSync_) {
            CMTime key = closestKeyFrame(CMTimeMake(positionMs, 1000));
            // (the key frame's own time, to the millisecond: the position once landed)
            if (CMTIME_IS_NUMERIC(key)) positionMs = CMTimeConvertScale(key, 1000, kCMTimeRoundingMethod_RoundHalfAwayFromZero).value;
        }
        seekTarget_ = positionMs;
        AvSession* session = this;
        std::weak_ptr<Frames> alive = frames_;  // (the session there yet: its Frames alive)
        // (zero tolerance: the frame containing the target, or the key frame chosen above)
        [player_ seekToTime:CMTimeMake(positionMs, 1000)
              toleranceBefore:kCMTimeZero
               toleranceAfter:kCMTimeZero
            completionHandler:^(BOOL finished) {
                if (!finished) return;  // (a newer seek cancelled it: only the latest is answered)
                dispatch_async(dispatch_get_main_queue(), ^{
                    auto f = alive.lock();
                    if (!f || !f->alive || token != session->seekToken_) return;
                    session->seekTarget_ = -1;
                    session->refreshCues();
                    session->listener_->onSeekCompleted(positionMs);
                });
            }];
    }
    void setSeekMode(SeekMode mode) override { closestSync_ = mode == SeekMode::CLOSEST_SYNC; }
    bool seeksToKeyFrames() const override { return true; }
    void setVolume(float volume) override { player_.volume = volume; }
    void setRate(float rate) override {
        rate_ = rate;
        if (playing_) player_.rate = rate;  // (setting a paused AVPlayer's rate starts it)
    }
    void setPreservesPitch(bool preserves) override {
        item_.audioTimePitchAlgorithm = preserves ? AVAudioTimePitchAlgorithmSpectral : AVAudioTimePitchAlgorithmVarispeed;
    }
    void setAudioEffects(float loudnessGainDb, const std::vector<EqualizerBand>& bands) override {
        effects_->set(loudnessGainDb, bands);
        effectsWanted_ = true;  // (the tap installed on the first effect asked for)
        installEffects();
    }
    std::optional<float> outputLevelDb() const override { return effects_->levelDb(); }
    bool loopsNatively() const override { return true; }
    void setLooping(bool looping) override {
        looping_ = looping;
        player_.actionAtItemEnd = looping ? AVPlayerActionAtItemEndNone : AVPlayerActionAtItemEndPause;
    }
    void selectTrack(const std::string& id) override {
        if (!ready_ || id.size() < 3) return;
        NSInteger index = std::atoi(id.c_str() + 2);
        if (id.rfind("v:", 0) == 0) {
            if (index < 0 || index >= NSInteger(variants_.count)) return;
            if (@available(macOS 12.0, *)) {
                // (AVPlayer only lets an app cap its adaptation: at this variant's size and bit rate)
                AVAssetVariant* v = variants_[NSUInteger(index)];
                variant_ = index;
                item_.preferredMaximumResolution = v.videoAttributes.presentationSize;
                item_.preferredPeakBitRate = v.peakBitRate;
            }
        } else if (id.rfind("a:", 0) == 0) {
            if (index < 0 || index >= NSInteger(audioOptions_.count)) return;
            [item_ selectMediaOption:audioOptions_[NSUInteger(index)] inMediaSelectionGroup:audioGroup_];
        } else if (id.rfind("t:", 0) == 0) {
            if (index < 0 || index >= NSInteger(textOptions_.count)) return;
            [item_ selectMediaOption:textOptions_[NSUInteger(index)] inMediaSelectionGroup:textGroup_];
            refreshCues();
        }
        reportTracks();
    }
    void clearTrackSelection(TrackType type) override {
        if (!ready_) return;
        switch (type) {
        case TrackType::AUDIO:
            if (audioGroup_.defaultOption) [item_ selectMediaOption:audioGroup_.defaultOption inMediaSelectionGroup:audioGroup_];
            break;
        case TrackType::VIDEO:
            variant_ = -1;
            item_.preferredMaximumResolution = CGSizeZero;
            item_.preferredPeakBitRate = 0;
            break;
        case TrackType::TEXT:
            if (textGroup_) [item_ selectMediaOption:nil inMediaSelectionGroup:textGroup_];
            reportCues({});
            break;
        }
        reportTracks();
    }
    int64_t positionMs() override {
        if (seekTarget_ >= 0) return seekTarget_;
        if (!player_) return 0;
        int64_t at = millisDown(player_.currentTime);
        return at > 0 ? at : 0;
    }
    // A live stream's window (the DVR's): from the first seekable range's start to the last one's end.
    // AVPlayer's stop three target durations before the live edge, yet it seeks exactly into what it
    // has loaded past them: the window reaches the end of that too.
    std::optional<std::pair<int64_t, int64_t>> seekableMs() override {
        if (!live_ || !item_) return std::nullopt;
        NSArray<NSValue*>* ranges = item_.seekableTimeRanges;
        if (ranges.count == 0) return std::nullopt;
        int64_t start = millisUp(ranges.firstObject.CMTimeRangeValue.start), end = millisDown(CMTimeRangeGetEnd(ranges.lastObject.CMTimeRangeValue));
        for (NSValue* v in item_.loadedTimeRanges) end = std::max(end, millisDown(CMTimeRangeGetEnd(v.CMTimeRangeValue)));
        return std::pair{start, end};
    }
    std::optional<int64_t> displayedFrameMs() override {
        int64_t at = frames_->presented;
        return at >= 0 ? std::optional<int64_t>(at) : std::nullopt;
    }
    PlaybackStats stats() override {
        PlaybackStats out;
        out.renderedFrames = frames_->rendered;
        if (!item_) return out;
        CMTime now = player_.currentTime;
        for (NSValue* v in item_.loadedTimeRanges) {  // (the loaded range holding the position: how far it reaches past it)
            CMTimeRange r = v.CMTimeRangeValue;
            if (CMTimeRangeContainsTime(r, now) || CMTimeCompare(CMTimeRangeGetEnd(r), now) == 0)
                out.bufferedAheadMs = millisDown(CMTimeSubtract(CMTimeRangeGetEnd(r), now));
        }
        for (AVPlayerItemAccessLogEvent* event in item_.accessLog.events)
            if (event.numberOfDroppedVideoFrames > 0) out.droppedFrames += event.numberOfDroppedVideoFrames;
        return out;
    }
    // A new output, its frames that size (not bigger than the picture: the GPU scales up).
    void setOutputSize(int width, int height) override {
        if ((width == outWidth_ && height == outHeight_) || audioOnly_ || !item_) return;
        outWidth_ = width, outHeight_ = height;
        attachOutput(width, height);
    }
    bool lastFrame(std::vector<uint8_t>& rgba, int& width, int& height) override {
        std::lock_guard lock(frames_->frameLock);
        if (frames_->frame.empty()) return false;
        rgba = frames_->frame;
        width = frames_->frameWidth, height = frames_->frameHeight;
        return true;
    }
    void release() override {
        if (released_) return;
        released_ = true;
        frames_->alive = false;
        if (timer_) dispatch_source_cancel(timer_);
        timer_ = nil;
        if (framesQueue_) dispatch_sync(framesQueue_, ^{});  // (a frame being read finished: nothing said after release)
        [observer_ stop];
        for (id note in notes_) [NSNotificationCenter.defaultCenter removeObserver:note];
        notes_ = nil;
        if (!item_) return;
        [item_ removeObserver:observer_ forKeyPath:@"status"];
        [item_ removeObserver:observer_ forKeyPath:@"presentationSize"];
        [player_ removeObserver:observer_ forKeyPath:@"timeControlStatus"];
        [legibleOutput_ setDelegate:nil queue:nil];
        [metadataOutput_ setDelegate:nil queue:nil];
        item_.audioMix = nil;
        [player_ pause];
        [item_ cancelPendingSeeks];
        [item_.asset cancelLoading];
        {
            std::lock_guard lock(frames_->outputLock);
            if (frames_->output) [item_ removeOutput:frames_->output];
            frames_->output = nil;
        }
        [player_ replaceCurrentItemWithPlayerItem:nil];
        player_ = nil;
        item_ = nil;
    }

private:
    void fail(SessionErrorKind kind, std::string message) {
        if (failed_ || released_) return;  // (one error: what follows from it isn't said)
        failed_ = true;
        platform::log("kompoz: video: " + message);
        listener_->onError(kind, std::move(message));
    }
    void failWith(NSError* error) {
        std::string message;
        for (NSError* e = error; e; e = e.userInfo[NSUnderlyingErrorKey]) {
            if (!message.empty()) message += " / ";
            message += std::string(e.domain.UTF8String) + " " + std::to_string(e.code) + ": " + (e.localizedDescription.UTF8String ?: "");
        }
        fail(classify(error), message.empty() ? "AVFoundation failed with no error" : message);
    }

    // On the main thread.
    void onEvent(NSString* what, id object) {
        if (released_ || failed_ || !item_) return;
        std::string key = what.UTF8String;
        if (key == "status") {
            if (item_.status == AVPlayerItemStatusFailed) {
                failWith(item_.error);
            } else if (item_.status == AVPlayerItemStatusReadyToPlay && !loading_ && !ready_) {
                loading_ = true;
                // (the tracks' properties read below: loaded first)
                KompozVideoObserver* observer = observer_;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                [item_.asset loadValuesAsynchronouslyForKeys:@[@"tracks", @"duration", @"availableMediaCharacteristicsWithMediaSelectionOptions"]
                                           completionHandler:^{
                                               [observer tell:@"loaded" with:nil];
                                           }];
#pragma clang diagnostic pop
            }
        } else if (key == "loaded") {
            reportReady();
        } else if (key == "presentationSize") {
            if (!ready_ || audioOnly_) return;
            CGSize size = item_.presentationSize;
            int w = int(std::lround(size.width)), h = int(std::lround(size.height));
            if (w > 0 && h > 0 && (w != width_ || h != height_)) {
                width_ = w, height_ = h;
                listener_->onVideoSize(w, h);
                reportTracks();
            }
        } else if (key == "timeControlStatus") {
            if (!ready_) return;
            bool waiting = player_.timeControlStatus == AVPlayerTimeControlStatusWaitingToPlayAtSpecifiedRate &&
                           ![player_.reasonForWaitingToPlay isEqualToString:AVPlayerWaitingWithNoItemToPlayReason];
            if (waiting != buffering_) {
                buffering_ = waiting;
                listener_->onBuffering(waiting);
            }
        } else if (key == "ended") {
            if (!ready_) return;
            if (looping_) {  // (as near gapless as AVFoundation allows: rewound here)
                ++seekToken_;
                [player_ seekToTime:kCMTimeZero toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
                if (playing_) player_.rate = rate_;
                listener_->onLooped();
            } else {
                playing_ = false;
                listener_->onEnded();
            }
        } else if (key == "failed") {
            failWith([object isKindOfClass:NSError.class] ? (NSError*)object : item_.error);
        } else if (key == "errorLog") {
            AVPlayerItemErrorLogEvent* event = item_.errorLog.events.lastObject;
            if (!event) return;
            NSInteger status = event.errorStatusCode;
            // (an HTTP 4xx, as itself or CoreMedia's -12938..-12940: never retried)
            if ((status >= 400 && status < 500) || (status <= -12938 && status >= -12940)) {
                fail(SessionErrorKind::Source, "HTTP " + std::to_string(status) + ": " + (event.errorComment.UTF8String ?: "") + " (" +
                                                   (event.URI.UTF8String ?: "") + ")");
                [player_ pause];
            }
        } else if (key == "selection") {
            reportTracks();
        } else if (key == "cues") {
            if (!textGroup_ || ![item_.currentMediaSelection selectedMediaOptionInMediaSelectionGroup:textGroup_]) return reportCues({});
            std::vector<std::string> cues;
            for (NSAttributedString* s in (NSArray<NSAttributedString*>*)object) {
                NSString* text = [s.string stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
                if (text.length) cues.push_back(text.UTF8String);
            }
            reportCues(std::move(cues));
        } else if (key == "metadata") {
            for (AVTimedMetadataGroup* group in (NSArray<AVTimedMetadataGroup*>*)object) {
                int64_t at = millisDown(group.timeRange.start);
                for (AVMetadataItem* m in group.items) {
                    NSString* identifier = m.identifier;
                    if (![identifier hasPrefix:@"id3/"]) continue;  // (ID3 frames only: the other key spaces carry no event of the stream)
                    id info = m.extraAttributes[AVMetadataExtraAttributeInfoKey];
                    listener_->onTimedMetadata({.schemeIdUri = ID3_SCHEME,
                                                .value = [identifier substringFromIndex:4].UTF8String,
                                                .id = [info isKindOfClass:NSString.class] ? std::string([(NSString*)info UTF8String]) : std::string(),
                                                .data = m.stringValue.UTF8String ?: "",
                                                .presentationTimeMs = at});
                }
            }
        }
    }

    // What the media turned out to be: the picture's size as shown, the duration (none for a live
    // stream), the tracks' rate, bitrate and kind, the sound's channels and rate, the title.
    void reportReady() {
        if (ready_ || released_ || failed_) return;
        ready_ = true;
        AVAsset* asset = item_.asset;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        NSArray<AVAssetTrack*>* videos = [asset tracksWithMediaType:AVMediaTypeVideo];
        NSArray<AVAssetTrack*>* audios = [asset tracksWithMediaType:AVMediaTypeAudio];
        CMTime duration = asset.duration;
#pragma clang diagnostic pop
        // (HLS: the asset has no tracks; the item has those of the variant playing, and the duration)
        if (videos.count == 0 && audios.count == 0) {
            NSMutableArray<AVAssetTrack*>*v = [NSMutableArray array], *a = [NSMutableArray array];
            for (AVPlayerItemTrack* t in item_.tracks) {
                if ([t.assetTrack.mediaType isEqualToString:AVMediaTypeVideo]) [v addObject:t.assetTrack];
                if ([t.assetTrack.mediaType isEqualToString:AVMediaTypeAudio]) [a addObject:t.assetTrack];
            }
            videos = v, audios = a;
            duration = item_.duration;
        }
        live_ = CMTIME_IS_INDEFINITE(duration);
        MediaInfo info;
        info.durationMs = CMTIME_IS_NUMERIC(duration) && !live_ ? millisDown(duration) : 0;
        if (audioOnly_) {  // (the picture never decoded: the item's video tracks off)
            for (AVPlayerItemTrack* t in item_.tracks)
                if ([t.assetTrack.mediaType isEqualToString:AVMediaTypeVideo]) t.enabled = NO;
            videos = @[];
        }
        videoTrack_ = videos.firstObject;
        audioTrack_ = audios.firstObject;
        int64_t bitrate = 0;
        if (AVAssetTrack* video = videoTrack_) {
            // (the stored size through the track's rotation: a "rotate 90" landscape track is a portrait video)
            CGSize natural = video.naturalSize;
            if (natural.width <= 0 || natural.height <= 0) natural = item_.presentationSize;  // (an HLS track may not know it yet)
            CGSize shown = CGSizeApplyAffineTransform(natural, video.preferredTransform);
            width_ = int(std::lround(std::fabs(shown.width))), height_ = int(std::lround(std::fabs(shown.height)));
            if (video.nominalFrameRate > 0) info.frameRate = video.nominalFrameRate;
        }
        info.width = width_, info.height = height_;
        if (AVAssetTrack* audio = audioTrack_; audio && audio.formatDescriptions.count > 0) {
            auto format = (__bridge CMAudioFormatDescriptionRef)audio.formatDescriptions.firstObject;
            if (const AudioStreamBasicDescription* d = CMAudioFormatDescriptionGetStreamBasicDescription(format)) {
                info.audioChannels = int(d->mChannelsPerFrame);
                info.audioSampleRate = int(std::lround(d->mSampleRate));
            }
        }
        info.hasAudio = audioTrack_ != nil;
        for (AVAssetTrack* track in [videos arrayByAddingObjectsFromArray:audios])
            if (track.estimatedDataRate > 0) bitrate += int64_t(track.estimatedDataRate);
        if (bitrate > 0) info.bitrate = bitrate;
        NSURL* url = [asset isKindOfClass:AVURLAsset.class] ? ((AVURLAsset*)asset).URL : nil;
        if (@available(macOS 11.0, *)) {
            if (url.pathExtension.length)
                if (NSString* mime = [UTType typeWithFilenameExtension:url.pathExtension].preferredMIMEType) info.mimeType = mime.UTF8String;
        }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        for (AVMetadataItem* m in [AVMetadataItem metadataItemsFromArray:asset.commonMetadata withKey:AVMetadataCommonKeyTitle
                                                                keySpace:AVMetadataKeySpaceCommon])
            if (m.stringValue) info.title = m.stringValue.UTF8String;
#pragma clang diagnostic pop
        listener_->onReady(info);
        prepareTracks();
        installEffects();
        // (its first picture shown: a seek to it gives it to the output)
        if (!audioOnly_) [player_ seekToTime:kCMTimeZero toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
    }

    // The taps, once: on a file's sound tracks (the one playing processed, whichever is chosen; an
    // audio mix is applied to file-based assets only, not to an HLS stream's).
    void installEffects() {
        if (!effectsWanted_ || effectsInstalled_ || !ready_ || !audioTrack_ || variants_.count > 0 || !item_.tracks.count) return;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        NSArray<AVAssetTrack*>* audios = [item_.asset tracksWithMediaType:AVMediaTypeAudio];
#pragma clang diagnostic pop
        if (AVAudioMix* mix = effectsMix(effects_, audioTrack_, audios)) {
            item_.audioMix = mix;
            effectsInstalled_ = true;
        }
    }

    void prepareTracks() {
        AVAsset* asset = item_.asset;
        if (@available(macOS 12.0, *)) {
            if ([asset isKindOfClass:AVURLAsset.class]) {
                NSMutableArray* variants = [NSMutableArray array];
                for (AVAssetVariant* v in ((AVURLAsset*)asset).variants)
                    if (v.videoAttributes && v.videoAttributes.presentationSize.width > 0) [variants addObject:v];
                variants_ = variants;
            }
        }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        audioGroup_ = [asset mediaSelectionGroupForMediaCharacteristic:AVMediaCharacteristicAudible];
        textGroup_ = [asset mediaSelectionGroupForMediaCharacteristic:AVMediaCharacteristicLegible];
#pragma clang diagnostic pop
        audioOptions_ = offered(audioGroup_);
        textOptions_ = offered(textGroup_);
        if (audioGroup_.defaultOption) [item_ selectMediaOption:audioGroup_.defaultOption inMediaSelectionGroup:audioGroup_];
        if (textGroup_) {
            [item_ selectMediaOption:nil inMediaSelectionGroup:textGroup_];
            attachLegibleOutput();
        }
        reportTracks();
    }

    // Our cues are drawn by the surface: the player's own rendering of them suppressed.
    void attachLegibleOutput() {
        legibleOutput_ = [[AVPlayerItemLegibleOutput alloc] init];
        legibleOutput_.suppressesPlayerRendering = YES;
        [legibleOutput_ setDelegate:observer_ queue:dispatch_get_main_queue()];
        [item_ addOutput:legibleOutput_];
    }
    // A legible output delivers a cue once: after a seek back into one it already delivered, it says
    // nothing. A new output delivers the cues at the current time again.
    void refreshCues() {
        if (!legibleOutput_ || ![item_.currentMediaSelection selectedMediaOptionInMediaSelectionGroup:textGroup_]) return;
        [legibleOutput_ setDelegate:nil queue:nil];
        [item_ removeOutput:legibleOutput_];
        attachLegibleOutput();
    }
    void reportCues(std::vector<std::string> cues) {
        if (cues == reportedCues_) return;
        reportedCues_ = cues;
        listener_->onCues(std::move(cues));
    }

    // The tracks: the stream's variants (the one on screen selected while it adapts) or the file's
    // picture, the sound's options (or its track), the subtitles' options.
    void reportTracks() {
        if (!ready_ || released_ || failed_) return;
        std::vector<MediaTrack> tracks;
        auto text = [](NSString* s) { return s.length ? std::optional<std::string>(s.UTF8String) : std::nullopt; };
        if (!audioOnly_) {
            if (variants_.count > 0) {
                if (@available(macOS 12.0, *)) {
                    for (NSUInteger i = 0; i < variants_.count; ++i) {
                        AVAssetVariant* v = variants_[i];
                        CGSize size = v.videoAttributes.presentationSize;
                        int w = int(std::lround(size.width)), h = int(std::lround(size.height));
                        bool selected = variant_ >= 0 ? NSInteger(i) == variant_ : (w == width_ && h == height_);
                        tracks.emplace_back("v:" + std::to_string(i), TrackType::VIDEO, std::nullopt, std::nullopt, w, h, int(v.peakBitRate), selected);
                    }
                }
            } else if (videoTrack_) {
                tracks.emplace_back("v:0", TrackType::VIDEO, std::nullopt, text(videoTrack_.extendedLanguageTag), width_, height_,
                                    int(videoTrack_.estimatedDataRate), true);
            }
        }
        AVMediaSelection* selection = item_.currentMediaSelection;
        if (audioOptions_.count > 0) {
            AVMediaSelectionOption* chosen = [selection selectedMediaOptionInMediaSelectionGroup:audioGroup_];
            for (NSUInteger i = 0; i < audioOptions_.count; ++i) {
                AVMediaSelectionOption* o = audioOptions_[i];
                tracks.emplace_back("a:" + std::to_string(i), TrackType::AUDIO, text(o.displayName), text(o.extendedLanguageTag), 0, 0, 0, bool([o isEqual:chosen]));
            }
        } else if (audioTrack_) {
            tracks.emplace_back("a:0", TrackType::AUDIO, std::nullopt, text(audioTrack_.extendedLanguageTag), 0, 0, int(audioTrack_.estimatedDataRate), true);
        }
        if (textOptions_.count > 0) {
            AVMediaSelectionOption* chosen = [selection selectedMediaOptionInMediaSelectionGroup:textGroup_];
            for (NSUInteger i = 0; i < textOptions_.count; ++i) {
                AVMediaSelectionOption* o = textOptions_[i];
                tracks.emplace_back("t:" + std::to_string(i), TrackType::TEXT, text(o.displayName), text(o.extendedLanguageTag), 0, 0, 0, bool([o isEqual:chosen]));
            }
        }
        if (tracks == reportedTracks_) return;
        reportedTracks_ = tracks;
        listener_->onTracks(std::move(tracks));
    }

    // The key frame closest to `target` on the video track, or invalid where the track can't tell
    // (an HLS stream).
    CMTime closestKeyFrame(CMTime target) {
        AVAssetTrack* track = videoTrack_;
        if (!track || !track.canProvideSampleCursors) return kCMTimeInvalid;
        AVSampleCursor* at = [track makeSampleCursorWithPresentationTimeStamp:target];
        if (!at) return kCMTimeInvalid;
        CMTime before = kCMTimeInvalid, after = kCMTimeInvalid;
        AVSampleCursor* c = [at copy];
        for (int i = 0; i < 600; ++i) {
            if (c.currentSampleSyncInfo.sampleIsFullSync) {
                before = c.presentationTimeStamp;
                break;
            }
            if ([c stepInDecodeOrderByCount:-1] != -1) break;
        }
        c = [at copy];
        for (int i = 0; i < 600; ++i) {
            if ([c stepInDecodeOrderByCount:1] != 1) break;
            if (c.currentSampleSyncInfo.sampleIsFullSync) {
                after = c.presentationTimeStamp;
                break;
            }
        }
        if (!CMTIME_IS_NUMERIC(after)) return before;
        if (!CMTIME_IS_NUMERIC(before)) return after;
        double t = CMTimeGetSeconds(target);
        return t - CMTimeGetSeconds(before) <= CMTimeGetSeconds(after) - t ? before : after;
    }

    void attachOutput(int width, int height) {
        CGSize size = item_.presentationSize;
        NSMutableDictionary* attributes = [@{(id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA)} mutableCopy];
        if (width > 0 && height > 0 && (size.width <= 0 || (width < size.width && height < size.height))) {
            attributes[(id)kCVPixelBufferWidthKey] = @(width);
            attributes[(id)kCVPixelBufferHeightKey] = @(height);
        }
        AVPlayerItemVideoOutput* output = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:attributes];
        AVPlayerItemVideoOutput* old = nil;
        {
            std::lock_guard lock(frames_->outputLock);
            old = frames_->output;
            frames_->output = output;
        }
        if (old) [item_ removeOutput:old];
        [item_ addOutput:output];
        if (old && ready_) [player_ seekToTime:player_.currentTime toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];  // (the paused picture again, at the new size)
    }

    // On the frames' queue: a new picture, kept as RGBA, its time, said.
    static void pull(Frames& f) {
        if (!f.alive) return;
        AVPlayerItemVideoOutput* output = nil;
        {
            std::lock_guard lock(f.outputLock);
            output = f.output;
        }
        if (!output) return;
        CMTime time = [output itemTimeForHostTime:CACurrentMediaTime()];
        if (![output hasNewPixelBufferForItemTime:time]) return;
        CMTime shown = kCMTimeInvalid;
        CVPixelBufferRef buffer = [output copyPixelBufferForItemTime:time itemTimeForDisplay:&shown];
        if (!buffer) return;
        CVPixelBufferLockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);
        int width = int(CVPixelBufferGetWidth(buffer)), height = int(CVPixelBufferGetHeight(buffer));
        size_t stride = CVPixelBufferGetBytesPerRow(buffer);
        auto* pixels = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(buffer));
        bool got = pixels && width > 0 && height > 0;
        if (got) {
            std::lock_guard lock(f.frameLock);
            f.frame.resize(size_t(width) * size_t(height) * 4);
            for (int y = 0; y < height; ++y) {
                const uint8_t* in = pixels + size_t(y) * stride;
                uint8_t* out = f.frame.data() + size_t(y) * size_t(width) * 4;
                for (int x = 0; x < width; ++x, in += 4, out += 4) out[0] = in[2], out[1] = in[1], out[2] = in[0], out[3] = 255;
            }
            f.frameWidth = width, f.frameHeight = height;
        }
        CVPixelBufferUnlockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);
        CVBufferRelease(buffer);
        if (!got || !f.alive) return;
        if (CMTIME_IS_NUMERIC(shown)) f.presented = std::max<int64_t>(0, millisUp(shown));
        ++f.rendered;
        f.listener->onFrame();
    }

    std::shared_ptr<SessionListener> listener_;
    std::shared_ptr<Frames> frames_;
    std::shared_ptr<platform::AudioEffects> effects_ = std::make_shared<platform::AudioEffects>();  // (the tap keeps its own)
    bool effectsWanted_ = false, effectsInstalled_ = false;
    bool audioOnly_;
    AVPlayer* player_ = nil;
    AVPlayerItem* item_ = nil;
    KompozVideoObserver* observer_ = nil;
    NSArray* notes_ = nil;
    AVPlayerItemMetadataOutput* metadataOutput_ = nil;
    AVPlayerItemLegibleOutput* legibleOutput_ = nil;
    dispatch_source_t timer_ = nil;
    dispatch_queue_t framesQueue_ = nil;
    AVAssetTrack* videoTrack_ = nil;
    AVAssetTrack* audioTrack_ = nil;
    NSArray* variants_ = nil;
    AVMediaSelectionGroup* audioGroup_ = nil;
    AVMediaSelectionGroup* textGroup_ = nil;
    NSArray<AVMediaSelectionOption*>* audioOptions_ = nil;
    NSArray<AVMediaSelectionOption*>* textOptions_ = nil;
    NSInteger variant_ = -1;
    std::vector<MediaTrack> reportedTracks_;
    std::vector<std::string> reportedCues_;
    int width_ = 0, height_ = 0, outWidth_ = 0, outHeight_ = 0;
    bool released_ = false, failed_ = false, loading_ = false, ready_ = false, live_ = false;
    bool playing_ = false, buffering_ = false, looping_ = false, closestSync_ = false;
    float rate_ = 1;
    unsigned seekToken_ = 0;
    int64_t seekTarget_ = -1;
};

class AvEngine final : public detail::PlaybackEngine {
public:
    explicit AvEngine(bool audioOnly) : audioOnly_(audioOnly) {}
    std::unique_ptr<PlaybackSession> open(const std::string& uri, std::shared_ptr<SessionListener> listener,
                                          const std::map<std::string, std::string>& headers) override {
        return std::make_unique<AvSession>(uri, std::move(listener), headers, audioOnly_);
    }
    std::optional<std::string> assetUri(const std::string& fileName) override { return platform::programDirectory() + fileName; }

private:
    bool audioOnly_;
};

} // namespace

namespace {

// loadVideoThumbnail's frame: an AVAssetImageGenerator of its own with no time tolerance (the frame
// containing the time), its track's transform applied, its picture as RGBA; a time past the end, the
// last frame's (its duration loaded first). `done` from AVFoundation's queues.
void grabFrame(const std::string& uri, int64_t positionMs, int maxSize, const std::map<std::string, std::string>& headers,
               std::function<void(std::optional<detail::VideoFrame>)> done) {
    std::string source = platform::proxiedUri(uri, headers);
    NSURL* url = source.find("://") != std::string::npos ? [NSURL URLWithString:@(source.c_str())] : [NSURL fileURLWithPath:@(source.c_str())];
    if (!url || (url.isFileURL && ![[NSFileManager defaultManager] fileExistsAtPath:url.path])) return done(std::nullopt);
    AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
    auto shared = std::make_shared<std::function<void(std::optional<detail::VideoFrame>)>>(std::move(done));
    [asset loadValuesAsynchronouslyForKeys:@[ @"duration", @"tracks" ]
                         completionHandler:^{
                           NSError* error = nil;
                           if ([asset statusOfValueForKey:@"duration" error:&error] != AVKeyValueStatusLoaded) return (*shared)(std::nullopt);
                           CMTime at = CMTimeMake(positionMs, 1000);
                           CMTime duration = asset.duration;
                           if (CMTIME_IS_NUMERIC(duration) && CMTimeCompare(at, duration) >= 0)
                               at = CMTimeSubtract(duration, CMTimeMake(1, 1000));
                           AVAssetImageGenerator* generator = [AVAssetImageGenerator assetImageGeneratorWithAsset:asset];
                           generator.requestedTimeToleranceBefore = kCMTimeZero;
                           generator.requestedTimeToleranceAfter = kCMTimeZero;
                           generator.appliesPreferredTrackTransform = YES;
                           generator.maximumSize = CGSizeMake(maxSize, maxSize);
                           [generator generateCGImagesAsynchronouslyForTimes:@[ [NSValue valueWithCMTime:at] ]
                                                           completionHandler:^(CMTime, CGImageRef image, CMTime, AVAssetImageGeneratorResult result, NSError*) {
                                                             if (result != AVAssetImageGeneratorSucceeded || !image) return (*shared)(std::nullopt);
                                                             int w = int(CGImageGetWidth(image)), h = int(CGImageGetHeight(image));
                                                             detail::VideoFrame f{std::vector<uint8_t>(size_t(w) * size_t(h) * 4), w, h};
                                                             // (in the picture's own color space: its values as decoded, as the
                                                             // player's frames and the other platforms' thumbnails; no conversion)
                                                             CGColorSpaceRef own = CGImageGetColorSpace(image);
                                                             CGColorSpaceRef space = own && CGColorSpaceGetModel(own) == kCGColorSpaceModelRGB
                                                                                         ? CGColorSpaceRetain(own)
                                                                                         : CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
                                                             CGContextRef context = CGBitmapContextCreate(f.rgba.data(), size_t(w), size_t(h), 8, size_t(w) * 4, space,
                                                                                                          kCGImageAlphaNoneSkipLast | kCGBitmapByteOrder32Big);
                                                             CGColorSpaceRelease(space);
                                                             if (!context) return (*shared)(std::nullopt);
                                                             CGContextDrawImage(context, CGRectMake(0, 0, w, h), image);
                                                             CGContextRelease(context);
                                                             for (size_t i = 3; i < f.rgba.size(); i += 4) f.rgba[i] = 255;
                                                             (*shared)(std::move(f));
                                                             (void)generator;  // (kept until it is done)
                                                           }];
                         }];
}

// The system's media controls on macOS (Nucleus's Now Playing): MPNowPlayingInfoCenter shows the
// state (its artwork fetched once, off the main thread), MPRemoteCommandCenter's commands (the media
// keys, Control Center, a headset) go to the session; one for the app: the latest one started.
class MacMediaSession final : public PlatformMediaSession {
public:
    MacMediaSession() {
        static int next = 0;
        id_ = ++next;
    }
    ~MacMediaSession() override { release(); }

    void start(std::function<void(SessionCommand)> onCommand) override {
        if (released_) return;
        current() = id_;
        auto send = std::make_shared<std::function<void(SessionCommand)>>(std::move(onCommand));
        int mine = id_;
        MPRemoteCommandCenter* center = [MPRemoteCommandCenter sharedCommandCenter];
        auto on = [&](MPRemoteCommand* command, std::function<std::optional<SessionCommand>(MPRemoteCommandEvent*)> make) {
            command.enabled = YES;
            id token = [command addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent* event) {
              if (current() != mine) return MPRemoteCommandHandlerStatusCommandFailed;
              std::optional<SessionCommand> c = make(event);
              if (!c) return MPRemoteCommandHandlerStatusCommandFailed;
              (*send)(*c);
              return MPRemoteCommandHandlerStatusSuccess;
            }];
            targets_.push_back({command, token});
        };
        on(center.playCommand, [](MPRemoteCommandEvent*) { return SessionCommand::Play{}; });
        on(center.pauseCommand, [](MPRemoteCommandEvent*) { return SessionCommand::Pause{}; });
        on(center.togglePlayPauseCommand, [](MPRemoteCommandEvent*) { return SessionCommand::Toggle{}; });
        on(center.stopCommand, [](MPRemoteCommandEvent*) { return SessionCommand::Stop{}; });
        on(center.nextTrackCommand, [](MPRemoteCommandEvent*) { return SessionCommand::Next{}; });
        on(center.previousTrackCommand, [](MPRemoteCommandEvent*) { return SessionCommand::Previous{}; });
        on(center.changePlaybackPositionCommand, [](MPRemoteCommandEvent* e) -> std::optional<SessionCommand> {
            if (![e isKindOfClass:[MPChangePlaybackPositionCommandEvent class]]) return std::nullopt;
            return SessionCommand::SeekTo{int64_t(std::llround(((MPChangePlaybackPositionCommandEvent*)e).positionTime * 1000))};
        });
        center.skipForwardCommand.preferredIntervals = @[ @15 ];
        center.skipBackwardCommand.preferredIntervals = @[ @15 ];
        on(center.skipForwardCommand, [](MPRemoteCommandEvent* e) -> std::optional<SessionCommand> {
            if (![e isKindOfClass:[MPSkipIntervalCommandEvent class]]) return std::nullopt;
            return SessionCommand::SeekBy{int64_t(std::llround(((MPSkipIntervalCommandEvent*)e).interval * 1000))};
        });
        on(center.skipBackwardCommand, [](MPRemoteCommandEvent* e) -> std::optional<SessionCommand> {
            if (![e isKindOfClass:[MPSkipIntervalCommandEvent class]]) return std::nullopt;
            return SessionCommand::SeekBy{-int64_t(std::llround(((MPSkipIntervalCommandEvent*)e).interval * 1000))};
        });
    }

    void update(const SessionState& s) override {
        if (released_ || current() != id_) return;
        NSMutableDictionary* info = [NSMutableDictionary dictionary];
        if (s.title) info[MPMediaItemPropertyTitle] = @(s.title->c_str());
        if (s.artist) info[MPMediaItemPropertyArtist] = @(s.artist->c_str());
        if (s.durationMs > 0) info[MPMediaItemPropertyPlaybackDuration] = @(double(s.durationMs) / 1000);
        info[MPNowPlayingInfoPropertyElapsedPlaybackTime] = @(double(s.positionMs) / 1000);
        info[MPNowPlayingInfoPropertyPlaybackRate] = @(s.playing ? 1.0 : 0.0);
        if (artwork_ && s.artworkUri == artworkUri_) info[MPMediaItemPropertyArtwork] = artwork_;
        MPNowPlayingInfoCenter* center = [MPNowPlayingInfoCenter defaultCenter];
        center.nowPlayingInfo = info;
        center.playbackState = s.playing ? MPNowPlayingPlaybackStatePlaying : MPNowPlayingPlaybackStatePaused;
        MPRemoteCommandCenter* commands = [MPRemoteCommandCenter sharedCommandCenter];
        commands.nextTrackCommand.enabled = s.hasNext;
        commands.previousTrackCommand.enabled = s.hasPrevious;
        last_ = s;
        if (s.artworkUri != artworkUri_) fetchArtwork(s.artworkUri);
    }

    void release() override {
        if (released_) return;
        released_ = true;
        for (auto& [command, token] : targets_) [command removeTarget:token];
        targets_.clear();
        if (current() != id_) return;
        current() = 0;
        MPNowPlayingInfoCenter* center = [MPNowPlayingInfoCenter defaultCenter];
        center.nowPlayingInfo = nil;
        center.playbackState = MPNowPlayingPlaybackStateStopped;
    }

private:
    static int& current() {
        static int id = 0;
        return id;
    }
    // The picture at `uri` (a URL or a path) read on a queue of the system's, shown with the next state.
    void fetchArtwork(const std::optional<std::string>& uri) {
        artworkUri_ = uri;
        artwork_ = nil;
        if (!uri) return;
        NSString* text = @(uri->c_str());
        NSURL* url = [text containsString:@"://"] ? [NSURL URLWithString:text] : [NSURL fileURLWithPath:text];
        if (!url) return;
        std::weak_ptr<bool> alive = alive_;
        std::string wanted = *uri;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
          NSData* data = [NSData dataWithContentsOfURL:url];
          NSImage* image = data ? [[NSImage alloc] initWithData:data] : nil;
          if (!image) return;
          dispatch_async(dispatch_get_main_queue(), ^{
            if (alive.expired() || released_ || artworkUri_ != wanted) return;
            artwork_ = [[MPMediaItemArtwork alloc] initWithBoundsSize:image.size requestHandler:^NSImage*(CGSize) { return image; }];
            update(last_);
          });
        });
    }

    int id_ = 0;
    bool released_ = false;
    std::vector<std::pair<MPRemoteCommand*, id>> targets_;
    SessionState last_;
    std::optional<std::string> artworkUri_;
    MPMediaItemArtwork* artwork_ = nil;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace

void init() {
    platform::setProxyFetch(fetchWithUrlSession);
    detail::setPlaybackEngineFactory(
        [](detail::PlaybackOptions options) -> std::unique_ptr<detail::PlaybackEngine> { return std::make_unique<AvEngine>(options.audioOnly); });
    detail::setVideoFrameGrabber(grabFrame);
    detail::setPlatformMediaSessionFactory([] { return std::make_shared<MacMediaSession>(); });
}

} // namespace kompoz::video_av
