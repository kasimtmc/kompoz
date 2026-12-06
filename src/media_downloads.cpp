// Offline downloads (media_downloads.hpp): Kompoz's downloader (Nucleus's desktop one), each media
// in a directory of its own named after its URI, fetched into "<id>.part" and moved to "<id>" once
// whole; "download.properties" in it says what it is.

#include <kompoz/media_downloads.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <fstream>
#include <mutex>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace kompoz {

namespace fs = std::filesystem;

namespace detail {

namespace {

std::string pathOf(const std::string& url) {
    std::string s = url.substr(0, url.find('#'));
    return s.substr(0, s.find('?'));
}

bool endsWithNoCase(const std::string& s, const std::string& end) {
    if (s.size() < end.size()) return false;
    for (size_t i = 0; i < end.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(s[s.size() - end.size() + i])) != end[i]) return false;
    return true;
}

std::string trim(const std::string& s) {
    size_t from = s.find_first_not_of(" \t\r\n\f\v");
    if (from == std::string::npos) return {};
    return s.substr(from, s.find_last_not_of(" \t\r\n\f\v") - from + 1);
}

// The lines as Kotlin's lines() gives them (\n, \r\n or \r ending each).
std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::string line;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\n' || text[i] == '\r') {
            out.push_back(std::move(line));
            line.clear();
            if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
        } else {
            line += text[i];
        }
    }
    out.push_back(std::move(line));
    return out;
}

// `path` without "." and ".." segments, its query kept.
std::string normalize(const std::string& path) {
    size_t q = path.find('?');
    std::string query = q == std::string::npos || q + 1 == path.size() ? std::string() : path.substr(q);
    std::string bare = path.substr(0, q);
    std::vector<std::string> out;
    size_t at = 0;
    while (at <= bare.size()) {
        size_t slash = bare.find('/', at);
        std::string part = bare.substr(at, slash == std::string::npos ? std::string::npos : slash - at);
        if (part == "..") {
            if (!out.empty()) out.pop_back();
        } else if (!part.empty() && part != ".") {
            out.push_back(part);
        }
        if (slash == std::string::npos) break;
        at = slash + 1;
    }
    std::string joined;
    for (size_t i = 0; i < out.size(); ++i) joined += (i ? "/" : "") + out[i];
    return "/" + joined + (!bare.empty() && bare.back() == '/' ? "/" : "") + query;
}

const std::regex& uriAttribute() {
    static const std::regex r("URI=\"([^\"]*)\"");
    return r;
}

bool startsWith(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

// Keys a platform resolves itself (FairPlay's skd:) and inline data aren't fetched.
bool isStorable(const std::string& uri) { return !startsWith(uri, "skd:") && !startsWith(uri, "data:"); }

bool isHlsPlaylist(const std::string& uri) { return endsWithNoCase(pathOf(uri), ".m3u8"); }

// A DASH or Smooth Streaming manifest: their segments aren't crawled by Kompoz's downloader.
bool isUnstorableStream(const std::string& uri) {
    std::string path = pathOf(uri);
    std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    static const std::regex smooth(R"(.*\.isml?(/manifest(\(.+\))?)?)");
    return endsWithNoCase(path, ".mpd") || std::regex_match(path, smooth);
}

} // namespace

std::string resolveMediaUrl(const std::string& base, const std::string& ref) {
    static const std::regex scheme("^[a-zA-Z][a-zA-Z0-9+.-]*:");
    if (std::regex_search(ref, scheme)) return ref;
    // An absolute base has an origin; a path-only one ("/fixtures/x.m3u8") has none.
    size_t schemeEnd = base.find("://");
    std::string origin;
    if (schemeEnd != std::string::npos) {
        size_t slash = base.find('/', schemeEnd + 3);
        origin = base.substr(0, slash == std::string::npos ? base.size() : slash);
    }
    if (startsWith(ref, "//")) return schemeEnd == std::string::npos ? ref : base.substr(0, schemeEnd + 1) + ref;
    if (startsWith(ref, "/")) return origin + normalize(ref);
    std::string basePath = pathOf(base).substr(origin.size());
    size_t last = basePath.rfind('/');
    basePath = last == std::string::npos ? std::string() : basePath.substr(0, last);
    return origin + normalize(basePath + "/" + ref);
}

