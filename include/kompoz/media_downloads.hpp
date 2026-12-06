#pragma once

// Offline playback (Nucleus's MediaDownloads): download stores a media on the device (a file, or an
// HLS stream with every variant, rendition and segment it references), and from then on a player
// opening the same URI plays the stored copy, network or not, until remove. Downloads outlive the
// app: the next run lists them.
//
//   val downloads by MediaDownloads.downloads.collectAsState()
//   MediaDownloads.download("https://example.com/movie.m3u8", mapOf("Authorization" to "Bearer …"))
//   val stored = downloads.firstOrNull { it.uri == uri }?.state == DownloadState.COMPLETED
//   MediaDownloads.remove(uri)
//
// The desktops: Kompoz's downloader, two at a time, into the app's data directory (a directory per
// media: Linux's $XDG_DATA_HOME/kompoz/<app>, Windows' %LOCALAPPDATA%\Kompoz\<app>, macOS'
// ~/Library/Application Support/<app>, each under media-downloads; KOMPOZ_MEDIA_DOWNLOADS names
// another); a stored file plays from its path, a stored stream from a loopback server of Kompoz's.
// DASH and Smooth Streaming manifests aren't downloaded there (as Nucleus's desktop: a failed
// download says so). Android: Media3's DownloadManager (platform/android/java-media3), DASH and
// Smooth Streaming too, the players reading its cache. The web: the page's downloader into Cache
// Storage, the list in localStorage, a stored media played from object URLs.

#include "flow.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace kompoz {

// Where a download stands (Nucleus's DownloadState): waiting for its turn, being fetched, stored
// whole (its URI plays from the device), or stopped on an error (download tries again).
enum class DownloadState { QUEUED, DOWNLOADING, COMPLETED, FAILED };

// One media kept for offline playback (Nucleus's MediaDownload), known by the URI it was downloaded
// from: the bytes stored so far, the size to store (-1 while unknown: a stream's until it
// completes), why it failed.
struct MediaDownload {
    std::string uri;
    DownloadState state = DownloadState::QUEUED;
    int64_t bytesDownloaded = 0;
    int64_t totalBytes = -1;
    std::optional<std::string> error;
    friend bool operator==(const MediaDownload&, const MediaDownload&) = default;
};

namespace detail {

// MediaDownloads.downloads: the downloads' StateFlow, whose first read lists the stored ones.
class MediaDownloadList : public StateFlow<std::vector<MediaDownload>> {
public:
    MediaDownloadList();
    std::vector<MediaDownload> value() const;
    std::vector<MediaDownload> collectAsState(CallSite site = CallSite::current()) const;
    template <class C>
    Task collect(C onValue) const {
        start();
        return StateFlow::collect(std::move(onValue));
    }
    Flow<std::vector<MediaDownload>> asFlow() const;

private:
    void start() const;
};

// One HTTP GET as the platform's client makes it (its redirects followed): the answer's status and
// headers, then its body as it comes (false from either stops it). False when the server couldn't be
// reached.
struct MediaFetchResponse {
    int status = 0;
    std::vector<std::pair<std::string, std::string>> headers;
};
using MediaFetch = std::function<bool(const std::string& url, const std::map<std::string, std::string>& headers,
                                      const std::function<bool(const MediaFetchResponse&)>& response,
                                      const std::function<bool(const uint8_t*, size_t)>& body)>;

// What Kompoz's downloader is given by the platform (the desktops' as the app starts; a test's own):
// where the downloads go, the HTTP client, and the URL a stored stream's file is served at (none: its
// path). Another directory lists its downloads anew.
struct MediaDownloadsPlatform {
    std::filesystem::path directory;
    MediaFetch fetch;
    std::function<std::string(const std::filesystem::path& file)> serve;
};
void setMediaDownloadsPlatform(MediaDownloadsPlatform platform);

// A platform's own downloader instead of Kompoz's (Android's: Media3's DownloadManager, its players
// reading the stored copy under the same URI): it is asked to list its downloads (on the first read),
// to start one and to remove one, and says its list with publishMediaDownloads (from any thread).
struct MediaDownloader {
    std::function<void()> start;
    std::function<void(const std::string& uri, const std::map<std::string, std::string>& headers)> download;
    std::function<void(const std::string& uri)> remove;
};
void setMediaDownloader(MediaDownloader downloader);
void publishMediaDownloads(std::vector<MediaDownload> downloads);

// What a player opens for `uri` when it is stored whole by Kompoz's downloader: the stored file's
// path, or the URL its stream is served at (none with a platform's own downloader).
std::optional<std::string> storedMediaUri(const std::string& uri);

// Reading and rewriting HLS playlists (Nucleus's HlsPlaylists), resolving their URLs as a browser
// would, and a URL's extension (".m4s", "" where it has none).
struct HlsReference {
    std::string uri;
    bool isPlaylist = false;  // a variant or a rendition
    friend bool operator==(const HlsReference&, const HlsReference&) = default;
};
std::vector<HlsReference> hlsReferences(const std::string& playlist);
std::string rewriteHlsPlaylist(const std::string& playlist, const std::function<std::string(const std::string&)>& replace);
std::string resolveMediaUrl(const std::string& base, const std::string& ref);
std::string mediaUrlExtension(const std::string& url);

} // namespace detail

// Offline downloads (Nucleus's MediaDownloads object).
namespace MediaDownloads {
// Every download, in progress or stored, with its progress.
extern const detail::MediaDownloadList downloads;
// Starts downloading `uri` with `headers` on its requests; returns at once. Nothing when it is
// already stored or in progress; a failed one starts over.
void download(const std::string& uri, const std::map<std::string, std::string>& headers = {});
// Stops `uri`'s download if it runs, and deletes what was stored.
void remove(const std::string& uri);
} // namespace MediaDownloads

} // namespace kompoz
