// The check for new messages: new_since on made-up listings, and run_check against a fake Reddit
// (tests/reddit/server.h). On the host the notification is only logged, and counts as posted.
#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <string>

#include "../reddit/server.h"
#include "check.h"
#include "core/check.h"

using namespace phx;

namespace {
std::string msg(const std::string &author, int64_t created, const std::string &body, const std::string &sub = "",
                const std::string &subject = "") {
    return JsonOut().str("kind", "t4").raw("data", JsonOut().str("author", author).real("created_utc", double(created))
        .str("body", body).str("subreddit", sub).str("subject", subject).object()).object();
}
std::string listing(const std::vector<std::string> &children) {
    return "{\"kind\":\"Listing\",\"data\":{\"children\":" + json_array(children) + "}}";
}
NewMessages since(const std::vector<std::string> &children, int64_t t) {
    JsonDoc doc;
    std::string err;
    CHECK(JsonDoc::parse(listing(children), doc, err));
    return new_since(doc.root(), t);
}
std::string slurp(const std::string &path) {
    std::ifstream in(path);
    std::string s;
    std::getline(in, s);
    return s;
}
}  // namespace

int main() {
    {  // nothing new: an empty listing, and only what was there already
        CHECK_EQ(since({}, 100).count, 0);
        const NewMessages n = since({msg("a", 100, "x"), msg("b", 50, "y")}, 100);
        CHECK_EQ(n.count, 0);
        CHECK_EQ(n.line, std::string());
        CHECK_EQ(n.newest, int64_t(100));
    }
    {  // one: its first line that says something; the older one is left out
        const NewMessages n = since({msg("alice", 200, "\n  \r\n**Hello** there\r\nsecond line"), msg("bob", 90, "old")}, 100);
        CHECK_EQ(n.count, 1);
        CHECK_EQ(n.line, std::string("u/alice: **Hello** there"));
        CHECK_EQ(n.newest, int64_t(200));
    }
    {  // several: the count and at most three distinct senders
        const NewMessages n = since({msg("a", 300, "x"), msg("a", 400, "x"), msg("b", 250, "x"), msg("c", 240, "x"),
                                     msg("d", 230, "x"), msg("e", 100, "x")}, 100);
        CHECK_EQ(n.count, 5);
        CHECK_EQ(n.line, std::string("5 · u/a, u/b, u/c"));
        CHECK_EQ(n.newest, int64_t(400));
    }
    {  // at most 100 bytes of the body, cut between characters
        const std::string a99(99, 'a');
        CHECK_EQ(since({msg("a", 2, a99 + "é tail")}, 1).line, "u/a: " + a99);
        CHECK_EQ(since({msg("a", 2, a99 + "z tail")}, 1).line, "u/a: " + a99 + "z");
        CHECK_EQ(since({msg("a", 2, std::string(98, 'a') + "é tail")}, 1).line, "u/a: " + std::string(98, 'a') + "é");
        CHECK_EQ(since({msg("a", 2, a99 + "€")}, 1).line, "u/a: " + a99);  // three bytes
    }
    {  // no author: the subreddit, else the subject
        CHECK_EQ(since({msg("", 2, "hi", "pics", "s")}, 1).line, std::string("r/pics: hi"));
        CHECK_EQ(since({msg("", 2, "hi", "", "A subject")}, 1).line, std::string("A subject: hi"));
        CHECK_EQ(since({msg("", 3, "hi", "pics"), msg("bob", 2, "yo")}, 1).line, std::string("2 · r/pics, u/bob"));
    }

    // run_check
    reddit_test::Server reddit([](const reddit_test::Req &r) {
        if (r.path == "/api/v1/access_token") return reddit_test::Resp{200, "{\"access_token\":\"t\",\"expires_in\":3600}", ""};
        return reddit_test::Resp{200, listing({msg("alice", 5000, "new"), msg("bob", 900, "old")}), ""};
    });
    ::setenv("PHX_REDDIT_WWW", reddit.url().c_str(), 1);
    ::setenv("PHX_REDDIT_OAUTH", reddit.url().c_str(), 1);
    char dir[] = "/tmp/phx-check-XXXXXX";
    CHECK(::mkdtemp(dir) != nullptr);
    const std::string data = dir, mark = data + "/check-since";

    CHECK_EQ(run_check(data), 0);  // no key: nothing written, nothing asked
    CHECK(::access(mark.c_str(), F_OK) != 0);
    CHECK_EQ(reddit.requests().size(), size_t(0));

    std::ofstream(data + "/account.json")
        << "{\"client_id\":\"k\",\"device_id\":\"aaaaaaaaaaaaaaaaaaaaaaaaa\",\"refresh_token\":\"r\",\"name\":\"me\"}";
    CHECK_EQ(run_check(data), 0);  // no check-since (the check is off): nothing asked, nothing written
    CHECK(::access(mark.c_str(), F_OK) != 0);
    CHECK_EQ(reddit.requests().size(), size_t(0));

    std::ofstream(mark) << "junk";
    CHECK_EQ(run_check(data), 0);  // unreadable: the same, and left as it is
    CHECK_EQ(slurp(mark), std::string("junk"));
    CHECK_EQ(reddit.requests().size(), size_t(0));

    std::ofstream(mark) << "1000";
    CHECK_EQ(run_check(data), 0);  // something new: told, and check-since moves to the newest
    CHECK_EQ(slurp(mark), std::string("5000"));
    CHECK_EQ(reddit.count("/message/unread"), size_t(1));
    CHECK(reddit.last().query.find("limit=25") != std::string::npos);
    CHECK(reddit.last().query.find("mark=false") != std::string::npos);

    reddit.set([](const reddit_test::Req &) { return reddit_test::Resp{500, "", ""}; });
    std::ofstream(mark) << "1000";
    CHECK_EQ(run_check(data), 0);  // an error: check-since stays
    CHECK_EQ(slurp(mark), std::string("1000"));

    ::unlink(mark.c_str());
    ::unlink((data + "/account.json").c_str());
    ::rmdir(dir);
    return check_done();
}