std::string mediaUrlExtension(const std::string& url) {
    std::string path = pathOf(url);
    std::string segment = path.substr(path.rfind('/') == std::string::npos ? 0 : path.rfind('/') + 1);
    size_t dot = segment.rfind('.');
    if (dot == std::string::npos) return {};
    std::string ext = segment.substr(dot);
    if (ext.size() < 2 || ext.size() > 6) return {};
    for (size_t i = 1; i < ext.size(); ++i) {
        if (!std::isalnum(static_cast<unsigned char>(ext[i]))) return {};
        ext[i] = char(std::tolower(static_cast<unsigned char>(ext[i])));
    }
    return ext;
}

std::vector<HlsReference> hlsReferences(const std::string& playlist) {
    // Tags whose URI names another playlist, and those naming a resource to store.
    static const char* playlistTags[] = {"#EXT-X-MEDIA:", "#EXT-X-I-FRAME-STREAM-INF:"};
    static const char* resourceTags[] = {"#EXT-X-MAP:", "#EXT-X-KEY:", "#EXT-X-SESSION-KEY:"};
    std::vector<HlsReference> out;
    bool variantNext = false;
    for (const std::string& raw : lines(playlist)) {
        std::string line = trim(raw);
        if (line.empty()) continue;
        if (startsWith(line, "#EXT-X-STREAM-INF")) {
            variantNext = true;
        } else if (line[0] == '#') {
            std::smatch m;
            if (!std::regex_search(line, m, uriAttribute()) || !isStorable(m[1].str())) continue;
            if (std::any_of(std::begin(playlistTags), std::end(playlistTags), [&](const char* t) { return startsWith(line, t); }))
                out.push_back({m[1].str(), true});
            else if (std::any_of(std::begin(resourceTags), std::end(resourceTags), [&](const char* t) { return startsWith(line, t); }))
                out.push_back({m[1].str(), false});
        } else {
            out.push_back({line, variantNext || isHlsPlaylist(line)});
            variantNext = false;
        }
    }
    return out;
}

std::string rewriteHlsPlaylist(const std::string& playlist, const std::function<std::string(const std::string&)>& replace) {
    std::string out;
    bool first = true;
    for (const std::string& raw : lines(playlist)) {
        if (!first) out += '\n';
        first = false;
        std::string line = trim(raw);
        if (line.empty()) {
            out += raw;
        } else if (line[0] == '#') {
            std::string rest = raw;
            std::smatch m;
            while (std::regex_search(rest, m, uriAttribute())) {
                out += m.prefix().str() + "URI=\"" + replace(m[1].str()) + "\"";
                rest = m.suffix().str();
            }
            out += rest;
        } else {
            out += replace(line);
        }
    }
    return out;
}

} // namespace detail

namespace {

using detail::MediaDownloadsPlatform;

constexpr const char* kMeta = "download.properties";
constexpr const char* kEntryPlaylist = "index.m3u8";  // what a stored HLS stream plays from

struct Cancelled {};

// One download's run: what it fetches with, whether it was removed, whether its worker is done with
// its directory (a later download of the same URI waits for that).
struct DownloadJob {
    std::string uri;
    std::map<std::string, std::string> headers;
    std::atomic<bool> cancelled{false};
    bool finished = false;  // (guarded by the store's mutex)
    std::shared_ptr<DownloadJob> previous;
    std::chrono::steady_clock::time_point lastReport{};
};

struct Store {
    std::mutex mutex;
    std::condition_variable changed;  // a job queued or finished
    MediaDownloadsPlatform platform;
    detail::MediaDownloader downloader;  // (a platform's own: everything goes to it)
    bool downloaderStarted = false;
    bool scanned = false;
    std::deque<std::shared_ptr<DownloadJob>> queue;
    std::map<std::string, std::shared_ptr<DownloadJob>> jobs;  // each URI's latest
    int workers = 0;
    MutableStateFlow<std::vector<MediaDownload>> state{{}};
};
Store& store() {
    static auto* s = new Store;  // (for the process: its workers outlive main)
    return *s;
}

// A media's directory name: its URI's FNV-1a, so the same URI always lands in the same place.
std::string idOf(const std::string& uri) {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : uri) {
        h ^= c;
        h *= 1099511628211ull;
    }
    char out[17];
    std::snprintf(out, sizeof out, "%016llx", static_cast<unsigned long long>(h));
    return out;
}

