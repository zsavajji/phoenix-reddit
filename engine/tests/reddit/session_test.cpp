// The Session against a loopback "Reddit": the token flows (guest, code, refresh, single flight,
// 401 -> refresh -> retry, refresh refused -> signed out), the rate limit with a fake clock, each
// error mapping, account.json and the log. No network, no real sleeping.
#include <sys/stat.h>

#include <fstream>
#include <sstream>
#include <thread>

#include "check.h"
#include "reddit/session.h"
#include "server.h"
#include "util/base64.h"
#include "util/log.h"

using namespace phx;
using namespace phx::reddit;
using namespace reddit_test;

namespace {
std::string slurp(const std::string &p) {
    std::ifstream in(p);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
std::string fixture(const std::string &name) { return slurp(std::string(PHX_FIXTURES) + "/reddit/" + name); }
std::string error_body(const std::string &key) {  // one entry of errors.json, as text
    JsonDoc d;
    std::string e;
    JsonDoc::parse(fixture("errors.json"), d, e);
    const Json v = d.root()[key];
    // re-serialise the few shapes errors.json has
    if (v["json"].is_object()) {
        std::string out = R"({"json":{"errors":[)";
        bool first = true;
        for (Json x : v["json"]["errors"].items()) {
            out += (first ? "[" : ",[") + json_quote(x[0].str()) + "," + json_quote(x[1].str()) + "," + json_quote(x[2].str()) + "]";
            first = false;
        }
        return out + "]}}";
    }
    JsonOut o;
    if (v["reason"].is_string()) o.str("reason", v["reason"].str());
    return o.str("message", v["message"].str()).num("error", v["error"].i64()).object();
}
std::string basic(const std::string &id) {
    const std::string s = id + ":";
    return "Basic " + base64_encode((const uint8_t *)s.data(), s.size());
}
bool has(const std::string &s, const std::string &n) { return s.find(n) != std::string::npos; }

// The fake Reddit: tokens by grant, and a per-test answer for everything on the oauth side.
struct Fake {
    std::mutex m;
    std::atomic<int> tokens{0};          // token requests answered
    std::atomic<int> token_delay_ms{0};  // to make concurrent callers overlap
    std::atomic<bool> refuse_refresh{false};
    std::function<Resp(const Req &)> api = [](const Req &) { return Resp{200, "{}", ""}; };

    Resp handle(const Req &r) {
        if (r.path == "/api/v1/access_token") {
            const int n = ++tokens;
            if (token_delay_ms) std::this_thread::sleep_for(std::chrono::milliseconds(token_delay_ms));
            if (r.header("Authorization") != basic("testkey") && r.header("Authorization") != basic("otherkey"))
                return {401, R"({"message":"Unauthorized","error":401})", ""};
            if (has(r.body, "grant_type=https%3A%2F%2Foauth.reddit.com%2Fgrants%2Finstalled_client"))
                return {200, R"({"access_token":"guest-tok-)" + std::to_string(n) + R"(","token_type":"bearer","device_id":"x","expires_in":86400,"scope":"*"})", ""};
            if (has(r.body, "grant_type=authorization_code")) {
                if (!has(r.body, "code=thecode")) return {200, R"({"error":"invalid_grant"})", ""};
                return {200, R"({"access_token":"user-tok-)" + std::to_string(n) + R"(","token_type":"bearer","expires_in":3600,"refresh_token":"refresh-1","scope":"identity read"})", ""};
            }
            if (has(r.body, "grant_type=refresh_token")) {
                if (refuse_refresh) return {400, R"({"error":"invalid_grant"})", ""};
                return {200, R"({"access_token":"user-tok-)" + std::to_string(n) + R"(","token_type":"bearer","expires_in":3600,"scope":"identity read"})", ""};
            }
            return {400, R"({"error":"unsupported_grant_type"})", ""};
        }
        if (r.path == "/api/v1/revoke_token") return {200, "", ""};
        if (r.path == "/api/v1/me" && r.header("Authorization").rfind("bearer user-tok", 0) == 0) return {200, fixture("me.json"), ""};
        std::function<Resp(const Req &)> f;
        {
            std::lock_guard<std::mutex> lk(m);
            f = api;
        }
        return f(r);
    }
    void answer(std::function<Resp(const Req &)> f) {
        std::lock_guard<std::mutex> lk(m);
        api = std::move(f);
    }
};

struct Clock {
    std::mutex m;
    double t = 1000;
    std::vector<double> slept;
    double now() {
        std::lock_guard<std::mutex> lk(m);
        return t;
    }
    void sleep(double s) {
        std::lock_guard<std::mutex> lk(m);
        slept.push_back(s);
        t += s;
    }
    void advance(double s) {
        std::lock_guard<std::mutex> lk(m);
        t += s;
    }
};

struct Events {
    std::mutex m;
    std::vector<std::string> all;
    void add(const std::string &f) {
        std::lock_guard<std::mutex> lk(m);
        all.push_back(f);
    }
    std::string last() {
        std::lock_guard<std::mutex> lk(m);
        return all.empty() ? "" : all.back();
    }
    size_t size() {
        std::lock_guard<std::mutex> lk(m);
        return all.size();
    }
};

Config config(const std::string &dir, Server &srv, Clock &clock, Events &events) {
    Config c;
    c.data_dir = dir;
    c.version = "9.9.9";
    c.www = c.oauth = srv.url();
    c.now = [&clock] { return clock.now(); };
    c.sleep = [&clock](double s) { clock.sleep(s); };
    c.on_account = [&events](const std::string &f) { events.add(f); };
    return c;
}

std::string code_of(const Answer &a) { return a.error.code; }

}  // namespace

int main() {
    char tmpl[] = "/tmp/phx_reddit_session_XXXXXX";
    const std::string dir = mkdtemp(tmpl);
    const std::string log_path = dir + "/test.log";
    set_log_file(log_path);
    set_log_level(LogLevel::Debug);

    Fake fake;
    Server srv([&fake](const Req &r) { return fake.handle(r); });
    Clock clock;
    Events events;
    Http http;
    {
        Session s(config(dir, srv, clock, events));
        // ---- no key ----
        CHECK_EQ(s.account_json(), std::string(R"({"state":"none","client_id":"","name":"","icon":{"url":"","w":0,"h":0},"error":""})"));
        CHECK_EQ(code_of(s.api(http, "GET", "/hot")), std::string("no_client_id"));
        CHECK_EQ(s.authorize_url("st"), std::string());
        CHECK_EQ(srv.requests().size(), size_t(0));
        // device_id: made once, kept, 20-30 characters
        JsonDoc acct;
        std::string e;
        CHECK(JsonDoc::parse(slurp(dir + "/account.json"), acct, e));
        const std::string device = acct.root()["device_id"].string();
        CHECK(device.size() >= 20 && device.size() <= 30);

        // ---- a key Reddit does not know: refused, nothing changes ----
        Error err = s.set_client_id(http, "unknownkey");
        CHECK_EQ(err.code, std::string("refused"));
        CHECK(has(s.account_json(), R"("state":"none")"));
        CHECK_EQ(events.size(), size_t(0));

        // ---- the guest token ----
        CHECK(s.set_client_id(http, "testkey").ok());
        Req t = srv.last();
        CHECK_EQ(t.method, std::string("POST"));
        CHECK_EQ(t.path, std::string("/api/v1/access_token"));
        CHECK_EQ(t.header("Authorization"), basic("testkey"));
        CHECK_EQ(t.header("Content-Type"), std::string("application/x-www-form-urlencoded"));
        CHECK_EQ(t.body, "grant_type=https%3A%2F%2Foauth.reddit.com%2Fgrants%2Finstalled_client&device_id=" + device);
        CHECK_EQ(t.header("User-Agent"), std::string("bb10:com.zsavajji.phoenix:v9.9.9"));
        CHECK_EQ(events.last(), std::string(R"("state":"anon","client_id":"testkey","name":"","icon":{"url":"","w":0,"h":0},"error":"")"));
        CHECK(s.set_client_id(http, "testkey").ok());  // the same key: nothing to do
        CHECK_EQ(events.size(), size_t(1));

        fake.answer([](const Req &) { return Resp{200, R"({"kind":"Listing","data":{"children":[],"after":null}})", ""}; });
        Answer a = s.api(http, "GET", "/r/pics/hot", {{"t", "all"}, {"q", "cats & dogs"}});
        CHECK(a.ok());
        CHECK_EQ(a.root()["kind"].string(), std::string("Listing"));
        Req r = srv.last();
        CHECK_EQ(r.method, std::string("GET"));
        CHECK_EQ(r.target, std::string("/r/pics/hot?raw_json=1&t=all&q=cats%20%26%20dogs"));
        CHECK_EQ(r.header("Authorization"), std::string("bearer guest-tok-2"));
        CHECK_EQ(r.header("User-Agent"), std::string("bb10:com.zsavajji.phoenix:v9.9.9"));
        a = s.api(http, "POST", "/api/vote", {{"id", "t3_x"}, {"dir", "1"}});
        r = srv.last();
        CHECK_EQ(r.target, std::string("/api/vote?raw_json=1"));
        CHECK_EQ(r.body, std::string("id=t3_x&dir=1"));
        CHECK_EQ(r.header("Content-Type"), std::string("application/x-www-form-urlencoded"));
        CHECK_EQ(fake.tokens, 2);  // the token was kept

        // ---- the authorize url ----
        CHECK_EQ(s.authorize_url("st4te"),
                 srv.url() + "/api/v1/authorize.compact?client_id=testkey&response_type=code&state=st4te&redirect_uri=http%3A%2F%2F127.0.0.1%3A8970%2Fcb"
                             "&duration=permanent&scope=identity%20read%20mysubreddits%20vote%20save%20subscribe%20submit%20edit%20history%20privatemessages%20report");

        // ---- sign-in: a bad code, then the right one ----
        err = s.sign_in(http, "wrongcode");
        CHECK_EQ(err.code, std::string("refused"));
        CHECK(has(events.last(), R"("state":"anon")"));
        CHECK(has(events.last(), R"("error":"Reddit refused the sign-in code)"));
        CHECK(s.sign_in(http, "thecode").ok());
        bool found = false;
        for (const Req &q : srv.requests())
            if (q.path == "/api/v1/access_token" && has(q.body, "authorization_code") && has(q.body, "thecode")) {
                found = true;
                CHECK_EQ(q.body, std::string("grant_type=authorization_code&code=thecode&redirect_uri=http%3A%2F%2F127.0.0.1%3A8970%2Fcb"));
            }
        CHECK(found);
        CHECK_EQ(srv.last().path, std::string("/api/v1/me"));
        CHECK_EQ(events.last(), std::string(R"("state":"in","client_id":"testkey","name":"alice","icon":{"url":"https://styles.redditmedia.com/t5_me/styles/profileIcon_alice.png?width=256&height=256&s=me","w":0,"h":0},"error":"")"));
        CHECK(s.signed_in());
        CHECK_EQ(s.name(), std::string("alice"));
        // account.json: 0600, the refresh token in it, no temporary file left
        struct stat st;
        CHECK(::stat((dir + "/account.json").c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
        CHECK(::stat((dir + "/account.json.tmp").c_str(), &st) != 0);
        CHECK(has(slurp(dir + "/account.json"), R"("refresh_token":"refresh-1","name":"alice")"));

        a = s.api(http, "GET", "/api/v1/me");
        CHECK(a.ok());
        CHECK_EQ(srv.last().header("User-Agent"), std::string("bb10:com.zsavajji.phoenix:v9.9.9 (by /u/alice)"));
        CHECK(has(srv.last().header("Authorization"), "bearer user-tok-"));

        // ---- expiry: refreshed with the refresh token ----
        const int before = fake.tokens;
        clock.advance(4000);
        fake.answer([](const Req &) { return Resp{200, "{}", ""}; });
        CHECK(s.api(http, "GET", "/hot").ok());
        CHECK_EQ(fake.tokens, before + 1);
        bool refreshed = false;
        for (const Req &q : srv.requests())
            if (q.body == "grant_type=refresh_token&refresh_token=refresh-1") refreshed = true;
        CHECK(refreshed);
        const std::string tok = srv.last().header("Authorization");
        CHECK_EQ(tok, "bearer user-tok-" + std::to_string(before + 1));

        // ---- single flight: eight callers, one refresh ----
        clock.advance(4000);
        fake.token_delay_ms = 200;
        const int t0 = fake.tokens;
        std::vector<std::thread> th;
        std::atomic<int> oks{0};
        for (int i = 0; i < 8; i++)
            th.emplace_back([&] {
                Http h;
                if (s.api(h, "GET", "/hot").ok()) oks++;
            });
        for (auto &x : th) x.join();
        fake.token_delay_ms = 0;
        CHECK_EQ(fake.tokens, t0 + 1);
        CHECK_EQ(oks.load(), 8);

        // ---- 401 once: a new token, the call again ----
        std::atomic<int> unauth{1};
        fake.answer([&](const Req &) { return unauth-- > 0 ? Resp{401, error_body("unauthorized"), ""} : Resp{200, R"({"ok":1})", ""}; });
        const int t1 = fake.tokens;
        a = s.api(http, "GET", "/hot");
        CHECK(a.ok());
        CHECK_EQ(fake.tokens, t1 + 1);
        CHECK(s.signed_in());

        // ---- 401 twice, signed in: signed out, refused ----
        const size_t ev = events.size();
        fake.answer([&](const Req &) { return Resp{401, error_body("unauthorized"), ""}; });
        a = s.api(http, "GET", "/hot");
        CHECK_EQ(code_of(a), std::string("refused"));
        CHECK(!s.signed_in());
        CHECK_EQ(events.size(), ev + 1);
        CHECK(has(events.last(), R"("state":"anon")"));
        CHECK(has(events.last(), R"("error":"Reddit no longer accepts the sign-in: sign in again.")"));
        // ... a guest now: a new guest token once, then refused
        const int t2 = fake.tokens;
        a = s.api(http, "GET", "/hot");
        CHECK_EQ(code_of(a), std::string("refused"));
        CHECK_EQ(fake.tokens, t2 + 2);
        CHECK_EQ(events.size(), ev + 1);  // a guest has no account to lose

        // ---- the refresh token refused: signed out, with the event ----
        CHECK(s.sign_in(http, "thecode").ok());
        clock.advance(4000);
        fake.refuse_refresh = true;
        fake.answer([](const Req &) { return Resp{200, "{}", ""}; });
        a = s.api(http, "GET", "/hot");
        CHECK_EQ(code_of(a), std::string("refused"));
        CHECK(!s.signed_in());
        CHECK(has(events.last(), R"("state":"anon")"));
        CHECK(has(events.last(), R"("error":"Reddit no longer accepts the sign-in)"));
        CHECK(has(slurp(dir + "/account.json"), R"("refresh_token":"")"));
        fake.refuse_refresh = false;
        CHECK(s.api(http, "GET", "/hot").ok());  // and on as a guest
        CHECK(has(srv.last().header("Authorization"), "bearer guest-tok-"));

        // ---- the rate limit ----
        fake.answer([](const Req &) { return Resp{200, "{}", "x-ratelimit-remaining: 0.0\r\nx-ratelimit-used: 600\r\nx-ratelimit-reset: 5\r\n"}; });
        CHECK(s.api(http, "GET", "/hot").ok());
        fake.answer([](const Req &) { return Resp{200, "{}", "x-ratelimit-remaining: 598.0\r\nx-ratelimit-reset: 300\r\n"}; });
        size_t n = srv.requests().size();
        CHECK(s.api(http, "GET", "/hot").ok());  // waited the 5 s, then asked
        CHECK_EQ(clock.slept.size(), size_t(1));
        if (!clock.slept.empty()) CHECK_EQ(clock.slept.back(), 5.0);
        CHECK_EQ(srv.requests().size(), n + 1);
        fake.answer([](const Req &) { return Resp{200, "{}", "X-Ratelimit-Remaining: 0\r\nX-Ratelimit-Reset: 42\r\n"}; });
        CHECK(s.api(http, "GET", "/hot").ok());
        n = srv.requests().size();
        a = s.api(http, "GET", "/hot");  // 42 s is too long: not asked at all
        CHECK_EQ(code_of(a), std::string("rate_limited"));
        CHECK_EQ(a.error.message, std::string("42"));
        CHECK_EQ(srv.requests().size(), n);
        clock.advance(43);
        // 429: once more after a short wait; twice is rate_limited; a long wait at once
        std::atomic<int> busy{1};
        fake.answer([&](const Req &) { return busy-- > 0 ? Resp{429, error_body("too_many"), "x-ratelimit-reset: 3\r\n"} : Resp{200, "{}", ""}; });
        CHECK(s.api(http, "GET", "/hot").ok());
        CHECK_EQ(clock.slept.back(), 3.0);
        fake.answer([](const Req &) { return Resp{429, error_body("too_many"), "x-ratelimit-reset: 2\r\n"}; });
        a = s.api(http, "GET", "/hot");
        CHECK_EQ(code_of(a), std::string("rate_limited"));
        CHECK_EQ(a.error.message, std::string("2"));
        fake.answer([](const Req &) { return Resp{429, error_body("too_many"), "x-ratelimit-reset: 50\r\n"}; });
        n = srv.requests().size();
        a = s.api(http, "GET", "/hot");
        CHECK_EQ(a.error.message, std::string("50"));
        CHECK_EQ(srv.requests().size(), n + 1);

        // ---- each error mapping ----
        const struct {
            int status;
            std::string body, code, message;
        } errors[] = {
            {403, error_body("private"), "forbidden", "private"},
            {403, error_body("quarantined"), "forbidden", "quarantined"},
            {403, error_body("gold_only"), "forbidden", "gold_only"},
            {403, "", "forbidden", "forbidden"},
            {404, error_body("not_found"), "not_found", "Not Found"},
            {404, error_body("banned"), "not_found", "banned"},
            {200, R"({"message":"Forbidden","error":403,"reason":"private"})", "forbidden", "private"},
            {500, "<html>oops</html>", "network", "HTTP 500"},
            {503, "", "network", "HTTP 503"},
            {200, error_body("ratelimit"), "reddit", "RATELIMIT: you are doing that too much. try again in 9 minutes."},
            {200, error_body("two"), "reddit", "SUBREDDIT_NOEXIST: that subreddit doesn't exist; NO_TEXT: we need something here"},
            {400, error_body("two"), "reddit", "SUBREDDIT_NOEXIST: that subreddit doesn't exist; NO_TEXT: we need something here"},
            {400, R"({"fields":["title"],"explanation":"please enter a title","message":"Bad Request","reason":"NO_TEXT"})", "reddit", "NO_TEXT: please enter a title"},
            {409, R"({"message":"Conflict","error":409})", "reddit", "Conflict"},
            {200, "<!doctype html><title>whoa there, pardner</title>", "network", "Reddit's answer is not JSON"},
        };
        for (const auto &x : errors) {
            fake.answer([&](const Req &) { return Resp{x.status, x.body, ""}; });
            a = s.api(http, "GET", "/r/x/about");
            CHECK_EQ(code_of(a), x.code);
            CHECK_EQ(a.error.message, x.message);
        }
        fake.answer([](const Req &) { return Resp{200, "", ""}; });
        CHECK(s.api(http, "POST", "/api/save", {{"id", "t3_x"}}).ok());  // an empty body is {}

        // ---- sign-out: revoked at Reddit, a guest ----
        CHECK(s.sign_in(http, "thecode").ok());
        s.sign_out(http);
        Req rv = srv.last();
        CHECK_EQ(rv.path, std::string("/api/v1/revoke_token"));
        CHECK_EQ(rv.body, std::string("token=refresh-1&token_type_hint=refresh_token"));
        CHECK_EQ(rv.header("Authorization"), basic("testkey"));
        CHECK(has(events.last(), R"("state":"anon","client_id":"testkey","name":"")"));

        // ---- a new key signs out; "" forgets it ----
        CHECK(s.sign_in(http, "thecode").ok());
        CHECK(s.set_client_id(http, "otherkey").ok());
        CHECK(has(events.last(), R"("state":"anon","client_id":"otherkey")"));
        CHECK_EQ(srv.last().path, std::string("/api/v1/revoke_token"));  // the old key's sign-in
        CHECK(s.sign_in(http, "thecode").ok());
        CHECK(s.set_client_id(http, "").ok());
        CHECK_EQ(events.last(), std::string(R"("state":"none","client_id":"","name":"","icon":{"url":"","w":0,"h":0},"error":"")"));
        CHECK(has(slurp(dir + "/account.json"), "\"device_id\":\"" + device + "\""));  // kept

        // ---- the network is down ----
        CHECK(s.set_client_id(http, "testkey").ok());
        Config c = config(dir, srv, clock, events);
        c.oauth = "http://127.0.0.1:1";
        Session down(c);
        CHECK_EQ(code_of(down.api(http, "GET", "/hot")), std::string("network"));
        c.www = "http://127.0.0.1:1";
        Session down2(c);
        clock.advance(100000);  // so that it must ask for a token
        CHECK_EQ(code_of(down2.api(http, "GET", "/hot")), std::string("network"));
        CHECK_EQ(down2.set_client_id(http, "otherkey").code, std::string("network"));
    }
    {   // ---- from disk: the account comes back ----
        Session s(config(dir, srv, clock, events));
        CHECK(has(s.account_json(), R"("state":"anon","client_id":"testkey")"));
        CHECK(s.sign_in(http, "thecode").ok());
    }
    {
        Session s(config(dir, srv, clock, events));
        CHECK(has(s.account_json(), R"("state":"in","client_id":"testkey","name":"alice")"));
    }

    // ---- no token, code or key in the log ----
    set_log_file("");
    const std::string logged = slurp(log_path);
    CHECK(has(logged, "reddit: token"));  // it did log
    for (const char *secret : {"guest-tok", "user-tok", "refresh-1", "testkey", "otherkey", "thecode", "unknownkey"}) {
        if (has(logged, secret)) std::fprintf(stderr, "the log has %s\n", secret);
        CHECK(!has(logged, secret));
    }
    std::system(("rm -rf " + dir).c_str());
    return check_done();
}
