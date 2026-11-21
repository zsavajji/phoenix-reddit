// Thumbs against a loopback server: sniffing, error codes, the 20 MB cap, queueing once, `front`.
#include <condition_variable>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "check.h"
#include "media/thumbs.h"
#include "server.h"

using namespace phx;
using namespace media_test;

namespace {
const std::string kJpeg = std::string("\xFF\xD8\xFF\xE0", 4) + "0123456789abcdef";
const std::string kPng = "\x89PNG\r\n\x1a\n0123456789abcdef";
const std::string kGif = "GIF89a0123456789abcdef";
const std::string kBadWebp = std::string("RIFF\x24\0\0\0WEBPVP8 ", 16) + "0123456789abcdef";  // a WebP header, no picture
const std::string kAvif = std::string("\0\0\0\x1c" "ftypavif", 12) + "0123456789abcdef";
const std::string kHtml = "<!DOCTYPE html><html><body>nope</body></html>";

struct Got {
    std::mutex m;
    std::vector<std::string> urls;
    std::map<std::string, std::pair<std::string, std::string>> by_url;  // url -> file, error
    void add(const std::string &u, const std::string &f, const std::string &e) {
        std::lock_guard<std::mutex> lk(m);
        urls.push_back(u);
        by_url[u] = {f, e};
    }
    size_t count() {
        std::lock_guard<std::mutex> lk(m);
        return urls.size();
    }
    std::pair<std::string, std::string> at(const std::string &u) {
        std::lock_guard<std::mutex> lk(m);
        return by_url[u];
    }
};

std::string slurp(const std::string &p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
const std::string kWebp = slurp(std::string(PHX_FIXTURES) + "/media/lossy.webp");
}  // namespace

int main() {
    char tmpl[] = "/tmp/phx_thumbs_XXXXXX";
    const std::string root = mkdtemp(tmpl);
    std::atomic<int> concurrent{0}, max_concurrent{0};
    std::string accept_seen;
    std::string ua_seen;
    std::mutex seen_m;
    Server srv([&](Server &, const Req &r) {
        {
            std::lock_guard<std::mutex> lk(seen_m);
            accept_seen = r.header("Accept");
            ua_seen = r.header("User-Agent");
        }
        const std::string p = r.path;
        if (p == "/a.jpg") reply(r, 200, kJpeg);
        else if (p == "/b.png") reply(r, 200, kPng);
        else if (p == "/c.gif") reply(r, 200, kGif);
        else if (p == "/w.webp") reply(r, 200, kWebp);
        else if (p == "/bad.webp") reply(r, 200, kBadWebp);
        else if (p == "/x.avif") reply(r, 200, kAvif);
        else if (p == "/h.html") reply(r, 200, kHtml);
        else if (p == "/404.jpg") reply(r, 404, kHtml);
        else if (p == "/410.jpg") reply(r, 410, "");
        else if (p == "/403.jpg") reply(r, 403, "");
        else if (p == "/500.jpg") reply(r, 503, "");
        else if (p == "/tiny") reply(r, 200, "\xFF\xD8");
        else if (p == "/huge") {  // 21 MB: aborted past 20 MB
            send_all(r.fd, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 22020096\r\n\r\n" + kJpeg);
            const std::string chunk(1 << 16, 'z');
            for (int i = 0; i < 340; i++) send_all(r.fd, chunk);
        } else if (p.rfind("/slow", 0) == 0) {  // holds a thread for a while
            const int now = ++concurrent;
            int prev = max_concurrent;
            while (now > prev && !max_concurrent.compare_exchange_weak(prev, now)) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            --concurrent;
            reply(r, 200, kJpeg);
        } else reply(r, 404, "");
    });

    Cache cache(root + "/cache", root + "/cache.json");
    Got got;
    {
        Thumbs th(cache, [&](const std::string &u, const std::string &f, const std::string &e) { got.add(u, f, e); });
        // not a url, a cached file found without a fetch
        const std::string cached = srv.url("/cached.jpg");
        {
            const std::string tmp = cache.part_path(cached);
            std::ofstream(tmp) << "cached";
            cache.commit(cached, ".jpg", tmp);
        }
        auto have = th.request({cached, "ftp://x/y.jpg", "file:///etc/passwd", "", cached}, false);
        CHECK_EQ(have.size(), size_t(1));
        CHECK_EQ(have[cached], cache.final_path(cached, ".jpg"));
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        CHECK_EQ(srv.hits.load(), 0);
        CHECK_EQ(got.count(), size_t(0));

        // the kinds
        const std::vector<std::string> paths = {"/a.jpg", "/b.png", "/c.gif", "/w.webp", "/bad.webp", "/x.avif", "/h.html", "/404.jpg",
                                                "/410.jpg", "/403.jpg", "/500.jpg", "/tiny", "/huge"};
        std::vector<std::string> urls;
        for (const auto &p : paths) urls.push_back(srv.url(p));
        CHECK(th.request(urls, false).empty());
        CHECK(wait_for([&] { return got.count() == paths.size(); }, 15000));
        auto expect = [&](const std::string &p, const std::string &ext, const std::string &body, const std::string &error) {
            const auto [file, err] = got.at(srv.url(p));
            CHECK_EQ(err, error);
            if (error.empty()) {
                CHECK_EQ(file, cache.final_path(srv.url(p), ext));
                CHECK_EQ(slurp(file), body);
            } else {
                CHECK_EQ(file, "");
            }
        };
        expect("/a.jpg", ".jpg", kJpeg, "");
        expect("/b.png", ".png", kPng, "");
        expect("/c.gif", ".gif", kGif, "");
        {   // a WebP: a PNG in the cache, no WebP and no part file left
            const auto [file, err] = got.at(srv.url("/w.webp"));
            CHECK_EQ(err, "");
            CHECK_EQ(file, cache.final_path(srv.url("/w.webp"), ".png"));
            CHECK_EQ(slurp(file).compare(0, 8, "\x89PNG\r\n\x1a\n"), 0);
        }
        expect("/bad.webp", "", "", "unsupported");
        for (const char *ext : {".webp", ".part", ".png.part", ".tmp"})
            CHECK(!std::ifstream(cache.final_path(srv.url("/w.webp"), ext)));
        expect("/x.avif", "", "", "unsupported");
        expect("/h.html", "", "", "unsupported");
        expect("/404.jpg", "", "", "not_found");
        expect("/410.jpg", "", "", "not_found");
        expect("/403.jpg", "", "", "not_found");
        expect("/500.jpg", "", "", "network");
        expect("/tiny", "", "", "unsupported");
        expect("/huge", "", "", "unsupported");
        {
            std::lock_guard<std::mutex> lk(seen_m);
            CHECK_EQ(accept_seen, "image/jpeg,image/png,image/gif;q=0.9,*/*;q=0.1");
            CHECK(ua_seen.find("Mozilla/5.0") == 0);
        }
        // now cached: found without a fetch
        const int hits = srv.hits.load();
        CHECK_EQ(th.request({srv.url("/a.jpg")}, false).size(), size_t(1));
        CHECK_EQ(srv.hits.load(), hits);
        // nothing left in .part
        CHECK(cache.bytes() > 0);
    }
    {   // a connection that cannot be made: network
        Got g2;
        Thumbs th(cache, [&](const std::string &u, const std::string &f, const std::string &e) { g2.add(u, f, e); });
        th.request({"http://127.0.0.1:1/x.jpg"}, false);
        CHECK(wait_for([&] { return g2.count() == 1; }, 10000));
        CHECK_EQ(g2.at("http://127.0.0.1:1/x.jpg").second, "network");
    }
    {   // each url once while waiting or in flight; three threads at most; front goes first
        Got g3;
        std::mutex om;
        std::vector<std::string> order;  // the order the server saw them
        Thumbs th(cache, [&](const std::string &u, const std::string &f, const std::string &e) { g3.add(u, f, e); }, 1);
        const int before = srv.hits.load();
        std::vector<std::string> u;
        for (int i = 0; i < 6; i++) u.push_back(srv.url("/slow" + std::to_string(i)));
        th.request({u[0], u[1], u[2], u[3], u[0], u[1]}, false);  // one thread: u0 in flight, the rest wait
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        th.request({u[0], u[4], u[5], u[3]}, true);  // u0 in flight: not queued again; u4 u5 ahead, u3 pulled up
        CHECK(wait_for([&] { return g3.count() == 6; }, 15000));
        CHECK_EQ(srv.hits.load() - before, 6);
        // completion order == fetch order with one thread
        CHECK_EQ(g3.urls[0], u[0]);
        CHECK_EQ(g3.urls[1], u[4]);
        CHECK_EQ(g3.urls[2], u[5]);
        CHECK_EQ(g3.urls[3], u[3]);
        CHECK_EQ(g3.urls[4], u[1]);
        CHECK_EQ(g3.urls[5], u[2]);
        // answered exactly once each
        std::set<std::string> uniq(g3.urls.begin(), g3.urls.end());
        CHECK_EQ(uniq.size(), size_t(6));
    }
    {   // three threads run at once
        Got g4;
        max_concurrent = 0;
        Thumbs th(cache, [&](const std::string &u, const std::string &f, const std::string &e) { g4.add(u, f, e); });
        std::vector<std::string> u;
        for (int i = 10; i < 19; i++) u.push_back(srv.url("/slow" + std::to_string(i)));
        th.request(u, false);
        CHECK(wait_for([&] { return g4.count() == 9; }, 15000));
        CHECK_EQ(max_concurrent.load(), 3);
    }
    {   // the destructor aborts a transfer in flight, promptly
        Server slow([&](Server &s, const Req &r) {
            send_all(r.fd, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 1000000\r\n\r\n" + kJpeg);
            while (!s.stop) {
                send_all(r.fd, "z");
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        });
        Got g5;
        const auto t0 = std::chrono::steady_clock::now();
        {
            Thumbs th(cache, [&](const std::string &u, const std::string &f, const std::string &e) { g5.add(u, f, e); });
            th.request({slow.url("/never.jpg")}, false);
            CHECK(wait_for([&] { return slow.hits.load() == 1; }));
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        CHECK(ms < 3000);
        CHECK_EQ(g5.count(), size_t(0));
    }
    std::system(("rm -rf " + root).c_str());
    return check_done();
}
