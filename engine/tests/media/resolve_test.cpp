// The resolvers' pure parts: classify_url for every url form, and the API answers (fixtures).
#include <fstream>
#include <sstream>

#include "check.h"
#include "media/resolve.h"

using namespace phx;

namespace {
std::string fixture(const char *name) {
    std::ifstream in(std::string(PHX_FIXTURES) + "/media/" + name);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
const char *kDash = "https://v.redd.it/abc123/DASHPlaylist.mpd";
}  // namespace

int main() {
    auto t = [](const char *u) { return classify_url(u); };
    // v.redd.it
    CHECK(t(kDash).host == Host::Dash);
    CHECK_EQ(t(kDash).url, std::string(kDash));
    CHECK_EQ(t("https://v.redd.it/abc123").url, std::string(kDash));
    CHECK_EQ(t("https://v.redd.it/abc123/").url, std::string(kDash));
    CHECK_EQ(t("https://v.redd.it/abc123/DASH_720.mp4?source=fallback").url, std::string(kDash));
    CHECK_EQ(t("https://v.redd.it/abc123/HLSPlaylist.m3u8?a=1&b=2").url, std::string(kDash));
    CHECK_EQ(t("http://V.REDD.IT/abc123/DASH_audio.mp4").url, std::string(kDash));
    CHECK(t("https://v.redd.it/").host == Host::None);
    CHECK(t("https://v.redd.it.evil.com/abc123").host == Host::None);
    // direct files
    for (const char *u : {"https://preview.redd.it/x.mp4", "https://external-preview.redd.it/y.mp4?format=mp4&s=abc",
                          "https://i.redd.it/z.mp4", "https://i.imgur.com/Ab1.mp4", "https://example.com/a/b/c.MP4",
                          "http://cdn.example.org/v.mp4?x=1#frag"}) {
        const Target r = t(u);
        CHECK(r.host == Host::File);
        CHECK_EQ(r.url.rfind("http", 0), size_t(0));
    }
    CHECK_EQ(t("http://cdn.example.org/v.mp4?x=1#frag").url, "http://cdn.example.org/v.mp4?x=1");
    // Reddit's MP4 rendition of a gif: the path ends .gif, the query says format=mp4.
    CHECK(t("https://preview.redd.it/abc.gif?format=mp4&s=0123").host == Host::File);
    CHECK_EQ(t("https://preview.redd.it/abc.gif?width=640&format=mp4&s=0123").url, "https://preview.redd.it/abc.gif?width=640&format=mp4&s=0123");
    CHECK(t("https://preview.redd.it/abc.gif?format=png8&s=0123").host == Host::None);
    CHECK(t("https://example.com/abc.gif?format=mp4").host == Host::None);
    CHECK_EQ(t("https://i.imgur.com/Ab1.gifv").url, "https://i.imgur.com/Ab1.mp4");
    CHECK_EQ(t("http://i.imgur.com/Ab1.gifv?x=1").url, "https://i.imgur.com/Ab1.mp4");
    CHECK(t("https://example.com/page.html?f=a.mp4").host == Host::None);
    CHECK(t("https://i.imgur.com/Ab1.jpg").host == Host::None);
    // redgifs
    for (const char *u : {"https://redgifs.com/watch/SomeBigName", "https://www.redgifs.com/watch/SomeBigName",
                          "https://www.redgifs.com/ifr/SomeBigName", "https://v3.redgifs.com/watch/somebigname",
                          "https://i.redgifs.com/i/SomeBigName.jpg", "https://www.redgifs.com/watch/SomeBigName?utm=x"}) {
        const Target r = t(u);
        CHECK(r.host == Host::Redgifs);
        CHECK_EQ(r.id, "somebigname");
    }
    CHECK(t("https://www.redgifs.com/users/foo").host == Host::None);
    CHECK(t("https://notredgifs.com/watch/x").host == Host::None);
    // streamable
    CHECK(t("https://streamable.com/moo").host == Host::Streamable);
    CHECK_EQ(t("https://streamable.com/moo").id, "moo");
    CHECK_EQ(t("https://www.streamable.com/moo?x=1").id, "moo");
    CHECK_EQ(t("https://streamable.com/e/moo").id, "moo");
    CHECK(t("https://streamable.com/").host == Host::None);
    // anything else
    CHECK(t("https://www.youtube.com/watch?v=x").host == Host::None);
    CHECK(t("ftp://x/y.mp4").host == Host::None);
    CHECK(t("file:///a.mp4").host == Host::None);
    CHECK(t("").host == Host::None);
    CHECK(t("https://user@v.redd.it/abc").host == Host::None);

    // redgifs answers
    std::string token, url;
    CHECK(parse_redgifs_token(fixture("redgifs_token.json"), token));
    CHECK_EQ(token, "eyJ0eXAi.fake.token");
    CHECK(!parse_redgifs_token("{}", token));
    CHECK(!parse_redgifs_token("not json", token));
    const std::string gif = fixture("redgifs_gif.json");
    CHECK(parse_redgifs_gif(gif, 480, url));
    CHECK_EQ(url, "https://media.redgifs.com/CompleteTestyDeermouse-mobile.mp4");
    CHECK(parse_redgifs_gif(gif, 360, url));
    CHECK_EQ(url, "https://media.redgifs.com/CompleteTestyDeermouse-mobile.mp4");
    CHECK(parse_redgifs_gif(gif, 720, url));
    CHECK_EQ(url, "https://media.redgifs.com/CompleteTestyDeermouse.mp4");
    CHECK(parse_redgifs_gif(R"({"gif":{"urls":{"hd":"https://h/hd.mp4"}}})", 480, url));  // falls back
    CHECK_EQ(url, "https://h/hd.mp4");
    CHECK(parse_redgifs_gif(R"({"gif":{"urls":{"sd":"https://h/sd.mp4"}}})", 1080, url));
    CHECK_EQ(url, "https://h/sd.mp4");
    CHECK(!parse_redgifs_gif(R"({"gif":{"urls":{}}})", 480, url));
    CHECK(!parse_redgifs_gif(R"({"error":{"code":"x"}})", 480, url));

    // streamable answers (the fixture has mp4 and mp4-mobile, the mobile one with a // url)
    const std::string st = fixture("streamable_moo.json");
    CHECK(parse_streamable(st, 480, url));
    CHECK_EQ(url.rfind("https://cdn-cf-west.streamable.com/video/mobile/", 0), size_t(0));
    CHECK(parse_streamable(st, 720, url));
    CHECK_EQ(url.rfind("https://cdn-cf-west.streamable.com/video/f6441ae0", 0), size_t(0));
    CHECK(parse_streamable(R"({"files":{"mp4":{"url":"//cdn/x.mp4"}}})", 480, url));  // no mobile: mp4
    CHECK_EQ(url, "https://cdn/x.mp4");
    CHECK(parse_streamable(R"({"files":{"mp4-mobile":{"url":"https://m/x.mp4"}}})", 1080, url));
    CHECK_EQ(url, "https://m/x.mp4");
    CHECK(parse_streamable(R"({"files":{"mp4":{"url":"https:https://cdn/x.mp4?a=1"}}})", 720, url));  // as the API sent it
    CHECK_EQ(url, "https://cdn/x.mp4?a=1");
    CHECK(!parse_streamable(R"({"files":{}})", 480, url));
    CHECK(!parse_streamable("[]", 480, url));
    return check_done();
}
