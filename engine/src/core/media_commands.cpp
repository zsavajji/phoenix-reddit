#include "core/media_commands.h"

#include <string>
#include <vector>

#include "media/cache.h"
#include "media/resolve.h"
#include "media/thumbs.h"
#include "media/video.h"
#include "util/json.h"

namespace phx {
namespace {

// The module's state. Members are destroyed in reverse order: video and thumbs stop (and join)
// before the cache they use goes.
struct Media {
    Media(Dispatcher &d, const std::string &data)
        : cache(data + "/cache", data + "/cache.json"),
          thumbs(cache, [&d](const std::string &url, const std::string &file, const std::string &error) {
              d.emit("thumb", JsonOut().str("url", url).str("file", file).str("error", error).fields());
          }),
          video(cache, [&d](const std::string &fields) { d.emit("media", fields); }) {}
    Cache cache;
    Thumbs thumbs;
    Video video;
};

Reply ok(std::string result) {
    Reply r;
    r.result = std::move(result);
    return r;
}

std::string cache_result(Cache &c) { return JsonOut().num("bytes", int64_t(c.bytes())).num("cap_mb", c.cap_mb()).object(); }

}  // namespace

std::shared_ptr<void> register_media_commands(Dispatcher &d, const std::string &data_dir) {
    auto m = std::make_shared<Media>(d, data_dir);
    Media *mp = m.get();

    d.on("thumbs", [mp](Json req, Http &) {
        const Json urls = req["urls"];
        if (!urls.is_array()) return Reply::error("bad_request", "urls must be an array of strings");
        if (urls.size() > kMaxThumbUrls) return Reply::error("bad_request", "at most 200 urls");
        std::vector<std::string> list;
        for (Json u : urls.items()) {
            if (!u.is_string()) return Reply::error("bad_request", "urls must be an array of strings");
            list.push_back(u.string());
        }
        if (!req["front"].is_null() && !req["front"].is_bool()) return Reply::error("bad_request", "front must be a boolean");
        const auto have = mp->thumbs.request(list, req["front"].boolean());
        std::string files;
        for (const auto &[url, file] : have) files += (files.empty() ? "" : ",") + json_quote(url) + ":" + json_quote(file);
        return ok("{\"files\":{" + files + "}}");
    });

    d.on("media", [mp](Json req, Http &) {
        if (!req["url"].is_string() || req["url"].str().empty()) return Reply::error("bad_request", "url must be a string");
        if (!req["max_height"].is_null() && !req["max_height"].is_number())
            return Reply::error("bad_request", "max_height must be a number");
        const std::string url = req["url"].string();
        const int h = req["max_height"].is_null() ? 480 : int(req["max_height"].i64(480));
        if (h < 1) return Reply::error("bad_request", "max_height must be positive");
        if (classify_url(url).host == Host::None) return Reply::error("unsupported", "no resolver for this url");
        const Video::Started s = mp->video.start(url, h);
        if (!s.ready) return ok("{\"state\":\"pending\"}");
        return ok(JsonOut().str("state", "ready").str("file", s.info.file).num("w", s.info.w).num("h", s.info.h)
                      .real("duration_s", s.info.duration_s).boolean("audio", s.info.audio).object());
    });

    d.on("media_cancel", [mp](Json req, Http &) {
        if (!req["url"].is_string()) return Reply::error("bad_request", "url must be a string");
        mp->video.cancel(req["url"].string());
        return ok("{}");
    });

    d.on("cache", [mp](Json req, Http &) {
        if (!req["cap_mb"].is_null() && !mp->cache.set_cap_mb(int(req["cap_mb"].i64(-1))))
            return Reply::error("bad_request", "cap_mb must be 128, 256, 512 or 1024");
        if (req["clear"].boolean()) mp->cache.clear();
        return ok(cache_result(mp->cache));
    });
    return m;
}

}  // namespace phx
