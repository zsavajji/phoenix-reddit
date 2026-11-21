#include "check.h"
#include "mp4/mpd.h"

#include <cmath>
#include <fstream>
#include <sstream>

using namespace phx::mp4;

static std::string fixture(const char *name) {
    std::ifstream f(std::string(PHX_FIXTURES) + "/mp4/" + name, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

static std::string url_of(const Rendition *r) { return r ? r->url : "(none)"; }

// A minimal MPD around one video BaseURL, to test URL resolution.
static std::string one(const std::string &base_url, const std::string &mpd_url) {
    std::string xml = "<MPD><Period><AdaptationSet contentType=\"video\"><Representation codecs=\"avc1\" "
                      "height=\"1\"><BaseURL>" + base_url + "</BaseURL></Representation></AdaptationSet>"
                      "</Period></MPD>";
    Mpd m;
    std::string err;
    if (!parse_mpd(xml, mpd_url, m, err) || m.video.size() != 1) return "(fail: " + err + ")";
    return m.video[0].url;
}

static double dur(const std::string &d) {
    Mpd m;
    std::string err;
    parse_mpd("<MPD mediaPresentationDuration=\"" + d + "\"><Representation mimeType=\"video/mp4\">"
              "<BaseURL>v.mp4</BaseURL></Representation></MPD>", "https://h/", m, err);
    return m.duration_s;
}

int main() {
    Mpd m;
    std::string err;

    // ---- v.redd.it, portrait, video + two audios ----
    std::string a = fixture("5o5cu4n0upeb1.mpd");
    CHECK(parse_mpd(a, "https://v.redd.it/5o5cu4n0upeb1/DASHPlaylist.mpd", m, err));
    CHECK_EQ(err, std::string());
    CHECK_EQ(m.video.size(), size_t(5));
    CHECK_EQ(m.audio.size(), size_t(2));
    CHECK_EQ(m.duration_s, 15.0);
    if (m.video.size() == 5 && m.audio.size() == 2) {
        CHECK_EQ(m.video[0].url, std::string("https://v.redd.it/5o5cu4n0upeb1/DASH_220.mp4"));
        CHECK_EQ(m.video[0].width, 220);
        CHECK_EQ(m.video[0].height, 392);
        CHECK_EQ(m.video[0].bandwidth, 260778);
        CHECK_EQ(m.video[0].codecs, std::string("avc1.4d401e"));
        CHECK_EQ(m.video[4].url, std::string("https://v.redd.it/5o5cu4n0upeb1/DASH_720.mp4"));
        CHECK_EQ(m.video[4].height, 1280);
        CHECK_EQ(m.audio[0].url, std::string("https://v.redd.it/5o5cu4n0upeb1/DASH_AUDIO_64.mp4"));
        CHECK_EQ(m.audio[0].bandwidth, 66824);
        CHECK_EQ(m.audio[0].codecs, std::string("mp4a.40.2"));
        CHECK_EQ(m.audio[0].width, 0);
        CHECK_EQ(m.audio[1].url, std::string("https://v.redd.it/5o5cu4n0upeb1/DASH_AUDIO_128.mp4"));
    }
    // Heights are those of a portrait video: "720p" (DASH_720) is 1280 tall.
    CHECK_EQ(url_of(pick_video(m, 480)), std::string("https://v.redd.it/5o5cu4n0upeb1/DASH_480.mp4"));   // portrait: 480x854
    CHECK_EQ(url_of(pick_video(m, 720)), std::string("https://v.redd.it/5o5cu4n0upeb1/DASH_720.mp4"));
    CHECK_EQ(url_of(pick_video(m, 100)), std::string("https://v.redd.it/5o5cu4n0upeb1/DASH_220.mp4"));
    CHECK_EQ(url_of(pick_video(m, 5000)), std::string("https://v.redd.it/5o5cu4n0upeb1/DASH_720.mp4"));
    CHECK_EQ(url_of(pick_audio(m, 100000)), std::string("https://v.redd.it/5o5cu4n0upeb1/DASH_AUDIO_64.mp4"));
    CHECK_EQ(url_of(pick_audio(m, 133064)), std::string("https://v.redd.it/5o5cu4n0upeb1/DASH_AUDIO_128.mp4"));
    CHECK_EQ(url_of(pick_audio(m, 1)), std::string("https://v.redd.it/5o5cu4n0upeb1/DASH_AUDIO_64.mp4"));

    // ---- v.redd.it, landscape, video only; the MPD url has a query ----
    std::string b = fixture("p5rowtg41iub1.mpd");
    CHECK(parse_mpd(b, "https://v.redd.it/p5rowtg41iub1/DASHPlaylist.mpd?a=1", m, err));
    CHECK_EQ(m.video.size(), size_t(5));
    CHECK_EQ(m.audio.size(), size_t(0));
    CHECK(std::fabs(m.duration_s - 14.100000381) < 1e-9);
    CHECK_EQ(url_of(pick_video(m, 480)), std::string("https://v.redd.it/p5rowtg41iub1/DASH_480.mp4"));
    if (const Rendition *r = pick_video(m, 480)) {
        CHECK_EQ(r->width, 592);
        CHECK_EQ(r->height, 480);
        CHECK_EQ(r->bandwidth, 120753);
    }
    CHECK_EQ(url_of(pick_video(m, 720)), std::string("https://v.redd.it/p5rowtg41iub1/DASH_720.mp4"));
    CHECK(pick_audio(m, 1000000) == nullptr);

    // ---- inheritance, quotes, entities, BaseURL at every level ----
    CHECK(parse_mpd(fixture("inherit.mpd"), "https://v.redd.it/abc/DASHPlaylist.mpd", m, err));
    CHECK_EQ(m.duration_s, 62.5);
    CHECK_EQ(m.video.size(), size_t(3));   // the SegmentTemplate one and the second Period are skipped
    CHECK_EQ(m.audio.size(), size_t(2));
    if (m.video.size() == 3 && m.audio.size() == 2) {
        CHECK_EQ(m.video[0].url, std::string("https://cdn.example.com/v/media/DASH_360.mp4?a=1&b=2"));
        CHECK_EQ(m.video[0].width, 640);
        CHECK_EQ(m.video[0].height, 360);
        CHECK_EQ(m.video[0].codecs, std::string("avc1.4d401f"));
        CHECK_EQ(m.video[0].bandwidth, 800000);
        CHECK_EQ(m.video[1].url, std::string("https://other.example.net/x/DASH_720.mp4"));
        CHECK_EQ(m.video[1].width, 1280);
        CHECK_EQ(m.video[1].height, 720);
        CHECK_EQ(m.video[2].url, std::string("https://cdn.example.com/v/media/sub/DASH_240.mp4"));
        CHECK_EQ(m.video[2].codecs, std::string("avc1.42c01e"));
        CHECK_EQ(m.audio[0].url, std::string("https://cdn.example.com/root/audio/a64.mp4"));
        CHECK_EQ(m.audio[0].codecs, std::string("mp4a.40.2"));
        CHECK_EQ(m.audio[1].url, std::string("https://cdn.example.com/root/audio/"));
        CHECK_EQ(m.audio[1].bandwidth, 128000);
    }
    CHECK_EQ(url_of(pick_video(m, 480)), std::string("https://cdn.example.com/v/media/DASH_360.mp4?a=1&b=2"));
    CHECK_EQ(url_of(pick_video(m, 239)), std::string("https://cdn.example.com/v/media/sub/DASH_240.mp4"));
    CHECK_EQ(url_of(pick_video(m, 720)), std::string("https://other.example.net/x/DASH_720.mp4"));
    CHECK_EQ(url_of(pick_audio(m, 100000)), std::string("https://cdn.example.com/root/audio/a64.mp4"));
    CHECK_EQ(url_of(pick_audio(m, 128000)), std::string("https://cdn.example.com/root/audio/"));

    // ---- older Reddit style: no contentType, extension-less names, codecs the phone lacks ----
    CHECK(parse_mpd(fixture("old_reddit.mpd"), "https://v.redd.it/old123/DASHPlaylist.mpd", m, err));
    CHECK_EQ(m.duration_s, 3723.5);
    CHECK_EQ(m.video.size(), size_t(3));
    CHECK_EQ(m.audio.size(), size_t(2));
    CHECK_EQ(url_of(pick_video(m, 1080)), std::string("https://v.redd.it/old123/DASH_720"));   // not HEVC
    CHECK_EQ(url_of(pick_video(m, 480)), std::string("https://v.redd.it/old123/DASH_480"));
    CHECK_EQ(url_of(pick_video(m, 10)), std::string("https://v.redd.it/old123/DASH_480"));
    CHECK_EQ(url_of(pick_audio(m, 1000000)), std::string("https://v.redd.it/old123/audio"));   // not opus
    if (m.audio.size() == 2) CHECK_EQ(m.audio[1].url, std::string("https://v.redd.it/old123/DASH_audio.mp4"));
    Mpd hevc_only;
    CHECK(parse_mpd("<MPD><Period><AdaptationSet contentType='video'><Representation codecs='hvc1' height='720'>"
                    "<BaseURL>h.mp4</BaseURL></Representation></AdaptationSet><AdaptationSet contentType='audio'>"
                    "<Representation codecs='opus' bandwidth='1'><BaseURL>o.mp4</BaseURL></Representation>"
                    "</AdaptationSet></Period></MPD>", "https://h/x.mpd", hevc_only, err));
    CHECK(pick_video(hevc_only, 720) == nullptr);
    CHECK(pick_audio(hevc_only, 1000) == nullptr);
    CHECK(pick_video(Mpd(), 720) == nullptr);

    // ---- not an MPD, no video ----
    CHECK(!parse_mpd("", "https://h/", m, err));
    CHECK_EQ(err, std::string("not an MPD"));
    CHECK(!parse_mpd("<html><body><p>Too Many Requests</p></body></html>", "https://h/", m, err));
    CHECK_EQ(err, std::string("not an MPD"));
    CHECK(!parse_mpd("<MPD><Period><AdaptationSet contentType='audio'><Representation codecs='mp4a.40.2'>"
                     "<BaseURL>a.mp4</BaseURL></Representation></AdaptationSet></Period></MPD>", "https://h/", m, err));
    CHECK_EQ(err, std::string("no video Representation"));
    CHECK(m.audio.empty());   // out is reset on failure too

    // ---- URL resolution ----
    CHECK_EQ(one("DASH_480.mp4?source=fallback", "https://v.redd.it/x/DASHPlaylist.mpd"),
             std::string("https://v.redd.it/x/DASH_480.mp4?source=fallback"));
    CHECK_EQ(one("../../../y.mp4", "https://h.com/a/b/c.mpd"), std::string("https://h.com/y.mp4"));
    CHECK_EQ(one("//cdn.h.com/y.mp4", "https://h.com/a/c.mpd"), std::string("https://cdn.h.com/y.mp4"));
    CHECK_EQ(one("/y.mp4", "https://h.com:8443/a/c.mpd?q#f"), std::string("https://h.com:8443/y.mp4"));
    CHECK_EQ(one("y.mp4", "https://h.com"), std::string("https://h.com/y.mp4"));
    CHECK_EQ(one("HTTP://Other/y.mp4", "https://h.com/"), std::string("HTTP://Other/y.mp4"));
    CHECK_EQ(one("a&amp;b&lt;&#x41;&#66;&bogus;.mp4", "https://h/"), std::string("https://h/a&b<AB&bogus;.mp4"));

    // ---- ISO 8601 durations ----
    CHECK_EQ(dur("PT14.1S"), 14.1);
    CHECK_EQ(dur("PT1M2.5S"), 62.5);
    CHECK_EQ(dur("PT1H"), 3600.0);
    CHECK_EQ(dur("PT2H0M0.25S"), 7200.25);
    CHECK_EQ(dur("P1DT1S"), 86401.0);
    CHECK_EQ(dur("PT.5S"), 0.5);
    CHECK_EQ(dur("P1Y"), 0.0);
    CHECK_EQ(dur("PT1.2.3S"), 0.0);
    CHECK_EQ(dur("PT5"), 0.0);
    CHECK_EQ(dur("15"), 0.0);
    CHECK_EQ(dur(""), 0.0);

    // ---- every prefix of a real MPD: no crash, and what is returned is consistent ----
    int partial = 0;
    for (size_t n = 0; n <= a.size(); ++n) {
        Mpd p;
        if (parse_mpd(std::string_view(a).substr(0, n), "https://v.redd.it/5o5cu4n0upeb1/DASHPlaylist.mpd", p, err)) {
            ++partial;
            for (const auto &r : p.video) CHECK(r.url.rfind("https://v.redd.it/5o5cu4n0upeb1/DASH_", 0) == 0);
        } else {
            CHECK(!err.empty());
        }
    }
    CHECK(partial > 0);
    // Garbage with '<' everywhere.
    static const char bits[] = "<<MPD <Representation a='<' b=\"/>\" <BaseURL>&#xFFFFFFFF;&#0;</";
    std::string junk;
    for (size_t i = 0; i < 5000; ++i) junk += bits[i * 7 % (sizeof bits - 1)];
    parse_mpd(junk, "https://h/", m, err);

    return check_done();
}
