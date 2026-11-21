// Pictures fetched in the background into the cache. A few fetch threads, each with its own Http;
// each url is queued once while it waits or is in flight.
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "media/cache.h"
#include "net/http.h"

namespace phx {

constexpr size_t kMaxThumbUrls = 200;       // per call
constexpr size_t kMaxPictureBytes = 20u << 20;

class Thumbs {
public:
    // Called on a fetch thread: `file` is the cached path, or "" with `error` (network, not_found,
    // unsupported).
    using Done = std::function<void(const std::string &url, const std::string &file, const std::string &error)>;

    Thumbs(Cache &cache, Done done, int threads = 3);
    ~Thumbs();  // aborts the transfers in flight and joins
    Thumbs(const Thumbs &) = delete;
    Thumbs &operator=(const Thumbs &) = delete;

    // The urls already in the cache, each with its file (touched); the other http(s) ones are
    // queued once (non-http(s) and empty ones are ignored) and answered through `done`. `front`
    // puts them ahead of what waits.
    std::map<std::string, std::string> request(const std::vector<std::string> &urls, bool front);

private:
    void run();
    // The file written, or "" with `error` ("" too when cancelled from outside).
    std::string fetch(Http &http, const std::string &url, std::string &error);

    Cache &cache_;
    Done done_;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<std::string> queue_;
    std::set<std::string> pending_;  // waiting or in flight
    std::atomic<bool> cancel_{false};
    bool quit_ = false;
    std::vector<std::thread> threads_;  // last
};

}  // namespace phx
