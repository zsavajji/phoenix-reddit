// One video prepared at a time on a worker thread: resolve, download into the cache, finish
// (remux to a progressive MP4), then a `media` event. Another url cancels the running job.
#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "media/cache.h"
#include "media/resolve.h"

namespace phx {

constexpr uint64_t kMaxVideoBytes = 300ull << 20;

struct VideoInfo {
    std::string file;
    int w = 0, h = 0;
    double duration_s = 0;
    bool audio = true;
};

struct RemuxResult {
    int width = 0, height = 0;
    double duration_s = 0;
    bool has_audio = false;
};

// Seams for tests; an empty one means the real thing.
struct VideoDeps {
    std::function<bool(const std::string &url, int max_height, Http &, const std::atomic<bool> &, Source &,
                       ResolveError &)> resolve;
    // video_path (+ audio_path or "") -> a progressive MP4 at out_path. err "not fragmented": use the file as it is.
    std::function<bool(const std::string &video, const std::string &audio, const std::string &out, RemuxResult &,
                       std::string &err)> remux;
    std::function<bool(const std::string &path)> is_fragmented;
};

class Video {
public:
    // `emit` gets the fields of a `media` event (without the braces).
    using Emit = std::function<void(const std::string &fields)>;

    Video(Cache &cache, Emit emit, VideoDeps deps = {});
    ~Video();  // cancels the transfer in flight and joins
    Video(const Video &) = delete;
    Video &operator=(const Video &) = delete;

    struct Started {
        bool ready = false;  // in the cache: `info` says what is known; else pending, events follow
        VideoInfo info;
    };
    Started start(const std::string &url, int max_height);
    void cancel(const std::string &url);  // the running or waiting job for this url, any height

private:
    struct Job {
        std::string url, key;
        int max_height = 480;
        std::atomic<bool> cancel{false};
    };
    void run();
    // Returns "" when ready (info set), else the error code; message in `msg`.
    std::string work(Job &job, VideoInfo &info, std::string &msg);
    void emit_error(const std::string &url, const std::string &code, const std::string &msg);

    Cache &cache_;
    Emit emit_;
    VideoDeps deps_;
    Resolver resolver_;
    std::mutex m_;
    std::condition_variable cv_;
    std::shared_ptr<Job> cur_, next_;
    std::map<std::string, VideoInfo> known_;  // what this run learned about its files, by key
    bool quit_ = false;
    std::thread thread_;  // last
};

}  // namespace phx