std::map<std::string, std::string> readMeta(const fs::path& dir) {
    std::map<std::string, std::string> meta;
    std::ifstream in(dir / kMeta, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();  // (a file written in text mode on Windows)
        if (size_t eq = line.find('='); eq != std::string::npos) meta[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return meta;
}

void writeMeta(const fs::path& dir, const MediaDownload& d, const std::string& entry = {}) {
    auto oneLine = [](std::string s) {
        std::replace(s.begin(), s.end(), '\n', ' ');
        std::replace(s.begin(), s.end(), '\r', ' ');
        return s;
    };
    const char* states[] = {"QUEUED", "DOWNLOADING", "COMPLETED", "FAILED"};
    std::ofstream out(dir / kMeta, std::ios::binary | std::ios::trunc);
    out << "uri=" << oneLine(d.uri) << "\nstate=" << states[int(d.state)] << "\nbytes=" << d.bytesDownloaded << "\ntotal=" << d.totalBytes << "\n";
    if (d.error) out << "error=" << oneLine(*d.error) << "\n";
    if (!entry.empty()) out << "entry=" << entry << "\n";
}

int64_t number(const std::map<std::string, std::string>& meta, const char* key, int64_t otherwise) {
    auto it = meta.find(key);
    if (it == meta.end()) return otherwise;
    try {
        return std::stoll(it->second);
    } catch (...) {
        return otherwise;
    }
}

// (under the mutex) `d` in the list: where it was, or at the end.
void put(Store& s, const MediaDownload& d) {
    s.state.update([&](const std::vector<MediaDownload>& list) {
        std::vector<MediaDownload> next = list;
        auto it = std::find_if(next.begin(), next.end(), [&](const MediaDownload& m) { return m.uri == d.uri; });
        if (it == next.end()) next.push_back(d);
        else *it = d;
        return next;
    });
}

// (under the mutex) The downloads of earlier runs: stored ones whole, the rest failed (one the app
// quit during is not running any more: its ".part" goes).
void scan(Store& s) {
    if (s.scanned) return;
    s.scanned = true;
    std::vector<MediaDownload> found;
    std::error_code ec;
    if (s.platform.directory.empty()) return s.state.setValue({});
    for (const auto& entry : fs::directory_iterator(s.platform.directory, ec)) {
        fs::path dir = entry.path();
        std::string name = dir.filename().string();
        auto meta = readMeta(dir);
        if (name.size() > 5 && name.ends_with(".part")) {
            if (meta.count("uri")) {
                fs::path whole = s.platform.directory / idOf(meta["uri"]);
                fs::remove_all(whole, ec);
                fs::create_directories(whole, ec);
                MediaDownload failed{meta["uri"], DownloadState::FAILED, 0, -1, "interrupted"};
                writeMeta(whole, failed);
                found.push_back(failed);
            }
            fs::remove_all(dir, ec);
            continue;
        }
        if (!meta.count("uri")) continue;
        bool stored = meta["state"] == "COMPLETED";
        MediaDownload d{meta["uri"], stored ? DownloadState::COMPLETED : DownloadState::FAILED, number(meta, "bytes", 0), number(meta, "total", -1)};
        if (!stored) d.error = meta.count("error") ? meta["error"] : "interrupted";
        found.push_back(std::move(d));
    }
    std::sort(found.begin(), found.end(), [](const MediaDownload& a, const MediaDownload& b) { return a.uri < b.uri; });
    s.state.setValue(std::move(found));
}

// (under the mutex) Whether `job` is still its URI's download, not removed.
bool current(Store& s, const std::shared_ptr<DownloadJob>& job) {
    auto it = s.jobs.find(job->uri);
    return !job->cancelled && it != s.jobs.end() && it->second == job;
}

// Its progress said, at most every 50 ms.
void progress(const std::shared_ptr<DownloadJob>& job, int64_t bytes, int64_t total) {
    auto now = std::chrono::steady_clock::now();
    if (now - job->lastReport < std::chrono::milliseconds(50)) return;
    job->lastReport = now;
    Store& s = store();
    std::lock_guard lock(s.mutex);
    if (current(s, job)) put(s, {job->uri, DownloadState::DOWNLOADING, bytes, total});
}

// Fetching into a download's directory.
struct Fetcher {
    std::shared_ptr<DownloadJob> job;
    detail::MediaFetch fetch;
    fs::path dir;

    // `url` into `sink`; Content-Length to `onTotal`. Throws on an HTTP error, the server out of
    // reach, or the download removed.
    void get(const std::string& url, const std::function<void(const uint8_t*, size_t)>& sink, const std::function<void(int64_t)>& onTotal) {
        int status = 0;
        bool reached = fetch(
            url, job->headers,
            [&](const detail::MediaFetchResponse& r) {
                status = r.status;
                if (status < 200 || status > 299) return false;
                for (const auto& [name, value] : r.headers) {
                    std::string n = name;
                    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return char(std::tolower(c)); });
                    if (n == "content-length" && onTotal) {
                        try {
                            onTotal(std::stoll(value));
                        } catch (...) {
                        }
                    }
                }
                return !job->cancelled.load();
            },
            [&](const uint8_t* data, size_t size) {
                if (job->cancelled) return false;
                sink(data, size);
                return true;
            });
        if (job->cancelled) throw Cancelled{};
        if (!reached && status == 0) throw std::runtime_error("couldn't reach " + url);
        if (status < 200 || status > 299) throw std::runtime_error("HTTP " + std::to_string(status) + " for " + url);
    }

    std::string text(const std::string& url) {
        std::string out;
        get(url, [&](const uint8_t* data, size_t size) { out.append(reinterpret_cast<const char*>(data), size); }, nullptr);
        return out;
    }

    // `url` stored as `name`; `onBytes` gets the count as it comes. Returns the bytes stored.
    int64_t save(const std::string& url, const std::string& name, const std::function<void(int64_t)>& onBytes,
                 const std::function<void(int64_t)>& onTotal = nullptr) {
        std::ofstream out(dir / fs::path(std::u8string(name.begin(), name.end())), std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("couldn't write " + name);
        int64_t stored = 0;
        get(
            url,
            [&](const uint8_t* data, size_t size) {
                out.write(reinterpret_cast<const char*>(data), std::streamsize(size));
                stored += int64_t(size);
                onBytes(stored);
            },
            onTotal);
        if (!out.flush()) throw std::runtime_error("couldn't write " + name);
        return stored;
    }

    void saveText(const std::string& name, const std::string& text) {
        std::ofstream out(dir / fs::path(std::u8string(name.begin(), name.end())), std::ios::binary | std::ios::trunc);
        if (!(out << text) || !out.flush()) throw std::runtime_error("couldn't write " + name);
    }

    // The media: a file as one entry; an HLS playlist with everything it references, each playlist
    // rewritten to the local names (p<n>.m3u8, r<n><ext>) so the stored copy plays from its own
    // directory. Returns the entry's name.
    std::string media() {
        const std::string& uri = job->uri;
        if (detail::isUnstorableStream(uri)) throw std::runtime_error("DASH and Smooth Streaming downloads need the platform's downloader (Android's)");
        if (!detail::isHlsPlaylist(uri)) {
            std::string name = "media" + detail::mediaUrlExtension(uri);
            int64_t total = -1;
            save(uri, name, [&](int64_t bytes) { progress(job, bytes, total); }, [&](int64_t t) { total = t; });
            return name;
        }
        int counter = 0;
        int64_t stored = 0;
        std::function<void(const std::string&, const std::string&)> playlist = [&](const std::string& url, const std::string& name) {
            std::string text = this->text(url);
            std::map<std::string, std::string> names;
            for (const detail::HlsReference& ref : detail::hlsReferences(text)) {
                if (names.count(ref.uri)) continue;
                std::string absolute = detail::resolveMediaUrl(url, ref.uri);
                std::string local = ref.isPlaylist ? "p" + std::to_string(++counter) + ".m3u8"
                                                   : "r" + std::to_string(++counter) + detail::mediaUrlExtension(absolute);
                names[ref.uri] = local;
                if (ref.isPlaylist) {
                    playlist(absolute, local);
                } else {
                    int64_t before = stored;
                    stored += save(absolute, local, [&](int64_t bytes) { progress(job, before + bytes, -1); });
                }
            }
            saveText(name, detail::rewriteHlsPlaylist(text, [&](const std::string& u) {
                auto it = names.find(u);
                return it == names.end() ? u : it->second;
            }));
        };
        playlist(uri, kEntryPlaylist);
        return kEntryPlaylist;
    }
};

int64_t storedBytes(const fs::path& dir) {
    int64_t bytes = 0;
    std::error_code ec;
    for (const auto& entry : fs::recursive_directory_iterator(dir, ec))
        if (entry.is_regular_file(ec) && entry.path().filename() != kMeta) bytes += int64_t(entry.file_size(ec));
    return bytes;
}

void run(const std::shared_ptr<DownloadJob>& job) {
    Store& s = store();
    fs::path root, part, whole;
    detail::MediaFetch fetch;
    {
        std::lock_guard lock(s.mutex);
        if (!current(s, job)) return;
        root = s.platform.directory;
        fetch = s.platform.fetch;
        part = root / (idOf(job->uri) + ".part");
        whole = root / idOf(job->uri);
        put(s, {job->uri, DownloadState::DOWNLOADING});
    }
    std::error_code ec;
    std::optional<std::string> error;
    std::string entry;
    if (!fetch || root.empty()) {
        error = "Media downloads aren't available on this platform";
    } else {
        fs::remove_all(part, ec);
        fs::create_directories(part, ec);
        writeMeta(part, {job->uri, DownloadState::DOWNLOADING});
        try {
            entry = Fetcher{job, fetch, part}.media();
        } catch (const Cancelled&) {
        } catch (const std::exception& e) {
            error = e.what();
        }
    }
    std::lock_guard lock(s.mutex);
    if (!current(s, job)) {  // (removed meanwhile: nothing of it stays)
        fs::remove_all(part, ec);
        return;
    }
    if (!error) {
        int64_t bytes = storedBytes(part);
        writeMeta(part, {job->uri, DownloadState::COMPLETED, bytes, bytes}, entry);
        fs::remove_all(whole, ec);
        fs::rename(part, whole, ec);
        if (ec) error = "couldn't store the download: " + ec.message();
        else put(s, {job->uri, DownloadState::COMPLETED, bytes, bytes});
    }
    if (error) {
        fs::remove_all(part, ec);
        MediaDownload failed{job->uri, DownloadState::FAILED, 0, -1, *error};
        if (!root.empty()) {
            fs::create_directories(whole, ec);
            writeMeta(whole, failed);
        }
        put(s, failed);
    }
}

void work() {
    Store& s = store();
    while (true) {
        std::shared_ptr<DownloadJob> job;
        {
            std::unique_lock lock(s.mutex);
            s.changed.wait(lock, [&] { return !s.queue.empty(); });
            job = s.queue.front();
            s.queue.pop_front();
            // (the same URI's earlier download still leaving its directory)
            if (job->previous) s.changed.wait(lock, [&] { return job->previous->finished; });
            job->previous.reset();
        }
        run(job);
        {
            std::lock_guard lock(s.mutex);
            job->finished = true;
            if (auto it = s.jobs.find(job->uri); it != s.jobs.end() && it->second == job) s.jobs.erase(it);
        }
        s.changed.notify_all();
    }
}

} // namespace

