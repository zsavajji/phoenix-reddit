// url -> what to download. The parsing is pure (testable); Resolver asks redgifs/streamable.
#pragma once
#include <atomic>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "net/http.h"

namespace phx {

// One user agent for every picture and video request: redgifs binds its token to it.
extern const char *const kBrowserUA;

enum class Host { None, Dash, File, Redgifs, Streamable };

// What a url is, before any network.
struct Target {
    Host host = Host::None;
    std::string url;  // Dash: the .mpd url; File: the file url; else ""
    std::string id;   // Redgifs (lowercased), Streamable
};
Target classify_url(const std::string &url);

// Parsers of the two APIs' answers; false when the shape is not what we know.
bool parse_redgifs_token(std::string_view body, std::string &token);
bool parse_redgifs_gif(std::string_view body, int max_height, std::string &url);
bool parse_streamable(std::string_view body, int max_height, std::string &url);

struct Source {
    bool dash = false;
    std::string url;  // the MPD (dash) or the file
    std::vector<std::pair<std::string, std::string>> headers;  // for every request that follows
};

struct ResolveError {
    std::string code, message;  // unsupported, not_found, network, cancelled
};

// Asks redgifs / streamable where needed. Keeps redgifs' token in memory (refreshed on a 401).
// Not thread-safe: one user (the video worker).
class Resolver {
public:
    bool resolve(const std::string &url, int max_height, Http &http, const std::atomic<bool> &cancel,
                 Source &out, ResolveError &err);

private:
    std::string token_;
};

}  // namespace phx
