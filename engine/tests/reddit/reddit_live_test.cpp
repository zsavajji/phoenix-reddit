// Live, as a guest, read-only: a token, /r/popular/hot (every row parses; a tally of kinds), one
// post's comments, `more` on its first More row, sub_about, user_about and a search. Each raw
// answer goes to build/reddit-samples/ so that real fixtures can replace the hand-made ones.
// Needs the API key: env REDDIT_CLIENT_ID, or a line REDDIT_CLIENT_ID=... in <repo>/.reddit-keys.
// Skipped (passing) without one. Nothing is ever written to Reddit: only GETs and the token.
#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

#include "../../src/media/resolve.cpp"
#include "check.h"
#include "reddit/session.h"

using namespace phx;
using namespace phx::reddit;

namespace {
const std::string kRepo = std::string(PHX_FIXTURES) + "/../../..";

std::string client_id() {
    if (const char *v = std::getenv("REDDIT_CLIENT_ID"); v && *v) return v;
    std::ifstream in(kRepo + "/.reddit-keys");
    for (std::string l; std::getline(in, l);) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l.rfind("REDDIT_CLIENT_ID=", 0) == 0) return l.substr(17);
    }
    return "";
}

void save(const std::string &name, const std::string &body) {
    const std::string dir = kRepo + "/build/reddit-samples";
    ::mkdir((kRepo + "/build").c_str(), 0755);
    ::mkdir(dir.c_str(), 0755);
    std::ofstream(dir + "/" + name) << body;
}

// Every row: valid JSON with a "t"; a video or gif has a media url the media module takes.
bool row_ok(const std::string &row, std::map<std::string, int> &tally) {
    JsonDoc d;
    std::string e;
    if (!JsonDoc::parse(row, d, e) || d.root()["t"].str().empty()) return false;
    const Json r = d.root();
    if (r["t"].str() == "post") {
        tally[r["kind"].string()]++;
        if ((r["kind"].str() == "video" || r["kind"].str() == "gif") && r["media"].str().empty()) {
            std::printf("  %s %s: no media (url %s)\n", r["kind"].string().c_str(), r["id"].string().c_str(), r["url"].string().c_str());
            return false;
        }
        if (!r["media"].str().empty() && classify_url(r["media"].string()).host == Host::None)
            std::printf("  NOTE %s: the media module does not take %s\n", r["id"].string().c_str(), r["media"].string().c_str());
    }
    return true;
}

Answer get(Session &s, Http &http, const std::string &path, const Params &p, const std::string &sample) {
    Answer a = s.api(http, "GET", path, p);
    if (!a.ok()) std::printf("%s: %s %s\n", path.c_str(), a.error.code.c_str(), a.error.message.c_str());
    else save(sample, a.body);
    return a;
}
}  // namespace

int main() {
    const std::string id = client_id();
    if (id.empty()) {
        std::printf("skipped: no API key (REDDIT_CLIENT_ID or .reddit-keys)\n");
        return 0;
    }
    char tmpl[] = "/tmp/phx_reddit_live_XXXXXX";
    const std::string dir = mkdtemp(tmpl);
    Config c;
    c.data_dir = dir;
    c.version = "0.1.0";
    Session s(c);
    Http http;
    const Error e = s.set_client_id(http, id);
    CHECK(e.ok());
    if (!e.ok()) {
        std::printf("token: %s %s\n", e.code.c_str(), e.message.c_str());
        return check_done();
    }

    // /r/popular/hot: every row, a tally of kinds
    Answer a = get(s, http, "/r/popular/hot", {{"limit", "100"}}, "popular_hot.json");
    CHECK(a.ok());
    std::map<std::string, int> tally;
    std::string first_post;
    size_t rows = 0;
    for (Json ch : a.root()["data"]["children"].items()) {
        const std::string row = thing_json(ch, "", false);
        CHECK(row_ok(row, tally));
        rows++;
        if (first_post.empty() && ch["data"]["num_comments"].i64() > 50) first_post = ch["data"]["id"].string();
    }
    CHECK(rows > 50);
    std::printf("/r/popular/hot: %zu rows:", rows);
    for (const auto &[k, n] : tally) std::printf(" %s %d", k.c_str(), n);
    std::printf("\n");

    // one post's comments, then `more` on its first More row
    CHECK(!first_post.empty());
    a = get(s, http, "/comments/" + first_post, {{"sort", "confidence"}, {"limit", "200"}, {"threaded", "true"}}, "comments.json");
    CHECK(a.ok());
    CHECK(row_ok(post_json(a.root()[size_t(0)]["data"]["children"][size_t(0)]["data"], "", true), tally));
    std::vector<std::string> flat;
    flatten_comments(a.root()[1]["data"]["children"], 0, "", flat);
    CHECK(flat.size() > 10);
    std::string kids;
    for (const std::string &r : flat) {
        JsonDoc d;
        std::string err;
        CHECK(JsonDoc::parse(r, d, err));
        if (kids.empty() && d.root()["t"].str() == "more" && d.root()["children"].size() > 0)
            for (Json k : d.root()["children"].items())
                if (kids.size() < 400) kids += (kids.empty() ? "" : ",") + k.string();
    }
    std::printf("comments of %s: %zu rows\n", first_post.c_str(), flat.size());
    if (!kids.empty()) {
        a = get(s, http, "/api/morechildren",
                {{"api_type", "json"}, {"link_id", "t3_" + first_post}, {"children", kids}, {"sort", "confidence"}, {"limit_children", "false"}},
                "morechildren.json");
        CHECK(a.ok());
        const std::vector<std::string> more = order_more(a.root()["json"]["data"]["things"], "");
        CHECK(!more.empty());
        std::printf("more: %zu rows, things %zu\n", more.size(), a.root()["json"]["data"]["things"].size());
        CHECK_EQ(more.size(), a.root()["json"]["data"]["things"].size());  // nothing dropped by the ordering
    }

    a = get(s, http, "/r/pics/about", {}, "sub_about.json");
    CHECK(a.ok() && a.root()["kind"].str() == "t5");
    std::printf("sub_about: %s\n", sub_json(a.root()["data"], true).substr(0, 300).c_str());
    a = get(s, http, "/user/spez/about", {}, "user_about.json");
    CHECK(a.ok() && a.root()["kind"].str() == "t2");
    std::printf("user_about: %s\n", user_json(a.root()["data"]).c_str());
    a = get(s, http, "/search", {{"q", "cats"}, {"type", "link"}, {"sort", "relevance"}, {"limit", "25"}}, "search.json");
    CHECK(a.ok());
    size_t found = 0;
    for (Json ch : a.root()["data"]["children"].items()) found += row_ok(thing_json(ch, "", false), tally);
    CHECK(found > 0);
    a = get(s, http, "/subreddits/search", {{"q", "cats"}, {"limit", "10"}}, "subreddits_search.json");
    CHECK(a.ok());
    for (Json ch : a.root()["data"]["children"].items()) CHECK(row_ok(thing_json(ch, "", false), tally));
    std::printf("samples in %s/build/reddit-samples\n", kRepo.c_str());
    std::system(("rm -rf " + dir).c_str());
    return check_done();
}
