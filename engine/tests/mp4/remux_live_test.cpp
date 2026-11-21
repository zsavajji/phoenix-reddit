// Real v.redd.it files: the MPD is fetched and parsed, the smallest and the 480 video and both
// audios are downloaded with curl, remuxed, and checked exactly as in remux_test.
#define PHX_REMUX_TEST_NO_MAIN
#pragma GCC diagnostic ignored "-Wunused-function"   // remux_test's generators, unused here
#include "remux_test.cpp"

#include "mp4/mpd.h"

static const char *kUserAgent =
    "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0 Safari/537.36";

static bool fetch(const std::string &url, const std::string &file) {
    int st = 0;
    std::string o = run("curl -fsS --retry 2 -m 120 -A " + q(kUserAgent) + " -o " + q(file) + " " + q(url) + " 2>&1", &st);
    if (st != 0) std::fprintf(stderr, "curl %s: %s\n", url.c_str(), o.c_str());
    return st == 0;
}

int main() {
    if (!have_ffmpeg()) {
        std::printf("skipped: no ffmpeg\n");
        return check_done();
    }
    std::string dir = make_tmpdir();
    CHECK(!dir.empty());
    struct Post {
        const char *id;
        bool audio;
    } posts[] = {{"5o5cu4n0upeb1", true}, {"p5rowtg41iub1", false}};
    for (const Post &post : posts) {
        std::string base = std::string("https://v.redd.it/") + post.id + "/";
        std::string mpd_file = dir + "/" + post.id + ".mpd";
        if (!fetch(base + "DASHPlaylist.mpd", mpd_file)) {
            CHECK(false);
            continue;
        }
        Bytes x = read_file(mpd_file);
        Mpd m;
        std::string err;
        CHECK(parse_mpd(std::string(x.begin(), x.end()), base + "DASHPlaylist.mpd", m, err));
        CHECK_EQ(m.audio.empty(), !post.audio);
        const Rendition *low = pick_video(m, 0), *mid = nullptr;
        for (const auto &r : m.video)
            if (r.url.find("/DASH_480.mp4") != std::string::npos) mid = &r;
        CHECK(low && mid);
        if (!low || !mid) continue;
        std::vector<std::string> audios;
        for (size_t i = 0; i < m.audio.size(); ++i) {
            std::string f = dir + "/" + post.id + "_a" + std::to_string(i) + ".mp4";
            CHECK(fetch(m.audio[i].url, f));
            audios.push_back(f);
        }
        const Rendition *videos[] = {low, mid};
        for (int k = 0; k < 2; ++k) {
            std::string vf = dir + "/" + post.id + "_v" + std::to_string(k) + ".mp4";
            if (!fetch(videos[k]->url, vf)) {
                CHECK(false);
                continue;
            }
            CHECK(is_fragmented(vf));
            std::string tag = std::string(post.id).substr(0, 5) + "_" + std::to_string(videos[k]->height);
            if (audios.empty()) verify(dir, tag, vf, "");
            for (size_t i = 0; i < audios.size(); ++i) verify(dir, tag + "_a" + std::to_string(i), vf, audios[i]);
        }
    }
    if (!std::getenv("PHX_KEEP")) fs::remove_all(dir);
    return check_done();
}
