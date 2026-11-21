// The parsers against the hand-made fixtures (tests/fixtures/reddit/*.json, Reddit's shapes) and
// the reviewed expected output (expected/*), plus the kind rule, picture selection and the tree.
#include <fstream>
#include <sstream>

#include "check.h"
#include "reddit/things.h"

using namespace phx;
using namespace phx::reddit;

namespace {
std::string slurp(const std::string &name) {
    std::ifstream in(std::string(PHX_FIXTURES) + "/reddit/" + name);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
std::vector<std::string> lines(const std::string &name) {
    std::vector<std::string> out;
    std::istringstream in(slurp(name));
    for (std::string l; std::getline(in, l);)
        if (!l.empty()) out.push_back(l);
    return out;
}
JsonDoc parse(const std::string &text) {
    JsonDoc d;
    std::string err;
    if (!JsonDoc::parse(text, d, err)) std::fprintf(stderr, "bad test json: %s\n", err.c_str());
    return d;
}
bool has(const std::string &s, const std::string &needle) { return s.find(needle) != std::string::npos; }

void same_lines(const std::vector<std::string> &got, const std::string &expected_file) {
    const std::vector<std::string> want = lines("expected/" + expected_file);
    CHECK_EQ(got.size(), want.size());
    for (size_t i = 0; i < got.size() && i < want.size(); i++) CHECK_EQ(got[i], want[i]);
}

Kind kind_of(const std::string &json) {
    JsonDoc d = parse(json);
    return post_kind(d.root());
}

void fixtures() {
    {  // one post of each kind, as a `post` reply would carry it, signed in as alice
        JsonDoc d = parse(slurp("listing_posts.json"));
        std::vector<std::string> got;
        for (Json c : d.root()["data"]["children"].items()) got.push_back(post_json(c["data"], "alice", true));
        same_lines(got, "posts.ndjson");
        // in a listing: no text, no markdown
        const std::string row = thing_json(d.root()["data"]["children"][size_t(0)], "alice", false);
        CHECK(has(row, R"("text":"","text_md":"")"));
        CHECK(has(row, R"("snippet":"Body with bold & a link.)"));
        // text_md only for the author
        CHECK(has(post_json(d.root()["data"]["children"][size_t(0)]["data"], "ALICE", true), R"("text_md":"Body with **bold** & a [link](/r/pics).\n\n> quoted\n\n)"));
        CHECK(has(post_json(d.root()["data"]["children"][size_t(0)]["data"], "bob", true), R"("mine":false)"));
        CHECK(has(post_json(d.root()["data"]["children"][size_t(0)]["data"], "", true), R"("text_md":"")"));
        // a few facts spelled out (all are in posts.ndjson too)
        CHECK(has(got[1], R"("thumb":{"url":"https://preview.redd.it/abc123.jpg?width=216&crop=smart&auto=webp&s=r216","w":216,"h":288})"));
        CHECK(has(got[1], R"("full":{"url":"https://preview.redd.it/abc123.jpg?width=1080&crop=smart&auto=webp&s=r1080","w":1080,"h":1440})"));  // source is 3024x4032
        CHECK(has(got[2], R"("media":"https://preview.redd.it/anim2bbb.gif?format=mp4&s=m2"}])"));  // the animated entry; the failed one is left out
        CHECK(has(got[3], R"("media":"https://v.redd.it/vid4dddd/DASHPlaylist.mpd","duration_s":42,"audio":true)"));
        CHECK(has(got[5], R"(lnk.jpg?width=640&crop=smart&auto=webp&s=l640")"));  // &amp; in Reddit's url
        CHECK(has(got[7], R"("poll":{"total":321,"ends":1700604800,"options":[{"text":"Yes","votes":-1},{"text":"No","votes":-1}]})"));
        CHECK(has(got[8], R"("kind":"video")"));
        CHECK(has(got[8], R"("crosspost_from":"videos")"));
        CHECK(has(got[10], R"("kind":"gif")"));
        CHECK(has(got[10], R"("nsfw":true,"spoiler":true)"));
    }
    {  // the comment tree: order and depths
        JsonDoc d = parse(slurp("post_comments.json"));
        std::vector<std::string> got;
        flatten_comments(d.root()[1]["data"]["children"], 0, "alice", got);
        same_lines(got, "tree.ndjson");
        const char *const order[] = {"\"id\":\"cl3\"", "\"id\":\"ca1\"", "\"id\":\"cb2\"", "\"id\":\"cc3\"", "\"id\":\"cd4\"",
                                     "\"parent\":\"t1_cd4\",\"depth\":4,\"count\":0,\"children\":[]",
                                     "\"parent\":\"t1_cc3\",\"depth\":3,\"count\":5", "\"parent\":\"t1_ca1\",\"depth\":1,\"count\":12",
                                     "\"id\":\"ck2\"", "\"parent\":\"t3_1selfaa\",\"depth\":0,\"count\":40"};
        CHECK_EQ(got.size(), size_t(10));
        for (size_t i = 0; i < got.size() && i < 10; i++) CHECK(has(got[i], order[i]));
        CHECK(has(got[2], R"("depth":1,"author":"alice","op":true,"mine":true)"));
        CHECK(has(got[2], R"("body_md":"OP here & thanks")"));
        CHECK(has(got[1], R"("body_md":"")"));  // not mine
        CHECK(has(got[8], R"("score_hidden":true)"));
        CHECK(has(got[8], R"("collapsed":true)"));
    }
    {  // morechildren: out of order in, display order out
        JsonDoc d = parse(slurp("morechildren.json"));
        const std::vector<std::string> got = order_more(d.root()["json"]["data"]["things"], "alice");
        same_lines(got, "more.ndjson");
        const char *const order[] = {"\"id\":\"cg7\"", "\"parent\":\"t1_cg7\",\"depth\":2", "\"id\":\"ch8\"", "\"id\":\"cq1\"",
                                     "\"id\":\"ct1\"", "\"id\":\"ci9\""};
        CHECK_EQ(got.size(), size_t(6));
        for (size_t i = 0; i < got.size() && i < 6; i++) CHECK(has(got[i], order[i]));
        CHECK(has(got[4], R"("depth":3)"));
    }
    const auto listing = [](const std::string &file, const std::string &me, bool inbox) {
        JsonDoc d = parse(slurp(file));
        std::vector<std::string> got;
        for (Json c : d.root()["data"]["children"].items()) got.push_back(thing_json(c, me, inbox));
        return got;
    };
    {
        const std::vector<std::string> c = listing("listing_comments.json", "alice", false);
        same_lines(c, "comments.ndjson");
        CHECK(has(c[0], R"("subreddit":"pics","link_id":"1imgbbb","link_title":"My cat")"));
        const std::vector<std::string> m = listing("listing_messages.json", "alice", true);
        same_lines(m, "messages.ndjson");
        CHECK(has(m[0], R"("name":"t4_msg1","kind":"message")"));
        CHECK(has(m[1], R"("kind":"comment_reply")"));
        CHECK(has(m[1], R"("context":"/r/AskReddit/comments/1selfaa/whats_a_small_thing/cw3/?context=3","parent":"t1_cb2")"));
        CHECK(has(m[2], R"("kind":"post_reply")"));
        CHECK(has(m[3], R"("kind":"mention")"));
        CHECK(has(m[4], R"("author":"","dest":"alice")"));  // from a subreddit
        const std::vector<std::string> s = listing("listing_subs.json", "", false);
        same_lines(s, "subs.ndjson");
        CHECK(has(s[0], R"("desc":"A place for pictures & photos. Second line.")"));
        CHECK(has(s[0], R"("active":-1,"icon":{"url":"https://styles.redditmedia.com/t5_2qh0u/styles/communityIcon_pics.png?width=256&s=c0ffee")"));
        const std::vector<std::string> u = listing("listing_users.json", "", false);
        same_lines(u, "users.ndjson");
        CHECK(has(u[1], R"("name":"gone_user")"));
        CHECK(has(u[1], R"("suspended":true)"));
    }
    {
        JsonDoc d = parse(slurp("sub_about.json"));
        same_lines({sub_json(d.root()["data"], true)}, "sub_about.json");
        CHECK(has(sub_json(d.root()["data"], true), R"("submit_text":"Pictures only.\nNo screenshots.","allow":"link")"));
        CHECK(!has(sub_json(d.root()["data"], false), "\"about\""));
        JsonDoc u = parse(slurp("user_about.json"));
        same_lines({user_json(u.root()["data"])}, "user_about.json");
    }
    {  // what comment, edit and submit answer: the same parsers
        JsonDoc c = parse(slurp("comment_reply.json"));
        CHECK(has(comment_json(c.root()["json"]["data"]["things"][size_t(0)]["data"], 0, "alice"),
                  R"("id":"cz9","name":"t1_cz9","parent":"t1_ca1","depth":0,"author":"alice","op":true,"mine":true,"body":"<html>New <i>reply</i> &amp; more</html>","body_md":"New *reply* & more")"));
        JsonDoc m = parse(slurp("message_reply.json"));
        CHECK(has(msg_json(m.root()["json"]["data"]["things"][size_t(0)]), R"("name":"t4_msg9","kind":"message","author":"alice","dest":"bob")"));
        JsonDoc e = parse(slurp("edit_post.json"));
        const std::string ep = post_json(e.root()["json"]["data"]["things"][size_t(0)]["data"], "alice", true);
        CHECK(has(ep, R"("text":"<html>New body</html>","text_md":"New body")"));
    }
}

void kinds() {
    // Reddit's own video first, before gallery and self
    Kind k = kind_of(R"({"media":{"reddit_video":{"dash_url":"https://v.redd.it/abc/DASHPlaylist.mpd?a=1&v=1","duration":5,"has_audio":false}},
                        "is_gallery":true,"gallery_data":{"items":[{"media_id":"x"}]},"is_self":true})");
    CHECK_EQ(k.kind, std::string("video"));
    CHECK_EQ(k.media, std::string("https://v.redd.it/abc/DASHPlaylist.mpd"));
    CHECK_EQ(k.duration_s, int64_t(5));
    CHECK(!k.audio);
    k = kind_of(R"({"secure_media":{"reddit_video":{"fallback_url":"https://v.redd.it/xyz/DASH_480.mp4?source=fallback","is_gif":true}}})");
    CHECK_EQ(k.kind, std::string("gif"));
    CHECK_EQ(k.media, std::string("https://v.redd.it/xyz/DASHPlaylist.mpd"));
    CHECK(k.audio);  // Reddit did not say
    k = kind_of(R"({"media":{"reddit_video":{}},"url":"https://v.redd.it/onlyurl"})");
    CHECK_EQ(k.media, std::string("https://v.redd.it/onlyurl/DASHPlaylist.mpd"));
    // gallery before poll, poll before self, self before a picture
    CHECK_EQ(kind_of(R"({"is_gallery":true,"gallery_data":{"items":[{"media_id":"x"}]},"poll_data":{},"is_self":true})").kind, std::string("gallery"));
    CHECK_EQ(kind_of(R"({"is_gallery":true,"gallery_data":null,"is_self":false,"url":"https://www.reddit.com/gallery/x"})").kind, std::string("link"));
    CHECK_EQ(kind_of(R"({"poll_data":{"options":[]},"is_self":true})").kind, std::string("poll"));
    CHECK_EQ(kind_of(R"({"is_self":true,"post_hint":"image","url":"https://i.redd.it/a.jpg"})").kind, std::string("self"));
    // a picture with an MP4 variant
    // The MP4 rendition: the largest within 720p; the smallest when all are larger.
    CHECK_EQ(kind_of(R"({"post_hint":"image","url":"https://i.redd.it/g.gif","preview":{"images":[{"variants":{"mp4":{
        "source":{"url":"https://p/src","width":1280,"height":964},
        "resolutions":[{"url":"https://p/108","width":108,"height":81},{"url":"https://p/640","width":640,"height":482},{"url":"https://p/320","width":320,"height":241}]}}}]}})").media,
             std::string("https://p/640"));
    CHECK_EQ(kind_of(R"({"post_hint":"image","url":"https://i.redd.it/g.gif","preview":{"images":[{"variants":{"mp4":{
        "source":{"url":"https://p/src","width":750,"height":480},"resolutions":[{"url":"https://p/640","width":640,"height":410}]}}}]}})").media,
             std::string("https://p/src"));
    CHECK_EQ(kind_of(R"({"post_hint":"image","url":"https://i.redd.it/g.gif","preview":{"images":[{"variants":{"mp4":{
        "source":{"url":"https://p/src","width":2000,"height":1500},"resolutions":[{"url":"https://p/960","width":960,"height":720}]}}}]}})").media,
             std::string("https://p/960"));
    CHECK_EQ(kind_of(R"({"post_hint":"image","url":"https://i.redd.it/g.gif","preview":{"images":[{"variants":{"mp4":{
        "source":{"url":"https://p/src","width":3000,"height":2000},"resolutions":[{"url":"https://p/1600","width":1600,"height":1066},{"url":"https://p/2000","width":2000,"height":1333}]}}}]}})").media,
             std::string("https://p/1600"));   // none fits: the smallest
    const char *gif = R"({"post_hint":"image","url":"https://i.redd.it/g.gif","preview":{"images":[{"variants":{"mp4":{"source":{"url":"https://preview.redd.it/g.gif?format=mp4&amp;s=1"}}}}]}})";
    k = kind_of(gif);
    CHECK_EQ(k.kind, std::string("gif"));
    CHECK_EQ(k.media, std::string("https://preview.redd.it/g.gif?format=mp4&s=1"));
    // ... with Reddit's own transcode next to it: that one (v.redd.it plays today)
    k = kind_of(R"({"url":"https://i.redd.it/g.gif","preview":{"images":[{"variants":{"mp4":{"source":{"url":"https://preview.redd.it/g.gif?format=mp4"}}}}],
                   "reddit_video_preview":{"dash_url":"https://v.redd.it/t1/DASHPlaylist.mpd","duration":3}}})");
    CHECK_EQ(k.kind, std::string("gif"));
    CHECK_EQ(k.media, std::string("https://v.redd.it/t1/DASHPlaylist.mpd"));
    CHECK_EQ(k.duration_s, int64_t(3));
    // an MP4 variant on a link that is not a picture: not a gif
    CHECK_EQ(kind_of(R"({"post_hint":"link","url":"https://example.com/article","preview":{"images":[{"variants":{"mp4":{"source":{"url":"https://x/y.gif?format=mp4"}}}}]}})").kind,
             std::string("link"));
    // pictures
    CHECK_EQ(kind_of(R"({"post_hint":"image","url":"https://example.com/view?id=1"})").kind, std::string("image"));
    CHECK_EQ(kind_of(R"({"url":"https://example.com/a/B.PNG?x=1"})").kind, std::string("image"));
    CHECK_EQ(kind_of(R"({"url":"https://example.com/a.jpeg"})").kind, std::string("image"));
    CHECK_EQ(kind_of(R"({"url":"https://i.redgifs.com/i/somegif.jpg"})").kind, std::string("image"));  // a picture comes first
    // the hosts the media module resolves
    k = kind_of(R"({"url":"https://i.imgur.com/AbC.gifv","post_hint":"link"})");
    CHECK_EQ(k.kind, std::string("gif"));
    CHECK_EQ(k.media, std::string("https://i.imgur.com/AbC.gifv"));
    CHECK_EQ(kind_of(R"({"url":"https://i.imgur.com/AbC.mp4"})").kind, std::string("gif"));
    for (const char *v : {"https://redgifs.com/watch/happyfox", "https://www.redgifs.com/ifr/happyfox", "https://v3.redgifs.com/watch/happyfox",
                          "https://streamable.com/moo", "https://example.com/clip.mp4?x=1"}) {
        k = kind_of(std::string(R"({"url":")") + v + R"("})");
        CHECK_EQ(k.kind, std::string("video"));
        CHECK_EQ(k.media, std::string(v));
    }
    // Reddit's video preview of an embed, last
    k = kind_of(R"({"url":"https://www.youtube.com/watch?v=x","preview":{"reddit_video_preview":{"fallback_url":"https://v.redd.it/emb/DASH_360.mp4","duration":30}}})");
    CHECK_EQ(k.kind, std::string("video"));
    CHECK_EQ(k.media, std::string("https://v.redd.it/emb/DASHPlaylist.mpd"));
    CHECK_EQ(k.duration_s, int64_t(30));
    CHECK_EQ(kind_of(R"({"url":"https://www.youtube.com/watch?v=x"})").kind, std::string("link"));
    CHECK_EQ(kind_of("{}").kind, std::string("link"));
    CHECK_EQ(kind_of("[1,2]").kind, std::string("link"));
    // a closed poll shows its votes
    JsonDoc p = parse(R"({"is_self":true,"poll_data":{"options":[{"text":"A","vote_count":3},{"text":"B","vote_count":0}],"total_vote_count":3,"voting_end_timestamp":1700000000000}})");
    CHECK(has(post_json(p.root(), "", false), R"("poll":{"total":3,"ends":1700000000,"options":[{"text":"A","votes":3},{"text":"B","votes":0}]})"));
}

void pictures() {
    const auto img = [](int64_t w, int64_t h) { return Image{"u" + std::to_string(w) + "x" + std::to_string(h), w, h}; };
    Pictures p = pick_pictures({}, {});
    CHECK(p.thumb.url.empty() && p.preview.url.empty() && p.full.url.empty());
    p = pick_pictures({}, img(150, 100));  // one small picture: it is everything
    CHECK_EQ(p.thumb.url, std::string("u150x100"));
    CHECK_EQ(p.preview.url, std::string("u150x100"));
    CHECK_EQ(p.full.url, std::string("u150x100"));
    p = pick_pictures({img(108, 81), img(216, 162), img(320, 240)}, img(4000, 3000));
    CHECK_EQ(p.thumb.url, std::string("u216x162"));
    CHECK_EQ(p.preview.url, std::string("u320x240"));
    CHECK_EQ(p.full.url, std::string("u320x240"));  // the source is too big: the largest rendition
    p = pick_pictures({img(108, 60), img(150, 80)}, {});
    CHECK_EQ(p.thumb.url, std::string("u150x80"));  // none reaches 200: the largest below
    p = pick_pictures({img(960, 540), img(1080, 608)}, img(3000, 1688));
    CHECK_EQ(p.preview.url, std::string("u960x540"));  // none up to 720: the smallest above
    p = pick_pictures({img(640, 1481), img(1080, 2500)}, img(1440, 3333));  // a tall one
    CHECK_EQ(p.full.url, std::string("u640x1481"));
    p = pick_pictures({img(1080, 2500)}, img(1440, 3333));  // nothing fits: the largest rendition
    CHECK_EQ(p.full.url, std::string("u1080x2500"));
    p = pick_pictures({img(216, 100), Image{"other", 216, 100}}, {});
    CHECK_EQ(p.thumb.url, std::string("u216x100"));  // ties: the first
    p = pick_pictures({Image{"", 216, 100}}, img(50, 50));
    CHECK_EQ(p.thumb.url, std::string("u50x50"));  // entries without a url are skipped
    // `thumbnail` when there is no preview; not the words
    JsonDoc t = parse(R"({"thumbnail":"https://b.thumbs.redditmedia.com/t.jpg","thumbnail_width":140,"thumbnail_height":105})");
    CHECK(has(post_json(t.root(), "", false), R"("thumb":{"url":"https://b.thumbs.redditmedia.com/t.jpg","w":140,"h":105})"));
    JsonDoc w = parse(R"({"thumbnail":"self"})");
    CHECK(has(post_json(w.root(), "", false), R"("thumb":{"url":"","w":0,"h":0})"));
}

void robust() {
    // nothing, or the wrong types everywhere: defaults, no crash
    CHECK(has(post_json(Json(), "", true), R"("t":"post","id":"","name":"","kind":"link")"));
    JsonDoc bad = parse(R"({"id":5,"title":["x"],"author":null,"score":"12","edited":"yes","likes":"up","preview":{"images":"no"},
                            "media_metadata":7,"gallery_data":{"items":[{"media_id":"zz"}]},"is_gallery":true,"crosspost_parent_list":[]})");
    const std::string p = post_json(bad.root(), "", true);
    CHECK(has(p, R"("author":"[deleted]")"));
    CHECK(has(p, R"("score":12)"));
    CHECK(has(p, R"("kind":"gallery")"));
    CHECK(has(p, R"("gallery":[])"));
    CHECK(has(comment_json(Json(), 3, "alice"), R"("depth":3,"author":"[deleted]","op":false,"mine":false)"));
    JsonDoc k = parse(R"([{"kind":"LiveUpdate","data":{}},{"kind":"t3","data":"x"},{"kind":"t6","data":{}},{"data":{}}])");
    for (Json c : k.root().items()) CHECK_EQ(thing_json(c, "", false), std::string());
    // a cycle of parents has no root: left out, and no hang
    JsonDoc cyc = parse(R"([{"kind":"t1","data":{"name":"t1_a","id":"a","parent_id":"t1_b"}},{"kind":"t1","data":{"name":"t1_b","id":"b","parent_id":"t1_a"}},
                            {"kind":"t1","data":{"name":"t1_c","id":"c","parent_id":"t1_x"}},{"kind":"t1","data":{"name":"t1_d","id":"d","parent_id":"t1_c"}}])");
    const std::vector<std::string> o = order_more(cyc.root(), "");
    CHECK_EQ(o.size(), size_t(2));
    if (o.size() == 2) {
        CHECK(has(o[0], R"("id":"c")") && has(o[0], R"("depth":0)"));  // no depth from Reddit: guessed from the parent
        CHECK(has(o[1], R"("id":"d")") && has(o[1], R"("depth":1)"));
    }
    // a deep chain: bounded, no stack overflow
    std::string deep = "{\"kind\":\"t1\",\"data\":{\"id\":\"z\",\"replies\":\"\"}}";
    for (int i = 0; i < 400; i++) deep = "{\"kind\":\"t1\",\"data\":{\"id\":\"x\",\"replies\":{\"data\":{\"children\":[" + deep + "]}}}}";
    JsonDoc dd = parse("[" + deep + "]");
    std::vector<std::string> flat;
    flatten_comments(dd.root(), 0, "", flat);
    CHECK_EQ(flat.size(), size_t(201));
}

}  // namespace

int main() {
    fixtures();
    kinds();
    pictures();
    robust();
    return check_done();
}
