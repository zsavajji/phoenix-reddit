#include "setup/server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

#include "setup/strings.h"
#include "util/log.h"

namespace phx::setup {
namespace {

constexpr size_t kMaxHead = 8192;
constexpr size_t kMaxBody = 8192;
constexpr int kTimeoutMs = 5000;
const char *const kRedirect = "http://127.0.0.1:8970/cb";

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;  // SO_NOSIGPIPE is set on the socket instead
#endif

// ---- text helpers -----------------------------------------------------------------------------

std::string html(const std::string &s) {  // for text and for attribute values
    std::string o;
    o.reserve(s.size());
    for (char c : s) {
        switch (c) {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': o += "&quot;"; break;
        case '\'': o += "&#39;"; break;
        default: o += c;
        }
    }
    return o;
}

std::string trim(const std::string &s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) b++;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) e--;
    return s.substr(b, e - b);
}

int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Percent-decoding; `+` is a space (form encoding). False on a malformed escape.
bool decode(const std::string &in, std::string &out) {
    out.clear();
    for (size_t i = 0; i < in.size(); i++) {
        const char c = in[i];
        if (c == '+') {
            out += ' ';
        } else if (c == '%') {
            if (i + 2 >= in.size()) return false;
            const int h = hexval(in[i + 1]), l = hexval(in[i + 2]);
            if (h < 0 || l < 0) return false;
            out += char(h * 16 + l);
            i += 2;
        } else {
            out += c;
        }
    }
    return true;
}

using Fields = std::vector<std::pair<std::string, std::string>>;

// "a=1&b=2" -> fields. False on a malformed escape.
bool parse_query(const std::string &q, Fields &f) {
    f.clear();
    size_t i = 0;
    while (i <= q.size()) {
        size_t e = q.find('&', i);
        if (e == std::string::npos) e = q.size();
        if (e > i) {
            const std::string pair = q.substr(i, e - i);
            const size_t eq = pair.find('=');
            std::string k, v;
            if (!decode(pair.substr(0, eq), k)) return false;
            if (eq != std::string::npos && !decode(pair.substr(eq + 1), v)) return false;
            f.emplace_back(std::move(k), std::move(v));
        }
        i = e + 1;
    }
    return true;
}

bool get(const Fields &f, const std::string &key, std::string &v) {
    for (const auto &p : f)
        if (p.first == key) {
            v = p.second;
            return true;
        }
    return false;
}

bool iequals(const std::string &a, const char *b) {
    const size_t n = std::strlen(b);
    if (a.size() != n) return false;
    for (size_t i = 0; i < n; i++) {
        char x = a[i];
        if (x >= 'A' && x <= 'Z') x = char(x + 32);
        if (x != b[i]) return false;
    }
    return true;
}

// ---- pages ------------------------------------------------------------------------------------

// The first %1 of `t` replaced by `v`.
std::string fill(const char *t, const std::string &v) {
    std::string o = t;
    const size_t p = o.find("%1");
    if (p != std::string::npos) o.replace(p, 2, v);
    return o;
}

const char *tr(int lang, Str id) { return kText[lang][id]; }

// The index in kLangCodes of the first language the Accept-Language header names; 0 (English) if none.
int pick_lang(const std::string &accept_language) {
    size_t i = 0;
    while (i <= accept_language.size()) {
        size_t e = accept_language.find(',', i);
        if (e == std::string::npos) e = accept_language.size();
        std::string item = accept_language.substr(i, e - i);
        i = e + 1;
        bool dropped = false;
        const size_t semi = item.find(';');
        if (semi != std::string::npos) {
            const std::string param = trim(item.substr(semi + 1));
            if (param.compare(0, 2, "q=") == 0 || param.compare(0, 2, "Q=") == 0)
                dropped = std::strtod(param.c_str() + 2, nullptr) <= 0;
            item.resize(semi);
        }
        if (dropped) continue;
        item = trim(item);
        item = item.substr(0, item.find_first_of("-_"));
        for (char &c : item)
            if (c >= 'A' && c <= 'Z') c = char(c + 32);
        if (item == "in") item = "id";  // the old Java/Android code for Indonesian
        for (size_t k = 0; k < sizeof kLangCodes / sizeof *kLangCodes; k++)
            if (item == kLangCodes[k]) return int(k);
    }
    return 0;
}

