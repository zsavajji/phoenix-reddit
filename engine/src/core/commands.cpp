#include "core/commands.h"

#include <chrono>

#ifndef PHX_VERSION
#define PHX_VERSION "0"
#endif

namespace phx {

void register_core_commands(Dispatcher &d, const std::string &data_dir) {
    (void)data_dir;  // for the modules that keep state; none yet
    d.on("status", [](Json, Http &) {
        Reply r;
        r.result = JsonOut().str("version", PHX_VERSION).num("proto", 1).object();
        return r;
    });
    d.on("probe", [](Json req, Http &http) {
        const std::string url = req["url"].string();
        if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0)
            return Reply::error("bad_request", "url must be http(s)");
        HttpRequest hr;
        hr.url = url;
        hr.timeout_s = 15;
        const auto t0 = std::chrono::steady_clock::now();
        const HttpResponse resp = http.send(hr);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0);
        Reply r;
        r.result = JsonOut().num("status", resp.status).num("bytes", int64_t(resp.body.size()))
                       .num("ms", ms.count()).str("error", resp.error).object();
        return r;
    });
    // quit: the reply is written by the worker after the handler returns; stop() only wakes
    // the reader, and run() lets running handlers (this one) finish, so the reply gets out.
    d.on("quit", [&d](Json, Http &) {
        d.stop();
        Reply r;
        r.result = "{}";
        return r;
    });
}

}  // namespace phx
