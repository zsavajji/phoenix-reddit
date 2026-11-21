// The form encoder, the listing path check, media_url and `route`, table by table.
#include "check.h"
#include "reddit/url.h"

using namespace phx::reddit;

namespace {
std::string post(const char *id, const char *comment = "", int context = 0) {
    return std::string(R"({"kind":"post","id":")") + id + R"(","comment":")" + comment + R"(","context":)" + std::to_string(context) + "}";
}
std::string named(const char *kind, const char *name) { return std::string(R"({"kind":")") + kind + R"(","name":")" + name + R"("})"; }
std::string link(const std::string &url) { return R"({"kind":"link","url":")" + url + R"("})"; }
std::string image(const char *url) { return std::string(R"({"kind":"image","url":")") + url + R"("})"; }
std::string video(const char *media) { return std::string(R"({"kind":"video","media":")") + media + R"("})"; }
}  // namespace

int main() {
    // ---- encoding ----
    CHECK_EQ(url_encode("abcXYZ019-._~"), std::string("abcXYZ019-._~"));
    CHECK_EQ(url_encode("a b+c&d=e/f?g#h%"), std::string("a%20b%2Bc%26d%3De%2Ff%3Fg%23h%25"));
    CHECK_EQ(url_encode("caff\xC3\xA8 \xF0\x9F\x94\xA5"), std::string("caff%C3%A8%20%F0%9F%94%A5"));  // UTF-8, byte by byte
    CHECK_EQ(url_encode("line\nnext\r\t\"'"), std::string("line%0Anext%0D%09%22%27"));
    CHECK_EQ(url_encode(std::string("a\0b", 3)), std::string("a%00b"));
    CHECK_EQ(form_encode({}), std::string());
    CHECK_EQ(form_encode({{"text", "1 + 1 = 2 & more"}, {"k&=", ""}}), std::string("text=1%20%2B%201%20%3D%202%20%26%20more&k%26%3D="));

    // ---- listing paths ----
    for (const char *p : {"/best", "/r/pics/hot", "/r/a+b/new", "/user/x-y_z/comments", "/api/subreddit_autocomplete_v2", "/message/inbox", "/"})
        CHECK(listing_path_ok(p));
    for (const char *p : {"", "r/pics", "/r/pics?t=all", "/r/pics#top", "/r/../api/v1/me", "/r/pi cs", "/r/pics\n", "/r/p%2e%2e", "/r\\x",
                          "/r/caff\xC3\xA8", "/r/\x7f", "/r/\t"})
        CHECK(!listing_path_ok(p));
    CHECK(!listing_path_ok(std::string(600, '/')));

    // ---- media_url: what goes to the media module ----
    CHECK_EQ(media_url("https://v.redd.it/abc123"), std::string("https://v.redd.it/abc123/DASHPlaylist.mpd"));
    CHECK_EQ(media_url("https://v.redd.it/abc123/DASH_720.mp4?source=fallback"), std::string("https://v.redd.it/abc123/DASHPlaylist.mpd"));
    CHECK_EQ(media_url("https://v.redd.it/"), std::string());
    CHECK_EQ(media_url("https://i.imgur.com/AbC.gifv#x"), std::string("https://i.imgur.com/AbC.gifv"));
    CHECK_EQ(media_url("https://i.redgifs.com/i/happyfox.jpg"), std::string("https://i.redgifs.com/i/happyfox.jpg"));
    CHECK_EQ(media_url("https://redgifs.com/users/someone"), std::string());
    CHECK_EQ(media_url("https://streamable.com/e/moo"), std::string("https://streamable.com/e/moo"));
    CHECK_EQ(media_url("https://streamable.com/a/b/c"), std::string());
    CHECK_EQ(media_url("https://imgur.com/gallery/abc"), std::string());
    CHECK_EQ(media_url("ftp://example.com/a.mp4"), std::string());
    CHECK(is_picture_url("https://i.redd.it/a.JPG?x=1"));
    CHECK(!is_picture_url("https://example.com/a.jpg.html"));
    CHECK_EQ(unescape_amp("a?b=1&amp;c=2&amp;amp;d"), std::string("a?b=1&c=2&amp;d"));

    // ---- route ----
    const struct {
        const char *in;
        std::string out;
    } table[] = {
        // posts, in every form of reddit.com
        {"https://www.reddit.com/r/pics/comments/1abcde/a_title/", post("1abcde")},
        {"https://old.reddit.com/r/pics/comments/1abcde/a_title/", post("1abcde")},
        {"https://new.reddit.com/r/pics/comments/1abcde/", post("1abcde")},
        {"https://np.reddit.com/r/pics/comments/1abcde/a_title/xyz9/", post("1abcde", "xyz9")},
        {"https://m.reddit.com/r/pics/comments/1abcde/a_title/xyz9/?context=3", post("1abcde", "xyz9", 3)},
        {"https://i.reddit.com/r/pics/comments/1abcde", post("1abcde")},
        {"https://amp.reddit.com/r/pics/comments/1abcde/a_title/", post("1abcde")},
        {"http://reddit.com/comments/1abcde", post("1abcde")},
        {"HTTPS://WWW.REDDIT.COM/R/pics/COMMENTS/1ABCDE/", post("1abcde")},
        {"https://www.reddit.com/comments/1abcde/a_title/xyz9?context=99", post("1abcde", "xyz9", 8)},
        {"https://www.reddit.com/r/pics/comments/1abcde/?context=3", post("1abcde")},  // no comment: no context
        {"/r/pics/comments/1abcde/a_title/xyz9/?context=3", post("1abcde", "xyz9", 3)},
        {"https://www.reddit.com/r/pics/comments/1abcde/comment/xyz9/", post("1abcde", "xyz9")},
        {"https://www.reddit.com/r/pics/comments/1abcde/a_title/xyz9/#top", post("1abcde", "xyz9")},
        {"https://redd.it/1abcde", post("1abcde")},
        {"https://www.reddit.com/gallery/1abcde", post("1abcde")},
        {"https://www.reddit.com/user/someone/comments/1abcde/a_title/", post("1abcde")},
        {"//www.reddit.com/comments/1abcde", post("1abcde")},
        // places
        {"/r/pics", named("sub", "pics")},
        {"  /r/pics/  ", named("sub", "pics")},
        {"https://www.reddit.com/r/pics/top/?t=week", named("sub", "pics")},
        {"https://old.reddit.com/r/pics/new", named("sub", "pics")},
        {"/r/AskReddit/about", named("sub", "AskReddit")},
        {"https://www.reddit.com/r/a+b", named("sub", "a+b")},
        {"/u/someone", named("user", "someone")},
        {"/user/someone", named("user", "someone")},
        {"/user/someone/comments", named("user", "someone")},
        {"https://www.reddit.com/user/some-one/submitted/", named("user", "some-one")},
        // reddit.com, but not a place the app shows: the system opens them
        {"/r/pics/s/AbCdEf123", link("https://www.reddit.com/r/pics/s/AbCdEf123")},
        {"https://www.reddit.com/r/pics/wiki/index", link("https://www.reddit.com/r/pics/wiki/index")},
        {"https://www.reddit.com/u/someone/s/xyz", link("https://www.reddit.com/u/someone/s/xyz")},
        {"https://www.reddit.com/", link("https://www.reddit.com/")},
        {"https://www.reddit.com/r/pics/comments/NOT-AN-ID/", link("https://www.reddit.com/r/pics/comments/NOT-AN-ID/")},
        {"https://redd.it/", link("https://redd.it/")},
        // pictures
        {"https://www.reddit.com/media?url=https%3A%2F%2Fi.redd.it%2Fabc.jpg", image("https://i.redd.it/abc.jpg")},
        {"https://i.redd.it/abc.jpg", image("https://i.redd.it/abc.jpg")},
        {"https://preview.redd.it/abc.png?width=640&amp;s=1", image("https://preview.redd.it/abc.png?width=640&s=1")},
        {"https://i.imgur.com/AbC.png", image("https://i.imgur.com/AbC.png")},
        {"https://example.com/x/y.JPEG", image("https://example.com/x/y.JPEG")},
        // videos
        {"https://v.redd.it/abc123", video("https://v.redd.it/abc123/DASHPlaylist.mpd")},
        {"https://v.redd.it/abc123/DASH_720.mp4", video("https://v.redd.it/abc123/DASHPlaylist.mpd")},
        {"https://i.imgur.com/AbC.gifv", video("https://i.imgur.com/AbC.gifv")},
        {"https://redgifs.com/watch/happyfox", video("https://redgifs.com/watch/happyfox")},
        {"https://www.redgifs.com/ifr/happyfox", video("https://www.redgifs.com/ifr/happyfox")},
        {"https://v3.redgifs.com/watch/happyfox", video("https://v3.redgifs.com/watch/happyfox")},
        {"https://i.redgifs.com/i/happyfox.jpg", video("https://i.redgifs.com/i/happyfox.jpg")},
        {"https://streamable.com/moo", video("https://streamable.com/moo")},
        {"https://example.com/a.mp4", video("https://example.com/a.mp4")},
        // everything else
        {"https://example.com/page", link("https://example.com/page")},
        {"https://www.youtube.com/watch?v=x&t=1", link("https://www.youtube.com/watch?v=x&t=1")},
        {"https://evilreddit.com/r/pics", link("https://evilreddit.com/r/pics")},
        {"https://reddit.com.evil.com/r/pics", link("https://reddit.com.evil.com/r/pics")},
        // garbage: link with the input, as it came
        {"", link("")},
        {"not a url", link("not a url")},
        {"javascript:alert(1)", link("javascript:alert(1)")},
        {"https://", link("https://")},
        {"https://user@www.reddit.com/r/pics", link("https://user@www.reddit.com/r/pics")},
        {"ftp://reddit.com/r/pics", link("ftp://reddit.com/r/pics")},
        {"https://www.reddit.com/r/pi cs", link("https://www.reddit.com/r/pi cs")},
        {"/r/..", link("https://www.reddit.com/r/..")},
        {"https://www.reddit.com/media?url=https%3A%2F%2Fwww.reddit.com%2Fmedia%3Furl%3Dx", link("https://www.reddit.com/media?url=x")},  // one level only
    };
    for (const auto &t : table) {
        const std::string got = route(t.in);
        if (got != t.out) std::fprintf(stderr, "route(%s)\n", t.in);
        CHECK_EQ(got, t.out);
    }
    CHECK_EQ(route("\"quoted\"\\"), std::string(R"({"kind":"link","url":"\"quoted\"\\"})"));  // stays valid JSON
    return check_done();
}
