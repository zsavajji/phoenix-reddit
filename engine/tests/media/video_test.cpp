// The video job: pending -> progress -> ready, replaced, cancelled, error codes, DASH with a fake
// remux, and the destructor while a transfer runs. Loopback server, no network.
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "check.h"
#include "media/video.h"
#include "server.h"
#include "util/json.h"

using namespace phx;
using namespace media_test;

namespace {
const std::string kFtyp = std::string("\0\0\0\x18" "ftypisom\0\0\2\0", 16);

std::string slurp(const std::string &p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
bool exists(const std::string &p) { return std::ifstream(p).good(); }

std::string fixture(const char *name) { return slurp(std::string(PHX_FIXTURES) + "/media/" + name); }

struct Ev {
    std::string url, state, code, message, file;
    int64_t done = 0, total = 0, w = 0, h = 0;
    double dur = 0;
    bool audio = false;
};

struct Events {
    std::mutex m;
    std::vector<Ev> all;
    void add(const std::string &fields) {
        JsonDoc doc;
        std::string err;
        CHECK(JsonDoc::parse("{" + fields + "}", doc, err));
        const Json j = doc.root();
        Ev e;
        e.url = j["url"].string();
        e.state = j["state"].string();
        e.code = j["code"].string();
        e.message = j["message"].string();
        e.file = j["file"].string();
        e.done = j["done"].i64();
        e.total = j["total"].i64();
        e.w = j["w"].i64();
        e.h = j["h"].i64();
        e.dur = j["duration_s"].num();
        e.audio = j["audio"].boolean();
        std::lock_guard<std::mutex> lk(m);
        all.push_back(e);
    }
    std::vector<Ev> of(const std::string &url) {
        std::lock_guard<std::mutex> lk(m);
        std::vector<Ev> out;
        for (const Ev &e : all)
            if (e.url == url) out.push_back(e);
        return out;
    }
    // The terminal event of a url (ready or error), once there is one.
    bool finished(const std::string &url, Ev &out) {
        for (const Ev &e : of(url))
            if (e.state != "progress") {
                out = e;
                return true;
            }
        return false;
    }
    bool wait(const std::string &url, Ev &out, int ms = 10000) { return wait_for([&] { return finished(url, out); }, ms); }
};

RemuxResult g_result;  // what the fake remux reports
std::vector<std::string> g_remux_calls;
std::mutex g_remux_m;
bool fake_remux(const std::string &v, const std::string &a, const std::string &out, RemuxResult &res, std::string &err) {
    {
        std::lock_guard<std::mutex> lk(g_remux_m);
        g_remux_calls.push_back(slurp(v) + "+" + (a.empty() ? "" : slurp(a)));
    }
    if (slurp(v).find("NOTFRAG") != std::string::npos) {
        err = "not fragmented";
        return false;
    }
    if (slurp(v).find("BROKEN") != std::string::npos) {
        err = "bad moov";
        return false;
    }
    std::ofstream(out, std::ios::binary) << "REMUXED";
    res = g_result;
    return true;
}
}  // namespace

int main() {
    char tmpl[] = "/tmp/phx_video_XXXXXX";
    const std::string root = mkdtemp(tmpl);
    Cache cache(root + "/cache", root + "/cache.json");

    const std::string plain = kFtyp + std::string(200000, 'p');
    Server srv([&](Server &s, const Req &r) {
        const std::string p = r.path.substr(0, r.path.find('?'));
        if (p == "/plain.mp4") reply(r, 200, plain);
        else if (p == "/paced.mp4") {  // 3 s of 100 chunks: progress must stay at 4 a second
            send_all(r.fd, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + std::to_string(kFtyp.size() + 100 * 100) + "\r\n\r\n" + kFtyp);
            if (r.method == "HEAD") return;
            for (int i = 0; i < 100 && !s.stop; i++) {
                send_all(r.fd, std::string(100, 'q'));
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
            }
        } else if (p == "/frag.mp4") reply(r, 200, kFtyp + "FRAGMENTED");
        else if (p == "/notfrag.mp4") reply(r, 200, kFtyp + "NOTFRAG");
        else if (p == "/broken.mp4") reply(r, 200, kFtyp + "FRAGBROKEN");
        else if (p == "/html.mp4") reply(r, 200, "<html>login</html>");
        else if (p == "/gone.mp4") reply(r, 404, "<html>");
        else if (p == "/err.mp4") reply(r, 503, "");
        else if (p == "/nohead.mp4") {
            if (r.method == "HEAD") reply(r, 405, "");
            else reply(r, 200, plain);
        } else if (p == "/big.mp4") {  // HEAD says 400 MB: refused before any GET
            send_all(r.fd, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 400000000\r\n\r\n");
        } else if (p.rfind("/slow", 0) == 0) {  // never ends until the server stops
            const bool head = r.method == "HEAD";
            send_all(r.fd, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 90000000\r\n\r\n");
            if (head) return;
            send_all(r.fd, kFtyp);
            while (!s.stop) {
                send_all(r.fd, std::string(1000, 's'));
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        } else if (p == "/d/DASHPlaylist.mpd") {
            reply(r, 200, fixture("dash_audio.mpd"));
        } else if (p == "/v/DASHPlaylist.mpd") {
            reply(r, 200, fixture("dash_video_only.mpd"));
        } else if (p.rfind("/d/DASH_AUDIO", 0) == 0 || p.rfind("/v/DASH_AUDIO", 0) == 0) {
            reply(r, 200, kFtyp + "AUDIO");
        } else if (p.rfind("/d/DASH_", 0) == 0 || p.rfind("/v/DASH_", 0) == 0) {
            reply(r, 200, kFtyp + "VIDEO" + p);
        } else reply(r, 404, "");
    });
    auto count = [&](const std::string &prefix) {
        std::lock_guard<std::mutex> lk(srv.log_m);
        int n = 0;
        for (const std::string &l : srv.log)
            if (l.rfind(prefix, 0) == 0) n++;
        return n;
    };

    VideoDeps deps;
    deps.remux = fake_remux;
    deps.is_fragmented = [](const std::string &path) { return slurp(path).find("FRAG") != std::string::npos; };
    deps.resolve = [&](const std::string &url, int mh, Http &http, const std::atomic<bool> &cancel, Source &out, ResolveError &err) {
        if (url.find("/d/") != std::string::npos || url.find("/v/") != std::string::npos) {  // loopback "v.redd.it"
            out = Source{};
            out.dash = true;
            out.url = url;
            out.headers = {{"User-Agent", kBrowserUA}};
            return true;
        }
        Resolver r;  // the real one for files
        return r.resolve(url, mh, http, cancel, out, err);
    };
    Events ev;
    {
        Video video(cache, [&](const std::string &f) { ev.add(f); }, deps);
        Ev e;

        // pending -> progress -> ready; a plain MP4 is taken as it is; then a cache hit answers at once
        {
            const std::string u = srv.url("/plain.mp4");
            auto s = video.start(u, 480);
            CHECK(!s.ready);
            CHECK(ev.wait(u, e));
            CHECK_EQ(e.state, "ready");
            CHECK_EQ(e.file, cache.final_path(u + "|480", ".mp4"));
            CHECK_EQ(slurp(e.file), plain);
            CHECK_EQ(e.w, int64_t(0));
            CHECK_EQ(e.h, int64_t(0));
            CHECK(e.audio);
            const auto all = ev.of(u);
            CHECK(all.size() >= 2);
            CHECK_EQ(all[0].state, "progress");  // starts with done 0 and the total from HEAD
            CHECK_EQ(all[0].done, int64_t(0));
            CHECK_EQ(all[0].total, int64_t(plain.size()));
            CHECK_EQ(all[all.size() - 2].done, int64_t(plain.size()));
            CHECK(!exists(cache.part_path(u + "|480", "file")));
            const int gets = count("GET /plain.mp4");
            auto again = video.start(u, 480);
            CHECK(again.ready);
            CHECK_EQ(again.info.file, e.file);
            CHECK_EQ(count("GET /plain.mp4"), gets);
            CHECK(!video.start(u, 720).ready);  // another height is another file
            CHECK(ev.wait(u, e));
        }
        // a progress limit of four a second
        {
            const std::string u = srv.url("/paced.mp4");
            const auto t0 = std::chrono::steady_clock::now();
            video.start(u, 480);
            CHECK(ev.wait(u, e));
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            int progress = 0;
            for (const Ev &x : ev.of(u))
                if (x.state == "progress") progress++;
            CHECK_EQ(e.state, "ready");
            CHECK(progress >= 5);
            CHECK(progress <= int(secs * 4) + 3);  // +start, +end, +edge
        }
        // fragmented single file: remux; the file as it is when the remux says so
        g_result = {480, 854, 14.1, true};
        {
            const std::string u = srv.url("/frag.mp4");
            video.start(u, 480);
            CHECK(ev.wait(u, e));
            CHECK_EQ(e.state, "ready");
            CHECK_EQ(slurp(e.file), "REMUXED");
            CHECK_EQ(e.w, int64_t(480));
            CHECK_EQ(e.h, int64_t(854));
            CHECK(e.dur > 14.0 && e.dur < 14.2);
            CHECK(e.audio);
            CHECK(!exists(cache.part_path(u + "|480", "file")));
            CHECK_EQ(video.start(u, 480).info.w, 480);  // remembered
        }
        {
            const std::string u = srv.url("/notfrag.mp4?x=1");
            video.start(u, 480);
            CHECK(ev.wait(u, e));
            CHECK_EQ(e.state, "ready");
            CHECK_EQ(slurp(e.file), kFtyp + "NOTFRAG");
            CHECK_EQ(e.w, int64_t(0));
        }
        // error codes
        auto expect_error = [&](const std::string &path, const std::string &code) {
            const std::string u = srv.url(path);
            video.start(u, 480);
            CHECK(ev.wait(u, e));
            CHECK_EQ(e.state, "error");
            CHECK_EQ(e.code, code);
            CHECK(!e.message.empty());
            CHECK(!exists(cache.part_path(u + "|480", "file")));
            CHECK_EQ(cache.find(u + "|480"), "");
        };
        expect_error("/gone.mp4", "not_found");
        expect_error("/err.mp4", "network");
        expect_error("/html.mp4", "unsupported");
        expect_error("/broken.mp4", "unsupported");
        expect_error("/big.mp4", "unsupported");
        CHECK_EQ(count("GET /big.mp4"), 0);
        CHECK_EQ(count("GET /nope"), 0);
        {   // a HEAD that is refused: total unknown (0), the download still works
            const std::string u = srv.url("/nohead.mp4");
            video.start(u, 480);
            CHECK(ev.wait(u, e));
            CHECK_EQ(e.state, "ready");
            const auto first = ev.of(u);
            CHECK_EQ(first[0].total, int64_t(0));
        }
        {   // a transport failure
            const std::string u = "http://127.0.0.1:1/x.mp4";
            video.start(u, 480);
            CHECK(ev.wait(u, e));
            CHECK_EQ(e.code, "network");
        }
        {   // no resolver for it
            const std::string u = "https://example.invalid/page";
            video.start(u, 480);  // the command refuses it first; the job says unsupported too
            CHECK(ev.wait(u, e));
            CHECK_EQ(e.code, "unsupported");
        }
        // DASH: video (+ audio) downloaded, remux called with both, the result is the file
        g_result = {270, 480, 15.0, true};
        {
            const std::string u = srv.url("/d/DASHPlaylist.mpd");
            video.start(u, 480);
            CHECK(ev.wait(u, e));
            CHECK_EQ(e.state, "ready");
            CHECK_EQ(slurp(e.file), "REMUXED");
            CHECK(e.audio);
            CHECK_EQ(e.w, int64_t(270));
            const auto calls = [&] { std::lock_guard<std::mutex> lk(g_remux_m); return g_remux_calls; }();
            CHECK(calls.back().find("VIDEO/d/DASH_480.mp4") != std::string::npos);  // the 480-high rendition
            CHECK(calls.back().find("+" + kFtyp + "AUDIO") != std::string::npos);
            CHECK(!exists(cache.part_path(u + "|480", "video")));
            CHECK(!exists(cache.part_path(u + "|480", "audio")));
            const auto all = ev.of(u);
            CHECK_EQ(all[0].total, int64_t((kFtyp + "VIDEO/d/DASH_480.mp4").size() + (kFtyp + "AUDIO").size()));
        }
        g_result = {270, 480, 15.0, false};
        {
            const std::string u = srv.url("/v/DASHPlaylist.mpd");  // video only
            video.start(u, 480);
            CHECK(ev.wait(u, e));
            CHECK_EQ(e.state, "ready");
            CHECK(!e.audio);
            const auto calls = [&] { std::lock_guard<std::mutex> lk(g_remux_m); return g_remux_calls; }();
            CHECK(calls.back().find("VIDEO/v/DASH_480.mp4") != std::string::npos);
            CHECK_EQ(calls.back().back(), '+');  // no audio file
        }
        {   // the same, 720 high: another rendition, another file
            const std::string u = srv.url("/d/DASHPlaylist.mpd");
            video.start(u, 1280);
            const std::string key = u + "|1280";
            CHECK(wait_for([&] { return cache.find(key) != ""; }));
        }

        // a new url cancels the running one; the same url while pending just answers pending
        {
            const std::string a = srv.url("/slow1.mp4"), b = srv.url("/plain.mp4?b=1");
            CHECK(!video.start(a, 480).ready);
            CHECK(wait_for([&] { return count("GET /slow1.mp4") == 1; }));
            CHECK(!video.start(a, 480).ready);  // same: nothing new
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            CHECK_EQ(count("GET /slow1.mp4"), 1);
            CHECK(!video.start(b, 480).ready);
            CHECK(ev.wait(a, e));
            CHECK_EQ(e.state, "error");
            CHECK_EQ(e.code, "cancelled");
            CHECK(ev.wait(b, e));
            CHECK_EQ(e.state, "ready");
            CHECK(!exists(cache.part_path(a + "|480", "file")));
            // the cancelled one's cancelled event came before the new one's ready
            std::lock_guard<std::mutex> lk(ev.m);
            size_t ia = 0, ib = 0;
            for (size_t i = 0; i < ev.all.size(); i++) {
                if (ev.all[i].url == a && ev.all[i].state == "error") ia = i;
                if (ev.all[i].url == b && ev.all[i].state == "ready") ib = i;
            }
            CHECK(ia < ib);
        }
        // media_cancel of the running job, then of a waiting one
        {
            const std::string a = srv.url("/slow2.mp4"), b = srv.url("/slow3.mp4"), c = srv.url("/plain.mp4?c=1");
            video.start(a, 480);
            CHECK(wait_for([&] { return count("GET /slow2.mp4") == 1; }));
            video.cancel(a);
            CHECK(ev.wait(a, e));
            CHECK_EQ(e.code, "cancelled");
            video.start(b, 480);
            CHECK(wait_for([&] { return count("GET /slow3.mp4") == 1; }));
            video.start(c, 480);  // waits: b is cancelled by it, and c runs at once...
            CHECK(ev.wait(b, e));
            CHECK_EQ(e.code, "cancelled");
            CHECK(ev.wait(c, e));
            CHECK_EQ(e.state, "ready");
            video.cancel("https://nothing/here.mp4");  // unknown: nothing
        }
        {   // a waiting job (behind a running one) cancelled by url, and replaced by a third
            const std::string a = srv.url("/slow4.mp4"), b = srv.url("/plain.mp4?w=1"), c = srv.url("/plain.mp4?w=2");
            video.start(a, 480);
            CHECK(wait_for([&] { return count("GET /slow4.mp4") == 1; }));
            video.start(b, 480);  // a is told to stop; b is next
            video.cancel(b);      // b never ran
            CHECK(ev.wait(b, e));
            CHECK_EQ(e.code, "cancelled");
            CHECK_EQ(count("GET /plain.mp4?w=1"), 0);
            CHECK(ev.wait(a, e));
            CHECK_EQ(e.code, "cancelled");
            video.start(c, 480);
            CHECK(ev.wait(c, e));
            CHECK_EQ(e.state, "ready");
        }
        {   // asked again after being cancelled: runs again
            const std::string a = srv.url("/plain.mp4?again=1");
            video.start(srv.url("/slow5.mp4"), 480);
            CHECK(wait_for([&] { return count("GET /slow5.mp4") == 1; }));
            video.cancel(srv.url("/slow5.mp4"));
            video.start(a, 480);
            CHECK(ev.wait(a, e));
            CHECK_EQ(e.state, "ready");
        }
        // the destructor while a transfer runs
        video.start(srv.url("/slow6.mp4"), 480);
        CHECK(wait_for([&] { return count("GET /slow6.mp4") == 1; }));
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }   // ~Video here: must return promptly
    {
        const auto t0 = std::chrono::steady_clock::now();
        {
            Video video(cache, [&](const std::string &f) { ev.add(f); }, deps);
            video.start(srv.url("/slow7.mp4"), 480);
            CHECK(wait_for([&] { return count("GET /slow7.mp4") == 1; }));
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        CHECK(ms < 2500);
        // nothing left behind
        CHECK(!exists(cache.part_path(srv.url("/slow7.mp4") + "|480", "file")));
    }
    std::system(("rm -rf " + root).c_str());
    return check_done();
}