const char *const kStyle =
    "body{font:16px/1.5 sans-serif;color:#222;background:#f6f6f6;margin:0}"
    "main{max-width:36rem;margin:0 auto;padding:1rem}"
    "h1{font-size:1.5rem}h2{font-size:1.15rem;margin-top:1.5rem}"
    "section{background:#fff;border:1px solid #ddd;border-radius:6px;padding:0 1rem 1rem;margin:1rem 0}"
    "code{background:#eee;padding:0 .25rem;word-break:break-all}"
    "input[type=text]{width:100%;box-sizing:border-box;font:inherit;padding:.5rem;margin:.25rem 0}"
    "button,a.btn{display:inline-block;font:inherit;padding:.5rem 1rem;border:0;border-radius:4px;"
    "background:#ff4500;color:#fff;text-decoration:none;cursor:pointer}"
    ".box{padding:.5rem 1rem;border-radius:4px;margin:1rem 0}"
    ".err{background:#fde8e8;border:1px solid #e0a0a0}.ok{background:#e6f4e6;border:1px solid #a0d0a0}"
    "</style></head><body><main>";
const char *const kTail = "</main></body></html>\n";

std::string page_head(int lang) {
    return std::string("<!doctype html>\n<html lang=\"") + kLangCodes[lang] +
           "\"><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
           "<title>" + html(tr(lang, kTitle)) + "</title><style>" + kStyle;
}

struct Notice {
    std::string ok, err;
};

std::string boxes(const Notice &n) {
    std::string o;
    if (!n.err.empty()) o += "<div class=\"box err\" role=\"alert\">" + html(n.err) + "</div>";
    if (!n.ok.empty()) o += "<div class=\"box ok\">" + html(n.ok) + "</div>";
    return o;
}

std::string notice_page(int lang, const std::string &title, const Notice &n) {
    return page_head(lang) + "<h1>" + html(title) + "</h1>" + boxes(n) + "<p><a href=\"/\">" + html(tr(lang, kBack)) + "</a></p>" + kTail;
}

// ---- the connection ---------------------------------------------------------------------------

struct Response {
    int code = 200;
    std::string body;
    std::string allow;
};

const char *reason(int code) {
    switch (code) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 411: return "Length Required";
    case 413: return "Payload Too Large";
    case 431: return "Request Header Fields Too Large";
    default: return "Error";
    }
}

Response error_page(int code, const std::string &text) {
    Response r;
    r.code = code;
    r.body = page_head(0) + "<h1>" + std::to_string(code) + " " + reason(code) + "</h1><p>" + html(text) +
             "</p><p><a href=\"/\">Back to the setup page</a></p>" + kTail;
    return r;
}

void send_response(int fd, const Response &r) {
    std::string out = "HTTP/1.1 " + std::to_string(r.code) + " " + reason(r.code) + "\r\n";
    out += "Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
           "Referrer-Policy: no-referrer\r\nConnection: close\r\n";
    if (!r.allow.empty()) out += "Allow: " + r.allow + "\r\n";
    out += "Content-Length: " + std::to_string(r.body.size()) + "\r\n\r\n" + r.body;
    for (size_t off = 0; off < out.size();) {
        const ssize_t n = ::send(fd, out.data() + off, out.size() - off, kSendFlags);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return;
        }
        off += size_t(n);
    }
}

enum class Read { Ok, Closed, Timeout };

// Appends what the socket has (at most `chunk` bytes), waiting until `deadline`.
Read read_more(int fd, std::string &buf, size_t chunk, std::chrono::steady_clock::time_point deadline) {
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0) return Read::Timeout;
        pollfd p{fd, POLLIN, 0};
        const int r = ::poll(&p, 1, int(left));
        if (r < 0) {
            if (errno == EINTR) continue;
            return Read::Closed;
        }
        if (r == 0) return Read::Timeout;
        char tmp[2048];
        const ssize_t n = ::recv(fd, tmp, std::min(chunk, sizeof tmp), 0);
        if (n > 0) {
            buf.append(tmp, size_t(n));
            return Read::Ok;
        }
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        return Read::Closed;
    }
}

}  // namespace

