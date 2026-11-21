// Every form of `media` this module hands out (a post's, a gallery entry's, route's video) fed to
// the media module's classify_url: the two must agree. resolve.cpp is compiled in (it needs only
// net and util), so the reddit library gains no dependency on media.
#include <fstream>
#include <sstream>

#include "../../src/media/resolve.cpp"
#include "check.h"
#include "reddit/things.h"
#include "reddit/url.h"

using namespace phx;

namespace {
std::string slurp(const std::string &name) {
    std::ifstream in(std::string(PHX_FIXTURES) + "/reddit/" + name);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
void collect(const std::string &post, std::vector<std::string> &out) {
    JsonDoc d;
    std::string e;
    if (!JsonDoc::parse(post, d, e)) return;
    if (!d.root()["media"].str().empty()) out.push_back(d.root()["media"].string());
    for (Json g : d.root()["gallery"].items())
        if (!g["media"].str().empty()) out.push_back(g["media"].string());
}
}  // namespace

int main() {
    std::vector<std::string> forms;
    JsonDoc d;
    std::string e;
    CHECK(JsonDoc::parse(slurp("listing_posts.json"), d, e));
    for (Json c : d.root()["data"]["children"].items()) collect(reddit::post_json(c["data"], "", true), forms);
    for (const char *text : {
             R"({"media":{"reddit_video":{"dash_url":"https://v.redd.it/abc/DASHPlaylist.mpd?a=1"}}})",
             R"({"url":"https://i.imgur.com/AbC.gifv"})", R"({"url":"https://i.imgur.com/AbC.mp4"})",
             R"({"url":"https://redgifs.com/watch/happyfox"})", R"({"url":"https://www.redgifs.com/ifr/happyfox"})",
             R"({"url":"https://v3.redgifs.com/watch/happyfox"})", R"({"url":"https://streamable.com/moo"})",
             R"({"url":"https://example.com/clip.mp4?x=1"})",
             R"({"url":"https://youtube.com/x","preview":{"reddit_video_preview":{"fallback_url":"https://v.redd.it/emb/DASH_360.mp4"}}})"}) {
        JsonDoc p;
        CHECK(JsonDoc::parse(text, p, e));
        collect(reddit::post_json(p.root(), "", false), forms);
    }
    for (const char *u : {"https://v.redd.it/abc123", "https://i.redgifs.com/i/happyfox.jpg", "https://streamable.com/e/moo"}) {
        JsonDoc r;
        CHECK(JsonDoc::parse(reddit::route(u), r, e));
        CHECK_EQ(r.root()["kind"].string(), std::string("video"));
        forms.push_back(r.root()["media"].string());
    }
    CHECK(forms.size() >= 14);
    for (const std::string &f : forms) {
        if (classify_url(f).host != Host::None) continue;
        std::fprintf(stderr, "classify_url does not resolve %s\n", f.c_str());
        CHECK(false);
    }
    return check_done();
}