namespace detail {

MediaDownloadList::MediaDownloadList() : StateFlow(static_cast<const StateFlow<std::vector<MediaDownload>>&>(store().state)) {}

void MediaDownloadList::start() const {
    Store& s = store();
    std::function<void()> own;
    {
        std::lock_guard lock(s.mutex);
        if (!s.downloader.start) return scan(s);
        if (!s.downloaderStarted) own = s.downloader.start;
        s.downloaderStarted = true;
    }
    if (own) own();  // (outside the lock: it may publish at once)
}

std::vector<MediaDownload> MediaDownloadList::value() const {
    start();
    return StateFlow::value();
}

std::vector<MediaDownload> MediaDownloadList::collectAsState(CallSite site) const {
    start();
    return StateFlow::collectAsState(site);
}

Flow<std::vector<MediaDownload>> MediaDownloadList::asFlow() const {
    start();
    return StateFlow::asFlow();
}

void setMediaDownloadsPlatform(MediaDownloadsPlatform platform) {
    Store& s = store();
    std::lock_guard lock(s.mutex);
    bool moved = platform.directory != s.platform.directory;
    s.platform = std::move(platform);
    if (moved) s.scanned = false;
    if (moved && !s.platform.directory.empty()) {
        std::error_code ec;
        fs::create_directories(s.platform.directory, ec);
    }
}

void setMediaDownloader(MediaDownloader downloader) {
    Store& s = store();
    std::lock_guard lock(s.mutex);
    s.downloader = std::move(downloader);
    s.downloaderStarted = false;
}

void publishMediaDownloads(std::vector<MediaDownload> downloads) { store().state.setValue(std::move(downloads)); }

std::optional<std::string> storedMediaUri(const std::string& uri) {
    Store& s = store();
    std::lock_guard lock(s.mutex);
    if (s.downloader.start) return std::nullopt;
    scan(s);
    std::vector<MediaDownload> list = s.state.value();
    auto it = std::find_if(list.begin(), list.end(), [&](const MediaDownload& d) { return d.uri == uri; });
    if (it == list.end() || it->state != DownloadState::COMPLETED) return std::nullopt;
    fs::path dir = s.platform.directory / idOf(uri);
    std::string entry = readMeta(dir)["entry"];
    fs::path file = dir / fs::path(std::u8string(entry.begin(), entry.end()));
    std::error_code ec;
    if (entry.empty() || !fs::is_regular_file(file, ec)) return std::nullopt;
    if (entry == kEntryPlaylist && s.platform.serve) return s.platform.serve(file);
    std::u8string path = file.u8string();
    return std::string(path.begin(), path.end());
}

} // namespace detail