// ---- Server -----------------------------------------------------------------------------------

Server::Server(Hooks hooks) : hooks_(std::move(hooks)) {}
Server::~Server() { stop(); }

bool Server::start(int port, std::string &err) {
    if (running_) {
        err = "already running";
        return false;
    }
    if (port < 0 || port > 65535) {
        err = "bad port";
        return false;
    }
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        err = std::string("socket: ") + std::strerror(errno);
        return false;
    }
    const int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(uint16_t(port));
    if (::bind(fd, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 || ::listen(fd, 8) != 0) {
        err = "port " + std::to_string(port) + ": " + std::strerror(errno);
        ::close(fd);
        return false;
    }
    socklen_t len = sizeof a;
    ::getsockname(fd, reinterpret_cast<sockaddr *>(&a), &len);
    listen_fd_ = fd;
    port_ = ntohs(a.sin_port);
    stop_ = false;
    running_ = true;
    thread_ = std::thread([this] { loop(); });
    log_info("setup page listening on port " + std::to_string(port_));
    return true;
}

void Server::stop() {
    if (!thread_.joinable()) return;
    stop_ = true;
    {
        std::lock_guard<std::mutex> lk(m_);
        if (conn_fd_ >= 0) ::shutdown(conn_fd_, SHUT_RDWR);
    }
    thread_.join();
    ::close(listen_fd_);
    listen_fd_ = -1;
    running_ = false;
    port_ = 0;
}

void Server::loop() {
    while (!stop_) {
        pollfd p{listen_fd_, POLLIN, 0};
        const int r = ::poll(&p, 1, 100);
        if (r <= 0) continue;
        const int c = ::accept(listen_fd_, nullptr, nullptr);
        if (c < 0) continue;
#ifdef SO_NOSIGPIPE
        const int one = 1;
        ::setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
        timeval tv{kTimeoutMs / 1000, 0};
        ::setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        {
            std::lock_guard<std::mutex> lk(m_);
            conn_fd_ = c;
        }
        if (!stop_) serve(c);
        {
            std::lock_guard<std::mutex> lk(m_);
            conn_fd_ = -1;
        }
        ::close(c);
    }
}

