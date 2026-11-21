// The setup page's server, against a raw socket client: routes, escaping, hardening.
// SIGPIPE is deliberately not ignored here: the server must survive it by itself.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "setup/server.h"

using namespace phx::setup;

namespace {

struct Reply {
    bool got = false;
    int status = 0;
    std::string head, body;
    std::string header(const std::string &name) const {  // "" if absent
        const std::string key = "\r\n" + name + ": ";
        const size_t p = head.find(key);
        if (p == std::string::npos) return "";
        const size_t s = p + key.size(), e = head.find("\r\n", s);
        return head.substr(s, e == std::string::npos ? std::string::npos : e - s);
    }
};

int dial(int port) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(uint16_t(port));
    if (::connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0) {
        ::close(fd);
        return -1;
    }
    const int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    return fd;
}

void send_all(int fd, const std::string &s) {
    for (size_t off = 0; off < s.size();) {
        const ssize_t n = ::send(fd, s.data() + off, s.size() - off, 0);
        if (n <= 0) return;
        off += size_t(n);
    }
}

// Reads until the peer closes, at most `ms`. `closed` tells whether the close came.
std::string read_all(int fd, int ms, bool *closed = nullptr) {
    std::string out;
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    if (closed) *closed = false;
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now()).count();
        if (left <= 0) return out;
        pollfd p{fd, POLLIN, 0};
        if (::poll(&p, 1, int(left)) <= 0) return out;
        char buf[4096];
        const ssize_t n = ::recv(fd, buf, sizeof buf, 0);
        if (n <= 0) {
            if (closed) *closed = true;
            return out;
        }
        out.append(buf, size_t(n));
    }
}

Reply parse(const std::string &raw) {
    Reply r;
    const size_t e = raw.find("\r\n\r\n");
    if (e == std::string::npos || raw.compare(0, 9, "HTTP/1.1 ") != 0) return r;
    r.got = true;
    r.status = std::atoi(raw.c_str() + 9);
    r.head = raw.substr(0, e);
    r.body = raw.substr(e + 4);
    return r;
}

Reply request(int port, const std::string &raw) {
    const int fd = dial(port);
    if (fd < 0) return {};
    send_all(fd, raw);
    const std::string got = read_all(fd, 8000);
    ::close(fd);
    return parse(got);
}

Reply get(int port, const std::string &target) { return request(port, "GET " + target + " HTTP/1.1\r\nHost: x\r\n\r\n"); }

Reply post(int port, const std::string &target, const std::string &body) {
    return request(port, "POST " + target + " HTTP/1.1\r\nHost: x\r\nContent-Type: application/x-www-form-urlencoded\r\n"
                         "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body);
}

bool has(const std::string &hay, const std::string &needle) { return hay.find(needle) != std::string::npos; }

struct Rec {
    std::string key, name, authorize = "https://www.reddit.com/api/v1/authorize.compact?client_id=K&state=S&duration=permanent";
    std::string set_msg, finish_msg;
    std::vector<std::string> set_calls;
    std::vector<std::pair<std::string, std::string>> finish_calls;
    Hooks hooks() {
        Hooks h;
        h.client_id = [this] { return key; };
        h.set_client_id = [this](const std::string &id) {
            set_calls.push_back(id);
            if (set_msg.empty()) key = id;
            return set_msg;
        };
        h.authorize_url = [this] { return key.empty() ? "" : authorize; };
        h.finish = [this](const std::string &s, const std::string &c) {
            finish_calls.emplace_back(s, c);
            return finish_msg;
        };
        h.signed_in_as = [this] { return name; };
        return h;
    }
};

double since(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}

}  // namespace

