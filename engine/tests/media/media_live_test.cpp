// Live, through the real command handlers: a picture, a WebP converted to PNG, two v.redd.it videos checked
// with ffprobe, streamable, and redgifs' token flow. Needs the network and /opt/homebrew/bin/ffprobe.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "check.h"
#include "harness.h"
#include "mp4/remux.h"

using namespace media_test;

namespace {
bool has(const std::string &s, const std::string &needle) { return s.find(needle) != std::string::npos; }

std::string run(const std::string &cmd) {
    std::string out;
    if (FILE *p = ::popen(cmd.c_str(), "r")) {
        char b[4096];
        while (size_t n = std::fread(b, 1, sizeof b, p)) out.append(b, n);
        ::pclose(p);
    }
    return out;
}

std::string field(const std::string &line, const std::string &key) {  // "key":"value" or "key":number
    const size_t p = line.find("\"" + key + "\":");
    if (p == std::string::npos) return "";
    size_t s = p + key.size() + 3, e;
    if (line[s] == '"') {
        s++;
        e = line.find('"', s);
    } else {
        e = line.find_first_of(",}", s);
    }
    return line.substr(s, e - s);
}

// ffprobe: the codec types of the streams, and the duration
struct Probe {
    std::string streams;  // e.g. "video,audio"
    double duration = 0;
    int width = 0, height = 0;
};
Probe probe(const std::string &file) {
    Probe p;
    const std::string out = run("/opt/homebrew/bin/ffprobe -v error -show_entries stream=codec_type,codec_name,width,height:format=duration "
                                "-of default=nw=1 '" + file + "' 2>&1");
    size_t i = 0;
    while (i < out.size()) {
        const size_t e = out.find('\n', i);
        const std::string l = out.substr(i, e == std::string::npos ? std::string::npos : e - i);
        if (l.rfind("codec_type=", 0) == 0) p.streams += (p.streams.empty() ? "" : ",") + l.substr(11);
        if (l.rfind("duration=", 0) == 0) p.duration = std::atof(l.c_str() + 9);
        if (l.rfind("width=", 0) == 0 && p.width == 0) p.width = std::atoi(l.c_str() + 6);
        if (l.rfind("height=", 0) == 0 && p.height == 0) p.height = std::atoi(l.c_str() + 7);
        if (e == std::string::npos) break;
        i = e + 1;
    }
    return p;
}

bool has_moof(const std::string &file) {
    std::ifstream in(file, std::ios::binary);
    std::string all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return all.find("moof") != std::string::npos;
}
}  // namespace

int main() {
    char tmpl[] = "/tmp/phx_media_live_XXXXXX";
    const std::string root = mkdtemp(tmpl);
    {
        Engine e(root);
        // pictures
        const std::string jpg = "https://www.gstatic.com/webp/gallery/1.jpg", webp = "https://www.gstatic.com/webp/gallery/1.webp";
        size_t m = e.mark();
        e.ask("1", R"({"@":"1","cmd":"thumbs","urls":[")" + jpg + R"(",")" + webp + R"("]})");
        const std::string t1 = e.wait_line({"\"ev\":\"thumb\"", jpg}, m), t2 = e.wait_line({"\"ev\":\"thumb\"", webp}, m);
        std::printf("%s\n%s\n", t1.c_str(), t2.c_str());
        CHECK(has(t1, "\"error\":\"\""));
        CHECK(has(t1, ".jpg\""));
        CHECK(has(t2, "\"error\":\"\""));
        CHECK(has(t2, ".png\""));

        // v.redd.it, with and without audio
        struct Sample { const char *url, *streams; } samples[] = {
            {"https://v.redd.it/5o5cu4n0upeb1/DASHPlaylist.mpd", "video,audio"},
            {"https://v.redd.it/p5rowtg41iub1/DASHPlaylist.mpd", "video"},
        };
        for (const Sample &s : samples) {
            m = e.mark();
            const auto t0 = std::chrono::steady_clock::now();
            const std::string r = e.ask("2", std::string(R"({"@":"2","cmd":"media","max_height":480,"url":")") + s.url + "\"}");
            CHECK(has(r, "\"state\":\"pending\""));
            const std::string end = e.wait_line({"\"ev\":\"media\"", s.url, "\"state\":\"ready\""}, m, 90000);
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("%s\n  -> %.2f s\n", end.c_str(), secs);
            CHECK(!end.empty());
            const std::string file = field(end, "file");
            CHECK(!file.empty());
            if (file.empty()) continue;
            const Probe p = probe(file);
            CHECK_EQ(p.streams, std::string(s.streams));
            CHECK(p.duration > 0);
            CHECK(!phx::mp4::is_fragmented(file));
            CHECK(!has_moof(file));
            CHECK_EQ(field(end, "audio"), std::string(has(s.streams, "audio") ? "true" : "false"));
            CHECK(std::atoi(field(end, "h").c_str()) > 0);
            CHECK(std::min(std::atoi(field(end, "w").c_str()), std::atoi(field(end, "h").c_str())) <= 480);   // the shorter side
            CHECK_EQ(std::atoi(field(end, "h").c_str()), p.height);
            CHECK(std::atof(field(end, "duration_s").c_str()) > 0);
            std::printf("  ffprobe: %s, %.2f s, %dx%d\n", p.streams.c_str(), p.duration, p.width, p.height);
            // and now from the cache
            CHECK(has(e.ask("3", std::string(R"({"@":"3","cmd":"media","max_height":480,"url":")") + s.url + "\"}"), "\"state\":\"ready\""));
        }
        // streamable (the first video ever put there)
        {
            const std::string u = "https://streamable.com/moo";
            m = e.mark();
            e.ask("4", R"({"@":"4","cmd":"media","url":")" + u + R"("})");
            std::string end = e.wait_line({"\"ev\":\"media\"", u, "\"state\":\"ready\""}, m, 90000);
            if (end.empty()) end = e.wait_line({"\"ev\":\"media\"", u, "\"state\":\"error\""}, m, 1000);
            std::printf("%s\n", end.c_str());
            if (has(end, "\"state\":\"ready\"")) {
                const Probe p = probe(field(end, "file"));
                std::printf("  ffprobe: %s, %.2f s, %dx%d\n", p.streams.c_str(), p.duration, p.width, p.height);
                CHECK(p.duration > 0);
            } else {
                CHECK(false);
            }
        }
        // redgifs: the token and the API are reached (an id that does not exist answers 404 -> not_found)
        {
            const std::string u = "https://www.redgifs.com/watch/thisidnotexistxyz";
            m = e.mark();
            e.ask("5", R"({"@":"5","cmd":"media","url":")" + u + R"("})");
            const std::string end = e.wait_line({"\"ev\":\"media\"", u, "\"state\":\"error\""}, m, 30000);
            std::printf("%s\n", end.c_str());
            CHECK(has(end, "\"code\":\"not_found\""));
        }
        std::printf("%s\n", e.ask("6", R"({"@":"6","cmd":"cache"})").c_str());
    }
    std::system(("rm -rf " + root).c_str());
    return check_done();
}
