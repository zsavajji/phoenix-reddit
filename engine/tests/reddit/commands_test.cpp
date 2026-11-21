// Every Reddit command through the real Dispatcher, against a loopback "Reddit" (PHX_REDDIT_WWW /
// PHX_REDDIT_OAUTH): bad_request, no_client_id, signed_out, the sign-in through the setup page,
// one happy path each, and every write's exact request.
#include <sys/stat.h>

#include <cstdlib>
#include <fstream>
#include <sstream>

#include "check.h"
#include "harness.h"
#include "util/base64.h"

using namespace reddit_test;

namespace {
std::string slurp(const std::string &p) {
    std::ifstream in(p);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
std::string fixture(const std::string &name) { return slurp(std::string(PHX_FIXTURES) + "/reddit/" + name); }
bool has(const std::string &s, const std::string &n) { return s.find(n) != std::string::npos; }
std::string code(const std::string &reply) {
    const size_t p = reply.find("\"code\":\"");
    return p == std::string::npos ? "" : reply.substr(p + 8, reply.find('"', p + 8) - p - 8);
}
size_t count(const std::string &s, const std::string &n) {
    size_t c = 0;
    for (size_t p = s.find(n); p != std::string::npos; p = s.find(n, p + 1)) c++;
    return c;
}
std::string get(const std::string &url) {
    phx::Http h;
    phx::HttpRequest r;
    r.url = url;
    return h.send(r).body;
}

Resp fake(const Req &r) {
    const std::string basic = "Basic " + phx::base64_encode((const uint8_t *)"testkey:", 8);
    if (r.path == "/api/v1/access_token") {
        if (r.header("Authorization") != basic) return {401, R"({"message":"Unauthorized","error":401})", ""};
        if (has(r.body, "installed_client")) return {200, R"({"access_token":"guest-tok","token_type":"bearer","expires_in":86400,"scope":"*"})", ""};
        if (has(r.body, "code=thecode")) return {200, R"({"access_token":"user-tok","refresh_token":"refresh-1","expires_in":3600,"scope":"*"})", ""};
        return {200, R"({"error":"invalid_grant"})", ""};
    }
    if (r.path == "/api/v1/revoke_token") return {200, "", ""};
    if (r.path == "/api/v1/me") return {200, fixture("me.json"), ""};
    if (r.path == "/r/test/hot") return {200, fixture("listing_posts.json"), ""};
    if (r.path == "/message/inbox") return {200, fixture("listing_messages.json"), ""};
    if (r.path == "/search") return {200, "[" + fixture("listing_posts.json") + "," + fixture("listing_subs.json") + "]", ""};
    if (r.path == "/comments/1selfaa") return {200, fixture("post_comments.json"), ""};
    if (r.path == "/comments/gone") return {404, R"({"message":"Not Found","error":404})", ""};
    if (r.path == "/api/morechildren") return {200, fixture("morechildren.json"), ""};
    if (r.path == "/r/pics/about") return {200, fixture("sub_about.json"), ""};
    if (r.path == "/r/secret/about") return {403, R"({"reason":"private","message":"Forbidden","error":403})", ""};
    if (r.path == "/r/nosuch/about") return {200, R"({"kind":"Listing","data":{"children":[],"after":null}})", ""};
    if (r.path == "/user/some_user/about") return {200, fixture("user_about.json"), ""};
    if (r.path == "/api/comment") {
        if (has(r.body, "text=too%20much")) return {200, R"({"json":{"errors":[["RATELIMIT","you are doing that too much. try again in 9 minutes.","ratelimit"]]}})", ""};
        return {200, fixture(has(r.body, "thing_id=t4_") ? "message_reply.json" : "comment_reply.json"), ""};
    }
    if (r.path == "/api/editusertext") return {200, fixture(has(r.body, "thing_id=t3_") ? "edit_post.json" : "edit_comment.json"), ""};
    if (r.path == "/api/submit") return {200, fixture("submit.json"), ""};
    if (r.method == "POST") return {200, "{}", ""};
    return {404, R"({"message":"Not Found","error":404})", ""};
}

}  // namespace

int main() {
    char tmpl[] = "/tmp/phx_reddit_cmds_XXXXXX";
    const std::string root = mkdtemp(tmpl);
    Server srv(fake);
    ::setenv("PHX_REDDIT_WWW", srv.url().c_str(), 1);
    ::setenv("PHX_REDDIT_OAUTH", srv.url().c_str(), 1);
    ::setenv("PHX_SETUP_PORT", "0", 1);  // any free port
    {
        Engine e(root);
        // ---- no key ----
        CHECK(has(e.ask("account"), R"("result":{"state":"none","client_id":"","name":"","icon":{"url":"","w":0,"h":0},"error":""})"));
        CHECK_EQ(code(e.ask("listing", R"("path":"/r/test/hot")")), std::string("no_client_id"));
        CHECK_EQ(code(e.ask("post", R"("id":"1selfaa")")), std::string("no_client_id"));
        CHECK_EQ(code(e.ask("more", R"("link":"t3_1selfaa","children":["a"])")), std::string("no_client_id"));
        CHECK_EQ(code(e.ask("sub_about", R"("name":"pics")")), std::string("no_client_id"));
        CHECK_EQ(code(e.ask("user_about", R"("name":"x")")), std::string("no_client_id"));
        CHECK_EQ(code(e.ask("me")), std::string("no_client_id"));
        CHECK_EQ(code(e.ask("vote", R"("name":"t3_1selfaa","dir":1)")), std::string("no_client_id"));
        CHECK(has(e.ask("route", R"("url":"https://redd.it/1abcde")"), R"("result":{"kind":"post","id":"1abcde","comment":"","context":0})"));
        CHECK_EQ(srv.requests().size(), size_t(0));

        // ---- bad requests, whatever the account ----
        const struct {
            const char *cmd, *fields;
        } bad[] = {
            {"account", R"("client_id":5)"}, {"account", R"("client_id":"has space")"}, {"account", R"("sign_out":"yes")"},
            {"account", R"("client_id":"x","sign_out":true)"},
            {"listing", ""}, {"listing", R"("path":"r/pics")"}, {"listing", R"("path":"/r/pics?t=all")"}, {"listing", R"("path":"/r/../api")"},
            {"listing", R"("path":"/r/pics hot")"}, {"listing", R"("path":"/r/pics","params":{"t":1})"}, {"listing", R"("path":"/r/pics","params":"t=all")"},
            {"listing", R"("path":"/r/pics","after":5)"}, {"listing", R"("path":"/r/pics","limit":"ten")"},
            {"post", ""}, {"post", R"("id":"t3_abc")"}, {"post", R"("id":"ABC")"}, {"post", R"("id":"abc","sort":"best")"},
            {"post", R"("id":"abc","comment":"x y")"}, {"post", R"("id":"abc","comment":"d","context":9)"}, {"post", R"("id":"abc","context":"1")"},
            {"more", R"("link":"1selfaa","children":["a"])"}, {"more", R"("link":"t3_1selfaa")"}, {"more", R"("link":"t3_1selfaa","children":[])"},
            {"more", R"("link":"t3_1selfaa","children":[1])"}, {"more", R"("link":"t3_1selfaa","children":["a"],"sort":"x")"},
            {"sub_about", ""}, {"sub_about", R"("name":"a/b")"}, {"user_about", R"("name":"")"}, {"user_about", R"("name":"a b")"},
            {"route", ""}, {"route", R"("url":7)"},
            {"vote", R"("name":"t3_x","dir":2)"}, {"vote", R"("name":"t3_x")"}, {"vote", R"("name":"t5_x","dir":1)"}, {"vote", R"("name":"x","dir":1)"},
            {"save", R"("name":"t3_x")"}, {"save", R"("name":"t4_x","on":true)"}, {"hide", R"("name":"t1_x","on":true)"}, {"hide", R"("name":"t3_x","on":1)"},
            {"subscribe", R"("sub":"pics")"}, {"subscribe", R"("sub":"a b","on":true)"},
            {"comment", R"("parent":"t3_x")"}, {"comment", R"("parent":"t3_x","text":"")"}, {"comment", R"("parent":"t5_x","text":"hi")"},
            {"edit", R"("name":"t4_x","text":"hi")"}, {"edit", R"("name":"t1_x")"},
            {"delete", R"("name":"t2_x")"}, {"delete", ""},
            {"submit", R"("sub":"test","kind":"image","title":"t")"}, {"submit", R"("sub":"test","kind":"self","title":"")"},
            {"submit", R"("sub":"test","kind":"link","title":"t","url":"ftp://x")"}, {"submit", R"("sub":"test","kind":"link","title":"t")"},
            {"submit", R"("sub":"test","kind":"self","title":"t","nsfw":"no")"}, {"submit", R"("sub":"te st","kind":"self","title":"t")"},
            {"compose", R"("to":"bob","subject":"s")"}, {"compose", R"("to":"/r/mods","subject":"s","text":"t")"}, {"compose", R"("to":"bob","subject":"","text":"t")"},
            {"read", ""}, {"read", R"("names":[])"}, {"read", R"("names":["t3_x"])"}, {"read", R"("names":["t4_x"],"all":true)"},
            {"read", R"("all":true,"on":false)"}, {"read", R"("names":"t4_x")"},
        };
        for (const auto &b : bad) {
            const std::string r = e.ask(b.cmd, b.fields);
            if (code(r) != "bad_request") std::fprintf(stderr, "%s %s -> %s\n", b.cmd, b.fields, r.c_str());
            CHECK_EQ(code(r), std::string("bad_request"));
        }
        CHECK_EQ(srv.requests().size(), size_t(0));

        // ---- the key ----
        CHECK_EQ(code(e.ask("account", R"("client_id":"wrongkey")")), std::string("refused"));
        size_t m = e.mark();
        CHECK(has(e.ask("account", R"("client_id":" testkey ")"), R"("result":{"state":"anon","client_id":"testkey","name":"")"));
        CHECK(has(e.wait_line({R"({"ev":"account","state":"anon","client_id":"testkey")"}, m), "anon"));

        // ---- signed_out: what needs an account ----
        for (const auto &c : std::vector<std::pair<const char *, const char *>>{
                 {"me", ""}, {"vote", R"("name":"t3_x","dir":1)"}, {"save", R"("name":"t3_x","on":true)"}, {"hide", R"("name":"t3_x","on":true)"},
                 {"subscribe", R"("sub":"pics","on":true)"}, {"comment", R"("parent":"t3_x","text":"hi")"}, {"edit", R"("name":"t1_x","text":"hi")"},
                 {"delete", R"("name":"t1_x")"}, {"submit", R"("sub":"test","kind":"self","title":"t")"}, {"compose", R"("to":"bob","subject":"s","text":"t")"},
                 {"read", R"("all":true)"}, {"listing", R"("path":"/message/inbox")"}, {"listing", R"("path":"/subreddits/mine/subscriber")"},
                 {"listing", R"("path":"/user/alice/saved")"}, {"listing", R"("path":"/user/alice/upvoted/")"}, {"listing", R"("path":"/u/saved_x/hidden")"}}) {
            const std::string r = e.ask(c.first, c.second);
            if (code(r) != "signed_out") std::fprintf(stderr, "%s %s -> %s\n", c.first, c.second, r.c_str());
            CHECK_EQ(code(r), std::string("signed_out"));
        }

        // ---- reading as a guest ----
        srv.clear();
        std::string r = e.ask("listing", R"("path":"/r/test/hot","params":{"t":"week","q":"a b&c","raw_json":"0","limit":"5"},"after":"t3_x","limit":10)");
        CHECK_EQ(srv.last().target, std::string("/r/test/hot?raw_json=1&t=week&q=a%20b%26c&limit=10&after=t3_x"));
        CHECK_EQ(srv.last().header("Authorization"), std::string("bearer guest-tok"));
        CHECK_EQ(count(r, R"({"t":"post")"), size_t(11));
        CHECK(has(r, R"(,"after":"t3_1nsfwkk"}})"));
        CHECK(has(r, R"("text":"","text_md":"")"));
        e.ask("listing", R"("path":"/r/test/hot","limit":500)");
        CHECK(has(srv.last().target, "&limit=100"));
        e.ask("listing", R"("path":"/r/test/hot")");
        CHECK_EQ(srv.last().target, std::string("/r/test/hot?raw_json=1&limit=25"));
        r = e.ask("listing", R"("path":"/search","params":{"q":"x","type":"link,sr"})");  // several types: several listings
        CHECK_EQ(count(r, R"({"t":"post")"), size_t(11));
        CHECK_EQ(count(r, R"({"t":"sub")"), size_t(2));
        CHECK_EQ(code(e.ask("listing", R"("path":"/r/nothere/hot")")), std::string("not_found"));

        r = e.ask("post", R"("id":"1selfaa")");
        CHECK_EQ(srv.last().target, std::string("/comments/1selfaa?raw_json=1&sort=confidence&limit=200&threaded=true"));
        CHECK(has(r, R"("result":{"post":{"t":"post","id":"1selfaa")"));
        CHECK(has(r, R"("text":"<html>Body with <b>bold</b>)"));
        CHECK(has(r, R"("text_md":"")"));  // a guest wrote nothing
        CHECK_EQ(count(r, R"({"t":"comment")"), size_t(6));
        CHECK_EQ(count(r, R"({"t":"more")"), size_t(4));
        e.ask("post", R"("id":"1selfaa","sort":"top","comment":"cb2","context":3)");
        CHECK_EQ(srv.last().target, std::string("/comments/1selfaa?raw_json=1&sort=top&limit=200&threaded=true&comment=cb2&context=3"));
        CHECK_EQ(code(e.ask("post", R"("id":"gone")")), std::string("not_found"));

        r = e.ask("more", R"("link":"t3_1selfaa","children":["cg7","ch8","ci9"],"sort":"new")");
        CHECK_EQ(srv.last().target, std::string("/api/morechildren?raw_json=1&api_type=json&link_id=t3_1selfaa&children=cg7%2Cch8%2Cci9&sort=new&limit_children=false"));
        CHECK(has(r, R"("result":{"comments":[{"t":"comment","id":"cg7")"));
        CHECK_EQ(count(r, "\"t\":"), size_t(6));

        r = e.ask("sub_about", R"("name":"pics")");
        CHECK_EQ(srv.last().target, std::string("/r/pics/about?raw_json=1"));
        CHECK(has(r, R"("result":{"sub":{"t":"sub","name":"pics")"));
        CHECK(has(r, R"("allow":"link")"));
        r = e.ask("sub_about", R"("name":"secret")");
        CHECK_EQ(code(r), std::string("forbidden"));
        CHECK(has(r, R"("message":"private")"));
        CHECK_EQ(code(e.ask("sub_about", R"("name":"nosuch")")), std::string("not_found"));
        r = e.ask("user_about", R"("name":"some_user")");
        CHECK(has(r, R"("result":{"user":{"t":"user","name":"some_user")"));

        // ---- the setup page: a stale state, then the sign-in ----
        r = e.ask("signin_start");
        CHECK(has(r, R"("redirect_uri":"http://127.0.0.1:8970/cb")"));
        const size_t lp = r.find("\"local_url\":\"") + 13;
        const std::string local = r.substr(lp, r.find('"', lp) - lp);
        CHECK(local.rfind("http://127.0.0.1:", 0) == 0);
        const std::string again = e.ask("signin_start");  // already started: the same answer
        CHECK_EQ(again.substr(again.find("\"ok\"")), r.substr(r.find("\"ok\"")));
        const std::string page = get(local);
        const size_t sp = page.find("state=");
        CHECK(sp != std::string::npos);
        const std::string state = sp == std::string::npos ? "" : page.substr(sp + 6, page.find('&', sp) - sp - 6);
        CHECK_EQ(state.size(), size_t(24));
        CHECK(has(page, "client_id=testkey"));
        m = e.mark();
        CHECK(has(get(local + "cb?state=bogus&code=thecode"), "another page"));
        CHECK(has(e.wait_line({R"({"ev":"account")", R"("error":"This sign-in was started from another page)"}, m), "anon"));
        m = e.mark();
        CHECK(has(get(local + "cb?state=" + state + "&code=thecode"), "Signed in as u/alice"));
        CHECK(has(e.wait_line({R"({"ev":"account","state":"in","client_id":"testkey","name":"alice")"}, m), "alice"));
        CHECK(has(e.ask("signin_stop"), R"("ok":true,"result":{}})"));
        CHECK(has(e.ask("signin_stop"), R"("ok":true,"result":{}})"));  // twice is fine
        CHECK(get(local).empty());  // closed
        CHECK(has(e.ask("account"), R"("state":"in","client_id":"testkey","name":"alice")"));

        // ---- signed in: me, the inbox, and every write ----
        r = e.ask("me");
        CHECK(has(r, R"("result":{"user":{"t":"user","name":"alice")"));
        CHECK(has(r, R"("inbox_count":3})"));
        CHECK_EQ(srv.last().header("User-Agent"), std::string("bb10:com.zsavajji.phoenix:v0 (by /u/alice)"));
        r = e.ask("listing", R"("path":"/message/inbox")");
        CHECK_EQ(count(r, R"({"t":"msg")"), size_t(5));
        CHECK(has(r, R"("kind":"mention")"));
        r = e.ask("post", R"("id":"1selfaa")");
        CHECK(has(r, R"("mine":true)"));
        CHECK(has(r, R"("text_md":"Body with **bold** & a [link](/r/pics).\n\n> quoted\n\n)"));

        const struct {
            const char *cmd, *fields, *path, *body, *result;
        } writes[] = {
            {"vote", R"("name":"t3_1selfaa","dir":1)", "/api/vote", "id=t3_1selfaa&dir=1", "{}"},
            {"vote", R"("name":"t1_ca1","dir":-1)", "/api/vote", "id=t1_ca1&dir=-1", "{}"},
            {"vote", R"("name":"t1_ca1","dir":0)", "/api/vote", "id=t1_ca1&dir=0", "{}"},
            {"save", R"("name":"t1_ca1","on":true)", "/api/save", "id=t1_ca1", "{}"},
            {"save", R"("name":"t3_1selfaa","on":false)", "/api/unsave", "id=t3_1selfaa", "{}"},
            {"hide", R"("name":"t3_1selfaa","on":true)", "/api/hide", "id=t3_1selfaa", "{}"},
            {"hide", R"("name":"t3_1selfaa","on":false)", "/api/unhide", "id=t3_1selfaa", "{}"},
            {"subscribe", R"("sub":"pics","on":true)", "/api/subscribe", "action=sub&sr_name=pics&skip_initial_defaults=true", "{}"},
            {"subscribe", R"("sub":"pics","on":false)", "/api/subscribe", "action=unsub&sr_name=pics", "{}"},
            {"delete", R"("name":"t1_cu1")", "/api/del", "id=t1_cu1", "{}"},
            {"compose", R"("to":"bob","subject":"Hi & bye","text":"Hello there\nline 2")", "/api/compose",
             "api_type=json&to=bob&subject=Hi%20%26%20bye&text=Hello%20there%0Aline%202", "{}"},
            {"read", R"("names":["t4_msg1","t1_cw3"])", "/api/read_message", "id=t4_msg1%2Ct1_cw3", "{}"},
            {"read", R"("names":["t4_msg1"],"on":false)", "/api/unread_message", "id=t4_msg1", "{}"},
            {"read", R"("all":true)", "/api/read_all_messages", "", "{}"},
            {"submit", R"("sub":"test","kind":"self","title":"My title","text":"Body & more = 100%","spoiler":true)", "/api/submit",
             "api_type=json&sr=test&kind=self&title=My%20title&text=Body%20%26%20more%20%3D%20100%25&nsfw=false&spoiler=true&resubmit=true&sendreplies=true",
             R"({"id":"1newxyz","name":"t3_1newxyz","permalink":"/r/test/comments/1newxyz/my_title/"})"},
            {"submit", R"("sub":"test","kind":"link","title":"A link","url":"https://example.com/?a=1&b=2","nsfw":true)", "/api/submit",
             "api_type=json&sr=test&kind=link&title=A%20link&url=https%3A%2F%2Fexample.com%2F%3Fa%3D1%26b%3D2&nsfw=true&spoiler=false&resubmit=true&sendreplies=true",
             R"({"id":"1newxyz","name":"t3_1newxyz","permalink":"/r/test/comments/1newxyz/my_title/"})"},
        };
        for (const auto &w : writes) {
            r = e.ask(w.cmd, w.fields);
            const Req q = srv.last();
            if (!has(r, std::string("\"ok\":true,\"result\":") + w.result + "}")) std::fprintf(stderr, "%s %s -> %s\n", w.cmd, w.fields, r.c_str());
            CHECK(has(r, std::string("\"ok\":true,\"result\":") + w.result + "}"));
            CHECK_EQ(q.method, std::string("POST"));
            CHECK_EQ(q.target, std::string(w.path) + "?raw_json=1");
            CHECK_EQ(q.body, std::string(w.body));
            CHECK_EQ(q.header("Authorization"), std::string("bearer user-tok"));
        }
        // comment and edit answer the thing
        r = e.ask("comment", R"("parent":"t1_ca1","text":"New *reply* & more")");
        CHECK_EQ(srv.last().body, std::string("api_type=json&thing_id=t1_ca1&text=New%20%2Areply%2A%20%26%20more"));
        CHECK(has(r, R"("result":{"comment":{"t":"comment","id":"cz9","name":"t1_cz9","parent":"t1_ca1","depth":0,"author":"alice","op":true,"mine":true)"));
        CHECK(has(r, R"("body_md":"New *reply* & more")"));
        r = e.ask("comment", R"("parent":"t4_msg1","text":"Thanks!")");
        CHECK(has(r, R"("result":{"msg":{"t":"msg","id":"msg9","name":"t4_msg9","kind":"message")"));
        r = e.ask("comment", R"("parent":"t3_1selfaa","text":"too much")");
        CHECK_EQ(code(r), std::string("reddit"));
        CHECK(has(r, R"("message":"RATELIMIT: you are doing that too much. try again in 9 minutes.")"));
        r = e.ask("edit", R"("name":"t1_cu1","text":"Edited & fluffy")");
        CHECK_EQ(srv.last().target, std::string("/api/editusertext?raw_json=1"));
        CHECK_EQ(srv.last().body, std::string("api_type=json&thing_id=t1_cu1&text=Edited%20%26%20fluffy"));
        CHECK(has(r, R"("result":{"comment":{"t":"comment","id":"cu1")"));
        CHECK(has(r, R"("body_md":"Edited & fluffy")"));
        r = e.ask("edit", R"("name":"t3_1selfaa","text":"New body")");
        CHECK(has(r, R"("result":{"post":{"t":"post","id":"1selfaa")"));
        CHECK(has(r, R"("text":"<html>New body</html>","text_md":"New body")"));

        // ---- sign-out, then forget the key ----
        m = e.mark();
        CHECK(has(e.ask("account", R"("sign_out":true)"), R"("result":{"state":"anon","client_id":"testkey","name":"")"));
        CHECK_EQ(srv.last().path, std::string("/api/v1/revoke_token"));
        CHECK(has(e.wait_line({R"({"ev":"account","state":"anon")"}, m), "anon"));
        CHECK_EQ(code(e.ask("vote", R"("name":"t3_x","dir":1)")), std::string("signed_out"));
        m = e.mark();
        CHECK(has(e.ask("account", R"("client_id":"")"), R"("result":{"state":"none")"));
        CHECK(has(e.wait_line({R"({"ev":"account","state":"none")"}, m), "none"));
        CHECK_EQ(code(e.ask("listing", R"("path":"/r/test/hot")")), std::string("no_client_id"));
        struct stat st;
        CHECK(::stat((root + "/account.json").c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
    }
    std::system(("rm -rf " + root).c_str());
    return check_done();
}