namespace MediaDownloads {

const detail::MediaDownloadList downloads;

void download(const std::string& uri, const std::map<std::string, std::string>& headers) {
    Store& s = store();
    std::function<void(const std::string&, const std::map<std::string, std::string>&)> own;
    {
        std::lock_guard lock(s.mutex);
        own = s.downloader.download;
    }
    if (own) return (void)downloads.value(), own(uri, headers);  // (started first: its list read)
    {
        std::lock_guard lock(s.mutex);
        scan(s);
        std::vector<MediaDownload> list = s.state.value();
        auto it = std::find_if(list.begin(), list.end(), [&](const MediaDownload& d) { return d.uri == uri; });
        if (it != list.end() && it->state != DownloadState::FAILED) return;
        auto job = std::make_shared<DownloadJob>();
        job->uri = uri;
        job->headers = headers;
        if (auto last = s.jobs.find(uri); last != s.jobs.end()) job->previous = last->second;
        s.jobs[uri] = job;
        s.queue.push_back(job);
        put(s, {uri, DownloadState::QUEUED});
        if (s.workers < 2) {
            ++s.workers;
            std::thread(work).detach();
        }
    }
    s.changed.notify_all();
}

void remove(const std::string& uri) {
    Store& s = store();
    std::function<void(const std::string&)> own;
    {
        std::lock_guard lock(s.mutex);
        own = s.downloader.remove;
    }
    if (own) return (void)downloads.value(), own(uri);
    std::lock_guard lock(s.mutex);
    scan(s);
    if (auto it = s.jobs.find(uri); it != s.jobs.end()) it->second->cancelled = true;  // (its worker clears its ".part")
    if (!s.platform.directory.empty()) {
        fs::path dir = s.platform.directory / idOf(uri);
        std::error_code ec;
        fs::remove(dir / kMeta, ec);  // (first: a file a player still holds open stays, the download doesn't)
        fs::remove_all(dir, ec);
    }
    s.state.update([&](const std::vector<MediaDownload>& list) {
        std::vector<MediaDownload> next;
        for (const MediaDownload& d : list)
            if (d.uri != uri) next.push_back(d);
        return next;
    });
}

} // namespace MediaDownloads

} // namespace kompoz
