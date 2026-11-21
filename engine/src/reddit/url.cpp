#include "reddit/url.h"

#include <algorithm>
#include <cctype>

#include "util/json.h"

namespace phx::reddit {
namespace {

struct Url {
    std::string host, path, query;  // host lowercased, no port; path without query; query without '?'
};

std::string lower(std::string s) {
    for (char &c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

bool starts_ci(std::string_view s, std::string_view p) { return s.size() >= p.size() && lower(std::string(s.substr(0, p.size()))) == p; }

bool ends_ci(std::string_view s, std::string_view suf) { return s.size() >= suf.size() && lower(std::string(s.substr(s.size() - suf.size()))) == suf; }

// http(s)://host[:port][/path][?query][#fragment]; false for anything else.
bool parse(std::string_view s, Url &u) {
    size_t at;
    if (starts_ci(s, "https://")) at = 8;
    else if (starts_ci(s, "http://")) at = 7;
    else return false;
    const size_t end = std::min(s.find_first_of("/?#", at), s.size());
    std::string host(s.substr(at, end - at));
    if (host.find('@') != std::string::npos) return false;
    if (const size_t c = host.find(':'); c != std::string::npos) host.erase(c);
    if (host.empty()) return false;
    for (unsigned char c : host)
        if (!std::isalnum(c) && c != '.' && c != '-') return false;
    u.host = lower(host);
    std::string rest(s.substr(end));
    if (const size_t h = rest.find('#'); h != std::string::npos) rest.erase(h);
    const size_t q = rest.find('?');
    u.query = q == std::string::npos ? "" : rest.substr(q + 1);
    u.path = rest.substr(0, q);
    return true;
}

std::vector<std::string> segments(const std::string &path) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i <= path.size()) {
        const size_t j = std::min(path.find('/', i), path.size());
        if (j > i) out.push_back(path.substr(i, j - i));
        i = j + 1;
    }
    return out;
}

bool is_host(const std::string &h, const std::string &domain) {
    return h == domain || (h.size() > domain.size() && h.compare(h.size() - domain.size() - 1, std::string::npos, "." + domain) == 0);
}

bool all_of(const std::string &s, size_t max, const char *extra) {
    return !s.empty() && s.size() <= max && std::all_of(s.begin(), s.end(), [&](char c) {
        return std::isalnum((unsigned char)c) || std::string_view(extra).find(c) != std::string_view::npos;
    });
}
bool is_media_id(const std::string &s) { return all_of(s, 64, "_-"); }    // as the media module takes them
bool is_thing_id(const std::string &s) { return all_of(s, 16, ""); }      // base 36
bool is_sub_name(const std::string &s) { return all_of(s, 64, "_+"); }    // a+b is a multireddit
bool is_user_name(const std::string &s) { return all_of(s, 64, "_-"); }

int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = char(std::tolower((unsigned char)c));
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// The value of `key` in a query string, percent-decoded ('+' is a space); "" when absent.
std::string query_value(const std::string &query, const std::string &key) {
    size_t i = 0;
    while (i <= query.size()) {
        const size_t j = std::min(query.find('&', i), query.size());
        const std::string pair = query.substr(i, j - i);
        const size_t eq = pair.find('=');
        if (pair.substr(0, eq) == key && eq != std::string::npos) {
            std::string out;
            for (size_t k = eq + 1; k < pair.size(); k++) {
                if (pair[k] == '+') out += ' ';
                else if (pair[k] == '%' && k + 2 < pair.size() &&hexval(pair[k + 1]) >= 0 && hexval(pair[k + 2]) >= 0) {
                    out += char(hexval(pair[k + 1]) * 16 + hexval(pair[k + 2]));
                    k += 2;
                } else out += pair[k];
            }
            return out;
        }
        i = j + 1;
    }
    return "";
}

std::string post(const std::string &id, const std::string &comment, int context) {
    return JsonOut().str("kind", "post").str("id", lower(id)).str("comment", lower(comment)).num("context", comment.empty() ? 0 : context).object();
}
std::string named(const char *kind, const std::string &name) { return JsonOut().str("kind", kind).str("name", name).object(); }

// A path on reddit.com: the result, or "" when it is not a place the app shows.
std::string reddit_path(const Url &u, int depth);
std::string route_at(std::string_view in, int depth);

std::string reddit_path(const Url &u, int depth) {
    const std::vector<std::string> seg = segments(u.path);
    if (seg.empty()) return "";
    const std::string k0 = lower(seg[0]);
    const auto key = [&](size_t i) { return i < seg.size() ? lower(seg[i]) : std::string(); };
    int context = std::atoi(query_value(u.query, "context").c_str());
    context = std::clamp(context, 0, 8);
    // .../comments/<id>[/<slug>[/<comment>]] from index i (the "comments" segment)
    const auto thread = [&](size_t i) -> std::string {
        if (seg.size() <= i + 1 || !is_thing_id(seg[i + 1])) return "";
        const std::string c = seg.size() > i + 3 ? seg[i + 3] : "";
        if (!c.empty() && !is_thing_id(c)) return "";
        return post(seg[i + 1], c, context);
    };
    if (k0 == "r" && seg.size() >= 2) {
        if (!is_sub_name(seg[1])) return "";
        if (seg.size() == 2) return named("sub", seg[1]);
        const std::string k2 = key(2);
        if (k2 == "comments") return thread(2);
        static const char *const places[] = {"hot", "new", "top", "rising", "controversial", "best", "gilded", "about"};
        for (const char *p : places)
            if (k2 == p) return named("sub", seg[1]);
        return "";  // s/ (share links), wiki/, submit, search, ...
    }
    if (k0 == "comments") return thread(0);
    if ((k0 == "u" || k0 == "user") && seg.size() >= 2) {
        if (!is_user_name(seg[1])) return "";
        if (key(2) == "comments" && seg.size() > 3) return thread(2);  // a post on a profile
        if (key(2) == "s" || key(2) == "m") return "";
        return named("user", seg[1]);
    }
    if (k0 == "gallery" && seg.size() >= 2 && is_thing_id(seg[1])) return post(seg[1], "", 0);
    if (k0 == "media" && depth == 0) {  // reddit.com/media?url=<the picture>
        const std::string inner = query_value(u.query, "url");
        if (!inner.empty()) return route_at(inner, depth + 1);
    }
    return "";
}

std::string route_at(std::string_view in, int depth) {
    std::string s(in);
    while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
    s.erase(0, std::min(s.size(), s.find_first_not_of(" \t\r\n")));
    const auto link = [](const std::string &url) { return JsonOut().str("kind", "link").str("url", url).object(); };
    std::string abs = s;
    if (s.size() >= 2 && s[0] == '/' && s[1] == '/') abs = "https:" + s;
    else if (!s.empty() && s[0] == '/') abs = "https://www.reddit.com" + s;
    Url u;
    if (!parse(abs, u)) return link(s);
    for (unsigned char c : abs)
        if (c <= 0x20 || c == 0x7f) return link(s);
    if (u.host == "redd.it") {
        const std::vector<std::string> seg = segments(u.path);
        if (seg.size() == 1 && is_thing_id(seg[0])) return post(seg[0], "", 0);
        return link(abs);
    }
    if (is_host(u.host, "reddit.com")) {
        const std::string r = reddit_path(u, depth);
        return r.empty() ? link(abs) : r;
    }
    if (const std::string m = media_url(abs); !m.empty()) return JsonOut().str("kind", "video").str("media", m).object();
    if (u.host == "i.redd.it" || is_host(u.host, "preview.redd.it") || is_picture_url(abs))
        return JsonOut().str("kind", "image").str("url", unescape_amp(abs)).object();
    return link(abs);
}

}  // namespace

std::string url_encode(std::string_view s) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size());
    for (const char ch : s) {
        const auto c = (unsigned char)ch;
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') {
            out += ch;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string form_encode(const Params &p) {
    std::string out;
    for (const auto &[k, v] : p) out += (out.empty() ? "" : "&") + url_encode(k) + "=" + url_encode(v);
    return out;
}

bool listing_path_ok(std::string_view path) {
    if (path.empty() || path[0] != '/' || path.size() > 512 || path.find("..") != std::string_view::npos) return false;
    for (const char ch : path) {
        const auto c = (unsigned char)ch;
        if (c <= 0x20 || c >= 0x7f || ch == '?' || ch == '#' || ch == '%' || ch == '\\') return false;
    }
    return true;
}

std::string unescape_amp(std::string_view url) {
    std::string out(url);
    for (size_t p = 0; (p = out.find("&amp;", p)) != std::string::npos;) out.erase(++p, 4);  // one level
    return out;
}

std::string media_url(std::string_view url) {
    Url u;
    if (!parse(url, u)) return "";
    const std::vector<std::string> seg = segments(u.path);
    const std::string whole(url.substr(0, url.find('#')));
    if (u.host == "v.redd.it") return !seg.empty() && is_media_id(seg[0]) ? "https://v.redd.it/" + seg[0] + "/DASHPlaylist.mpd" : "";
    if (is_host(u.host, "redgifs.com")) {
        if (seg.size() < 2 || (seg[0] != "watch" && seg[0] != "ifr" && seg[0] != "i")) return "";
        return is_media_id(seg[0] == "i" ? seg[1].substr(0, seg[1].find('.')) : seg[1]) ? whole : "";
    }
    if (u.host == "streamable.com" || u.host == "www.streamable.com") {
        const bool ok = (seg.size() == 1 && is_media_id(seg[0])) || (seg.size() == 2 && (seg[0] == "o" || seg[0] == "e") && is_media_id(seg[1]));
        return ok ? whole : "";
    }
    if (u.host == "i.imgur.com" && ends_ci(u.path, ".gifv")) return whole;
    if (ends_ci(u.path, ".mp4")) return whole;
    return "";
}

bool is_picture_url(std::string_view url) {
    Url u;
    if (!parse(url, u)) return false;
    for (const char *e : {".jpg", ".jpeg", ".png", ".gif"})
        if (ends_ci(u.path, e)) return true;
    return false;
}

std::string route(std::string_view url) {
    try {
        return route_at(url, 0);
    } catch (...) {  // bad_alloc at most; route never fails
        return JsonOut().str("kind", "link").str("url", url).object();
    }
}

}  // namespace phx::reddit