int main() {
    Rec rec;
    Server srv(rec.hooks());
    std::string err;
    CHECK(!srv.running());
    CHECK(srv.start(0, err));
    CHECK_EQ(err, std::string(""));
    CHECK(srv.running());
    const int port = srv.port();
    CHECK(port > 0);

    // ---- GET / ----
    {
        const Reply r = get(port, "/");
        CHECK_EQ(r.status, 200);
        CHECK_EQ(r.header("Content-Type"), "text/html; charset=utf-8");
        CHECK_EQ(r.header("Cache-Control"), "no-store");
        CHECK_EQ(r.header("X-Content-Type-Options"), "nosniff");
        CHECK_EQ(r.header("Referrer-Policy"), "no-referrer");
        CHECK_EQ(r.header("Connection"), "close");
        CHECK_EQ(r.header("Content-Length"), std::to_string(r.body.size()));
        CHECK(has(r.body, "<title>Phoenix for Reddit \xE2\x80\x94 setup</title>"));
        CHECK(has(r.body, "name=\"viewport\""));
        CHECK(has(r.body, "<h1>Phoenix for Reddit \xE2\x80\x94 setup</h1>"));
        CHECK(has(r.body, "1. API key"));
        CHECK(has(r.body, "reddit.com/prefs/apps"));
        CHECK(has(r.body, "<b>installed app</b>"));
        CHECK(has(r.body, "<code>http://127.0.0.1:8970/cb</code>"));
        CHECK(has(r.body, "<form method=\"post\" action=\"/key\">"));
        CHECK(has(r.body, "name=\"client_id\" value=\"\""));
        CHECK(has(r.body, "2. Sign in"));
        CHECK(has(r.body, "Save an API key first."));
        CHECK(!has(r.body, "Sign in with Reddit"));
        CHECK(!has(r.body, "3. Signing in from another device"));
        CHECK(has(r.body, "<html lang=\"en\">"));
        CHECK(!has(r.body, "Signed in as"));
        CHECK(!has(r.body, "<script"));
        CHECK(!has(r.body, "src="));  // nothing external
        CHECK(r.body.find("<h1>") < r.body.find("1. API key"));
        CHECK(r.body.find("1. API key") < r.body.find("2. Sign in"));
        const Reply q = get(port, "/?x=1&y=%41");  // a query on / is ignored
        CHECK_EQ(q.status, 200);
    }
    {
        rec.key = "AbC123_x-y";
        rec.name = "alice";
        const Reply r = get(port, "/");
        CHECK_EQ(r.status, 200);
        // A saved key is never sent back: an empty field, asterisks as its placeholder.
        CHECK(has(r.body, "name=\"client_id\" value=\"\" placeholder=\"************\""));
        CHECK(has(r.body, "A key is saved. Enter a new one to replace it."));
        CHECK(!has(r.body, "AbC123_x-y"));
        CHECK(has(r.body, "<a class=\"btn\" href=\"https://www.reddit.com/api/v1/authorize.compact?client_id=K&amp;state=S&amp;duration=permanent\">Sign in with Reddit</a>"));
        CHECK(has(r.body, "After you allow access, Reddit sends the browser to an address starting with <code>http://127.0.0.1:8970/cb</code>. "
                          "On the BlackBerry itself, that finishes the sign-in. On a computer or another phone that page does not load, "
                          "and that is expected: go on to step 3."));
        CHECK(has(r.body, "3. Signing in from another device"));
        CHECK(r.body.find("2. Sign in") < r.body.find("3. Signing in from another device"));
        CHECK(has(r.body, "<form method=\"post\" action=\"/paste\">"));
        CHECK(has(r.body, "name=\"url\""));
        CHECK(has(r.body, "Signed in as u/alice"));
        CHECK(!has(r.body, "Save an API key first."));
        CHECK(!has(r.body, "target="));  // the same tab
    }

    // ---- language, from Accept-Language ----
    {
        auto lang_get = [&](const std::string &al) {
            return request(port, "GET / HTTP/1.1\r\nHost: x\r\nAccept-Language: " + al + "\r\n\r\n");
        };
        Reply r = lang_get("it-IT,it;q=0.9,en;q=0.8");
        CHECK(has(r.body, "<html lang=\"it\">"));
        CHECK(has(r.body, "1. Chiave API"));
        CHECK(has(lang_get("xx-YY, de;q=0.5").body, "<html lang=\"de\">"));
        CHECK(has(lang_get("fr;q=0, ru").body, "<html lang=\"ru\">"));
        CHECK(has(lang_get("fr;q=0").body, "<html lang=\"en\">"));
        CHECK(has(lang_get("in-ID").body, "<html lang=\"id\">"));
        CHECK(has(lang_get("PL").body, "<html lang=\"pl\">"));
        const Reply v = request(port, "POST /key HTTP/1.1\r\nHost: x\r\nAccept-Language: vi\r\nContent-Length: 10\r\n\r\nclient_id=");
        CHECK_EQ(v.status, 200);
        CHECK(has(v.body, "Hãy nhập một khóa."));
    }

    // ---- POST /key ----
    {
        rec.set_calls.clear();
        const Reply r = post(port, "/key", "client_id=abc%2Bdef+x%20y&other=1");
        CHECK_EQ(r.status, 200);
        CHECK_EQ(rec.set_calls.size(), size_t(1));
        CHECK_EQ(rec.set_calls.empty() ? "" : rec.set_calls[0], "abc+def x y");
        CHECK(has(r.body, "The key was saved."));
        CHECK(!has(r.body, "abc+def x y"));
        const Reply t = post(port, "/key", "client_id=%20%20K9%0A");  // surrounding whitespace goes
        CHECK_EQ(rec.set_calls.back(), "K9");
        CHECK_EQ(t.status, 200);
        // An empty field changes nothing: it is empty whenever a key is saved.
        const size_t calls = rec.set_calls.size();
        const Reply e = post(port, "/key", "client_id=");
        CHECK_EQ(rec.set_calls.size(), calls);
        CHECK(has(e.body, "Enter a key."));
        CHECK(!has(e.body, "The key was saved."));
        const Reply n = post(port, "/key", "nothing=1");
        CHECK_EQ(rec.set_calls.size(), calls);
        CHECK_EQ(n.status, 200);
        rec.set_msg = "Reddit does not know that key.";
        const Reply m = post(port, "/key", "client_id=zzz");
        CHECK(has(m.body, "class=\"box err\""));
        CHECK(has(m.body, "Reddit does not know that key."));
        CHECK(!has(m.body, "The key was saved."));
        rec.set_msg.clear();
    }

    // ---- GET /cb ----
    {
        rec.key = "K";
        rec.finish_calls.clear();
        const Reply r = get(port, "/cb?state=S%2B1&code=C%2F1%3D&scope=x");
        CHECK_EQ(r.status, 200);
        CHECK_EQ(rec.finish_calls.size(), size_t(1));
        CHECK(!rec.finish_calls.empty() && rec.finish_calls[0] == std::make_pair(std::string("S+1"), std::string("C/1=")));
        CHECK(has(r.body, "Signed in as u/alice"));
        CHECK(has(r.body, "href=\"/\""));
        rec.finish_calls.clear();
        const Reply d = get(port, "/cb?error=access_denied&state=S");
        CHECK_EQ(d.status, 200);
        CHECK(rec.finish_calls.empty());
        CHECK(has(d.body, "access was denied"));
        const Reply o = get(port, "/cb?error=server_error");
        CHECK(has(o.body, "server_error"));
        const Reply no = get(port, "/cb");
        CHECK(rec.finish_calls.empty());
        CHECK(has(no.body, "no sign-in code"));
        get(port, "/cb?state=S");
        get(port, "/cb?code=C");
        CHECK(rec.finish_calls.empty());
        rec.finish_msg = "Reddit said no: invalid_grant";
        const Reply f = get(port, "/cb?state=S&code=C");
        CHECK_EQ(rec.finish_calls.size(), size_t(1));
        CHECK(has(f.body, "class=\"box err\""));
        CHECK(has(f.body, "Reddit said no: invalid_grant"));
        CHECK(!has(f.body, "Signed in as"));
        rec.finish_msg.clear();
    }

    // ---- POST /paste ----
    {
        auto paste = [&](const std::string &raw) {
            rec.finish_calls.clear();
            std::string enc;
            for (unsigned char c : raw) {
                static const char *hex = "0123456789ABCDEF";
                if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) enc += char(c);
                else enc += std::string("%") + hex[c >> 4] + hex[c & 15];
            }
            return post(port, "/paste", "url=" + enc);
        };
        const std::pair<std::string, std::string> want{"st8", "co/de"};
        Reply r = paste("http://127.0.0.1:8970/cb?state=st8&code=co%2Fde#_");
        CHECK_EQ(r.status, 200);
        CHECK_EQ(rec.finish_calls.size(), size_t(1));
        CHECK(!rec.finish_calls.empty() && rec.finish_calls[0] == want);
        CHECK(has(r.body, "Signed in as u/alice"));
        paste("127.0.0.1:8970/cb?state=st8&code=co%2Fde");  // no scheme
        CHECK(rec.finish_calls.size() == 1 && rec.finish_calls[0] == want);
        paste("  \n http://127.0.0.1:8970/cb?code=co%2Fde&state=st8 \r\n");  // whitespace
        CHECK(rec.finish_calls.size() == 1 && rec.finish_calls[0] == want);
        paste("/cb?state=st8&code=co/de");  // a path only
        CHECK(rec.finish_calls.size() == 1 && rec.finish_calls[0] == want);
        paste("?state=st8&code=co/de");
        CHECK(rec.finish_calls.size() == 1 && rec.finish_calls[0] == want);
        paste("state=st8&code=co/de");  // just the query
        CHECK(rec.finish_calls.size() == 1 && rec.finish_calls[0] == want);
        paste("https://127.0.0.1:8970/cb?state=st8&code=co/de&scope=a+b");
        CHECK(rec.finish_calls.size() == 1 && rec.finish_calls[0] == want);
        r = paste("http://127.0.0.1:8970/cb?error=access_denied&state=st8");
        CHECK(rec.finish_calls.empty());
        CHECK(has(r.body, "access was denied"));
        r = paste("hello world");
        CHECK_EQ(r.status, 200);
        CHECK(rec.finish_calls.empty());
        CHECK(has(r.body, "no sign-in code"));
        paste("");
        CHECK(rec.finish_calls.empty());
        paste("http://127.0.0.1:8970/cb?state=%zz&code=x");  // bad escape in the pasted text
        CHECK(rec.finish_calls.empty());
        paste("http://127.0.0.1:8970/cb?state=onlystate");
        CHECK(rec.finish_calls.empty());
        r = post(port, "/paste", "other=1");
        CHECK_EQ(r.status, 200);
        CHECK(has(r.body, "no sign-in code"));
        rec.finish_msg = "<b>boom</b>";
        r = paste("http://127.0.0.1:8970/cb?state=a&code=b");
        CHECK(has(r.body, "&lt;b&gt;boom&lt;/b&gt;"));
        CHECK(!has(r.body, "<b>boom"));
        rec.finish_msg.clear();
    }

    // ---- escaping ----
    {
        const std::string nasty = "<script>\"'&";
        const std::string esc = "&lt;script&gt;&quot;&#39;&amp;";
        rec.set_calls.clear();
        rec.set_msg = nasty;
        Reply r = post(port, "/key", "client_id=%3Cscript%3E%22%27%26");
        CHECK_EQ(rec.set_calls.size(), size_t(1));
        CHECK_EQ(rec.set_calls.empty() ? "" : rec.set_calls[0], nasty);
        CHECK(has(r.body, "<div class=\"box err\" role=\"alert\">" + esc + "</div>"));
        CHECK(!has(r.body, "<script"));
        rec.set_msg.clear();
        rec.key = nasty;
        rec.name = nasty;
        rec.authorize = "https://www.reddit.com/x?a=\"><script>&b='";
        r = get(port, "/");
        CHECK(has(r.body, "name=\"client_id\" value=\"\""));   // the key itself is not on the page
        CHECK(has(r.body, "Signed in as u/" + esc));
        CHECK(has(r.body, "href=\"https://www.reddit.com/x?a=&quot;&gt;&lt;script&gt;&amp;b=&#39;\""));
        CHECK(!has(r.body, "<script"));
        rec.finish_msg = "";
        r = get(port, "/cb?state=a&code=b");
        CHECK(has(r.body, "Signed in as u/" + esc));
        CHECK(!has(r.body, "<script"));
        r = get(port, "/cb?error=%3Cscript%3E%22");
        CHECK(has(r.body, "&lt;script&gt;&quot;"));
        CHECK(!has(r.body, "<script"));
        rec.key = "K";
        rec.name = "alice";
        rec.authorize = "https://www.reddit.com/api/v1/authorize.compact?client_id=K&state=S&duration=permanent";
    }

    // ---- 404 / 405 / 400 / 411 / 413 / 431 ----
    CHECK_EQ(get(port, "/favicon.ico").status, 404);
    CHECK_EQ(get(port, "/nope").status, 404);
    CHECK_EQ(get(port, "/key/x").status, 404);
    CHECK_EQ(get(port, "//").status, 404);
    CHECK_EQ(post(port, "/nope", "a=b").status, 404);
    {
        Reply r = request(port, "PUT / HTTP/1.1\r\nHost: x\r\n\r\n");
        CHECK_EQ(r.status, 405);
        CHECK_EQ(r.header("Allow"), "GET, POST");
        CHECK_EQ(request(port, "DELETE /key HTTP/1.1\r\n\r\n").status, 405);
        CHECK_EQ(request(port, "HEAD / HTTP/1.1\r\n\r\n").status, 405);
        CHECK_EQ(request(port, "PUT /nope HTTP/1.1\r\n\r\n").status, 405);
        CHECK_EQ(get(port, "/key").status, 405);
        CHECK_EQ(get(port, "/paste").status, 405);
        CHECK_EQ(post(port, "/", "a=b").status, 405);
        CHECK_EQ(post(port, "/cb", "a=b").status, 405);
        CHECK_EQ(r.header("Cache-Control"), "no-store");
        CHECK_EQ(request(port, "POST /key HTTP/1.1\r\nHost: x\r\n\r\n").status, 411);
        CHECK_EQ(request(port, "POST /key HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n0\r\n\r\n").status, 411);
        CHECK_EQ(request(port, "POST /key HTTP/1.1\r\nContent-Length: abc\r\n\r\n").status, 400);
        CHECK_EQ(request(port, "POST /key HTTP/1.1\r\nContent-Length: -1\r\n\r\n").status, 400);
        CHECK_EQ(request(port, "POST /key HTTP/1.1\r\nContent-Length: 3\r\nContent-Length: 4\r\n\r\nabcd").status, 400);
        CHECK_EQ(request(port, "POST /key HTTP/1.1\r\nContent-Length: 8193\r\n\r\n").status, 413);  // refused before the body comes
        CHECK_EQ(post(port, "/key", "client_id=" + std::string(9000, 'a')).status, 413);
        rec.set_calls.clear();
        CHECK_EQ(post(port, "/key", "client_id=" + std::string(8000, 'a')).status, 200);  // under the cap
        CHECK_EQ(rec.set_calls.size(), size_t(1));
        CHECK_EQ(post(port, "/key", "client_id=%zz").status, 400);
        CHECK_EQ(post(port, "/key", "client_id=%4").status, 400);
        CHECK_EQ(post(port, "/key", "client_id=%").status, 400);
        CHECK_EQ(get(port, "/cb?state=%").status, 400);
        CHECK_EQ(get(port, "/cb?state=%g1&code=x").status, 400);
        CHECK_EQ(request(port, "GARBAGE\r\n\r\n").status, 400);
        CHECK_EQ(request(port, "GET /\r\n\r\n").status, 400);
        CHECK_EQ(request(port, "GET x HTTP/1.1\r\n\r\n").status, 400);
        CHECK_EQ(request(port, "GET / FTP/1.0\r\n\r\n").status, 400);
        CHECK_EQ(request(port, "GET / HTTP/1.1\r\nX: " + std::string(9000, 'a') + "\r\n\r\n").status, 431);
        CHECK_EQ(request(port, "GET /" + std::string(9000, 'a') + " HTTP/1.1\r\n\r\n").status, 431);
        CHECK_EQ(request(port, std::string(9000, 'a')).status, 431);
        CHECK_EQ(get(port, "/").status, 200);  // still alive after all of it
        const Reply h10 = request(port, "GET / HTTP/1.0\r\n\r\n");
        CHECK_EQ(h10.status, 200);
        CHECK_EQ(request(port, "get / HTTP/1.1\r\n\r\n").status, 405);  // methods are case-sensitive
        CHECK_EQ(request(port, "POST /key HTTP/1.1\r\ncontent-length: 11\r\n\r\nclient_id=a").status, 200);
        CHECK_EQ(rec.set_calls.back(), "a");
    }

    // ---- a request split across many small writes ----
    {
        rec.set_calls.clear();
        const std::string body = "client_id=split%20key";
        const std::string raw = "POST /key HTTP/1.1\r\nHost: x\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
        const int fd = dial(port);
        CHECK(fd >= 0);
        for (size_t i = 0; i < raw.size(); i++) {
            send_all(fd, raw.substr(i, 1));
            if (i % 8 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const Reply r = parse(read_all(fd, 5000));
        ::close(fd);
        CHECK_EQ(r.status, 200);
        CHECK_EQ(rec.set_calls.size(), size_t(1));
        CHECK_EQ(rec.set_calls.empty() ? "" : rec.set_calls[0], "split key");
        // head in one packet, body in a later one
        const int fd2 = dial(port);
        send_all(fd2, "POST /key HTTP/1.1\r\nContent-Length: 12\r\n\r\n");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        send_all(fd2, "client_id=");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        send_all(fd2, "ab");
        const Reply r2 = parse(read_all(fd2, 5000));
        ::close(fd2);
        CHECK_EQ(r2.status, 200);
        CHECK_EQ(rec.set_calls.back(), "ab");
    }

    // ---- clients that vanish: no SIGPIPE, no wedge ----
    for (int i = 0; i < 20; i++) {
        const int fd = dial(port);
        send_all(fd, "GET / HTTP/1.1\r\n\r\n");
        linger l{1, 0};  // close with a reset
        ::setsockopt(fd, SOL_SOCKET, SO_LINGER, &l, sizeof l);
        ::close(fd);
    }
    for (int i = 0; i < 5; i++) {  // connect and close, and a half request
        const int fd = dial(port);
        if (i % 2) send_all(fd, "POST /key HTTP/1.1\r\nContent-Length: 50\r\n\r\nclient_id=");
        ::close(fd);
    }
    CHECK_EQ(get(port, "/").status, 200);

    // ---- a silent connection is dropped after the timeout; the next one is served ----
    {
        const auto t0 = std::chrono::steady_clock::now();
        const int slow = dial(port);
        CHECK(slow >= 0);
        const int next = dial(port);  // queued behind it
        send_all(next, "GET / HTTP/1.1\r\n\r\n");
        const Reply r = parse(read_all(next, 15000));
        ::close(next);
        const double waited = since(t0);
        CHECK_EQ(r.status, 200);
        CHECK(waited > 4.0);
        CHECK(waited < 9.0);
        bool closed = false;
        const std::string leftover = read_all(slow, 2000, &closed);
        CHECK(closed);
        CHECK(leftover.empty());  // nothing was sent to a silent connection
        ::close(slow);
        // a trickle that never completes gets a 408 at the same deadline
        const auto t1 = std::chrono::steady_clock::now();
        const int trickle = dial(port);
        send_all(trickle, "GET / HT");
        const Reply tr = parse(read_all(trickle, 15000));
        ::close(trickle);
        CHECK_EQ(tr.status, 408);
        CHECK(since(t1) > 4.0 && since(t1) < 9.0);
    }

    // ---- start twice on one port ----
    {
        Rec other;
        Server s2(other.hooks());
        std::string e2;
        CHECK(!s2.start(port, e2));
        CHECK(!e2.empty());
        CHECK(!s2.running());
        std::string e3;
        CHECK(!srv.start(0, e3));  // the same server again
        CHECK(!e3.empty());
        CHECK_EQ(srv.port(), port);
        CHECK(!s2.start(70000, e2));
        s2.stop();  // never started: harmless
    }

    // ---- stop() with a connection open; idempotent; restart ----
    {
        const int idle = dial(port);
        CHECK(idle >= 0);
        const int half = dial(port);
        send_all(half, "GET / HT");
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const auto t0 = std::chrono::steady_clock::now();
        srv.stop();
        CHECK(since(t0) < 2.0);
        CHECK(!srv.running());
        srv.stop();
        bool closed = false;
        read_all(idle, 3000, &closed);
        CHECK(closed);
        ::close(idle);
        ::close(half);
        CHECK_EQ(dial(port), -1);  // nobody listens any more
        CHECK(srv.start(port, err));  // the port is free at once (SO_REUSEADDR)
        CHECK_EQ(srv.port(), port);
        CHECK_EQ(get(port, "/").status, 200);
    }

    // ---- a hook that blocks, and stop() from the destructor ----
    {
        Rec slow;
        Hooks h = slow.hooks();
        h.finish = [](const std::string &, const std::string &) {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            return std::string();
        };
        Server s(h);
        std::string e;
        CHECK(s.start(0, e));
        const auto t0 = std::chrono::steady_clock::now();
        const Reply r = get(s.port(), "/cb?state=a&code=b");
        CHECK_EQ(r.status, 200);
        CHECK(since(t0) >= 0.29);
    }  // ~Server

    // ---- lan_address ----
    {
        const std::string ip = lan_address();
        if (!ip.empty()) {
            in_addr a{};
            CHECK_EQ(::inet_pton(AF_INET, ip.c_str(), &a), 1);
            CHECK(ip.compare(0, 4, "127.") != 0);
            CHECK(ip != "0.0.0.0");
        }
        std::printf("lan_address: '%s'\n", ip.c_str());
    }

    srv.stop();
    return check_done();
}