void Server::serve(int fd) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kTimeoutMs);
    std::string buf;
    size_t head_end = std::string::npos;
    while ((head_end = buf.find("\r\n\r\n")) == std::string::npos) {
        if (buf.size() >= kMaxHead) return send_response(fd, error_page(431, "The request head is too large."));
        const Read r = read_more(fd, buf, kMaxHead - buf.size(), deadline);
        if (r == Read::Closed) return;
        if (r == Read::Timeout) {
            if (!buf.empty()) send_response(fd, error_page(408, "The request took too long."));
            return;
        }
    }
    if (head_end + 4 > kMaxHead) return send_response(fd, error_page(431, "The request head is too large."));

    // request line and headers
    const std::string head = buf.substr(0, head_end);
    std::string body = buf.substr(head_end + 4);
    const size_t le = head.find("\r\n");
    const std::string line = head.substr(0, le);
    const size_t s1 = line.find(' '), s2 = s1 == std::string::npos ? s1 : line.find(' ', s1 + 1);
    if (s2 == std::string::npos) return send_response(fd, error_page(400, "Malformed request line."));
    const std::string method = line.substr(0, s1), target = line.substr(s1 + 1, s2 - s1 - 1), version = line.substr(s2 + 1);
    if (version.compare(0, 5, "HTTP/") != 0 || target.empty() || target[0] != '/')
        return send_response(fd, error_page(400, "Malformed request line."));

    bool has_length = false, has_te = false, bad_length = false;
    std::string accept_language;
    size_t length = 0;
    for (size_t pos = le == std::string::npos ? head.size() : le + 2; pos < head.size();) {
        size_t e = head.find("\r\n", pos);
        if (e == std::string::npos) e = head.size();
        const std::string h = head.substr(pos, e - pos);
        pos = e + 2;
        const size_t colon = h.find(':');
        if (colon == std::string::npos) continue;
        const std::string name = h.substr(0, colon), value = trim(h.substr(colon + 1));
        if (iequals(name, "content-length")) {
            size_t v = 0;
            bool ok = !value.empty() && value.size() <= 9;
            for (char c : value) {
                if (c < '0' || c > '9') ok = false;
                else v = v * 10 + size_t(c - '0');
            }
            if (!ok || (has_length && v != length)) bad_length = true;
            has_length = true;
            length = v;
        } else if (iequals(name, "transfer-encoding")) {
            has_te = true;
        } else if (iequals(name, "accept-language")) {
            accept_language = value;
        }
    }

    const size_t q = target.find('?');
    const std::string path = target.substr(0, q), query = q == std::string::npos ? "" : target.substr(q + 1);
    log_debug("setup: " + method + " " + path);  // never the query: it carries the code

    if (method != "GET" && method != "POST") {
        Response r = error_page(405, "This page answers GET and POST only.");
        r.allow = "GET, POST";
        return send_response(fd, r);
    }
    const bool post = method == "POST";
    const bool known_get = path == "/" || path == "/cb";
    const bool known_post = path == "/key" || path == "/paste";
    if (!known_get && !known_post) return send_response(fd, error_page(404, "There is nothing here."));
    if (post != known_post) {
        Response r = error_page(405, post ? "Use GET for this address." : "Use POST for this address.");
        r.allow = post ? "GET" : "POST";
        return send_response(fd, r);
    }

    Fields form;
    if (post) {
        if (bad_length) return send_response(fd, error_page(400, "Bad Content-Length."));
        if (!has_length || has_te) return send_response(fd, error_page(411, "A Content-Length is required."));
        if (length > kMaxBody) return send_response(fd, error_page(413, "The request body is too large."));
        while (body.size() < length) {
            const Read r = read_more(fd, body, length - body.size(), deadline);
            if (r == Read::Closed) return;
            if (r == Read::Timeout) return send_response(fd, error_page(408, "The request took too long."));
        }
        body.resize(length);
        if (!parse_query(body, form)) return send_response(fd, error_page(400, "Malformed percent-escape in the form."));
    }
    Fields params;
    if (!parse_query(query, params)) return send_response(fd, error_page(400, "Malformed percent-escape in the address."));

    // ---- the pages ----
    const int lang = pick_lang(accept_language);
    auto page = [&](const Notice &n) {
        Response r;
        const std::string id = hooks_.client_id ? hooks_.client_id() : "";
        const std::string who = hooks_.signed_in_as ? hooks_.signed_in_as() : "";
        const std::string url = (!id.empty() && hooks_.authorize_url) ? hooks_.authorize_url() : "";
        std::string b = page_head(lang);
        b += "<h1>" + html(tr(lang, kTitle)) + "</h1>";
        b += boxes(n);
        if (!who.empty()) b += "<div class=\"box ok\">" + html(fill(tr(lang, kSignedAs), who)) + "</div>";
        b += std::string("<section><h2>") + html(tr(lang, kKeyHead)) + "</h2><p>" + fill(tr(lang, kKeyHowto), kRedirect) +
             "</p><form method=\"post\" action=\"/key\"><label for=\"k\">" + html(tr(lang, kKeyLabel)) + "</label>";
        // A saved key is never sent back: the page is open to the whole network while it is up.
        if (!id.empty()) b += "<p>" + html(tr(lang, kKeySavedNote)) + "</p>";
        b += std::string("<input type=\"text\" id=\"k\" name=\"client_id\" value=\"\"") +
             (id.empty() ? "" : " placeholder=\"************\"") +
             " autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\"><button type=\"submit\">" + html(tr(lang, kSave)) +
             "</button></form></section>";
        b += "<section><h2>" + html(tr(lang, kSigninHead)) + "</h2>";
        if (url.empty()) {
            b += "<p>" + html(tr(lang, kKeyFirst)) + "</p></section>";
        } else {
            b += "<p><a class=\"btn\" href=\"" + html(url) + "\">" + html(tr(lang, kSigninButton)) + "</a></p><p>" +
                 fill(tr(lang, kSigninNote), kRedirect) + "</p></section>";
            b += "<section><h2>" + html(tr(lang, kPasteHead)) + "</h2><p>" + html(tr(lang, kPasteHowto)) +
                 "</p><form method=\"post\" action=\"/paste\"><label for=\"u\">" + html(tr(lang, kAddressLabel)) + "</label>"
                 "<input type=\"text\" id=\"u\" name=\"url\" placeholder=\"http://127.0.0.1:8970/cb?state=\xE2\x80\xA6&amp;code=\xE2\x80\xA6\" "
                 "autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\"><button type=\"submit\">" + html(tr(lang, kFinishButton)) +
                 "</button></form></section>";
        }
        b += kTail;
        r.body = std::move(b);
        return r;
    };

    // Reddit's answer (from /cb or a pasted address): an error, or state and code.
    auto outcome = [&](const Fields &f) {
        std::string err, state, code;
        get(f, "error", err);
        get(f, "state", state);
        get(f, "code", code);
        Response r;
        Notice n;
        if (!err.empty()) {
            n.err = err == "access_denied" ? tr(lang, kDenied) : fill(tr(lang, kRefused), err);
        } else if (state.empty() || code.empty()) {
            n.err = tr(lang, kNoCode);
        } else {
            const std::string m = hooks_.finish ? hooks_.finish(state, code) : "finish is not available";
            if (!m.empty()) {
                n.err = m;
            } else {
                const std::string who = hooks_.signed_in_as ? hooks_.signed_in_as() : "";
                n.ok = who.empty() ? tr(lang, kSignedInPlain) : fill(tr(lang, kSignedAs), who);
            }
        }
        r.body = notice_page(lang, tr(lang, n.ok.empty() ? kFailedHead : kSignedHead), n);
        return r;
    };

    if (path == "/") return send_response(fd, page({}));
    if (path == "/cb") return send_response(fd, outcome(params));
    if (path == "/key") {
        std::string id;
        get(form, "client_id", id);
        id = trim(id);
        Notice n;
        // An empty field is not "forget the key": the field is empty whenever a key is saved.
        if (id.empty()) n.err = tr(lang, kEnterKey);
        else n.err = hooks_.set_client_id ? hooks_.set_client_id(id) : "setting the key is not available";
        if (n.err.empty()) n.ok = tr(lang, kKeySaved);
        return send_response(fd, page(n));
    }
    // /paste: the address the browser ended on; only its query string matters
    std::string pasted;
    get(form, "url", pasted);
    pasted = trim(pasted);
    const size_t hash = pasted.find('#');  // Reddit ends the address with "#_"
    if (hash != std::string::npos) pasted.resize(hash);
    std::string pq;
    if (const size_t k = pasted.find('?'); k != std::string::npos) pq = pasted.substr(k + 1);
    else if (pasted.find("code=") != std::string::npos || pasted.find("error=") != std::string::npos) pq = pasted;
    Fields pf;
    if (!parse_query(pq, pf)) pf.clear();
    return send_response(fd, outcome(pf));
}

std::string lan_address() {
    ifaddrs *list = nullptr;
    if (::getifaddrs(&list) != 0) return "";
    std::string found;
    for (const ifaddrs *i = list; i && found.empty(); i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
        if (!(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK)) continue;
        const in_addr ip = reinterpret_cast<const sockaddr_in *>(i->ifa_addr)->sin_addr;
        const uint32_t h = ntohl(ip.s_addr);
        if ((h >> 24) == 127 || h == 0) continue;
        char text[INET_ADDRSTRLEN];
        if (::inet_ntop(AF_INET, &ip, text, sizeof text)) found = text;
    }
    ::freeifaddrs(list);
    return found;
}

}  // namespace phx::setup
