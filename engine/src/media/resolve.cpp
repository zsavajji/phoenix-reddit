#include "media/resolve.h"

#include <algorithm>
#include <cctype>

#include "util/json.h"

namespace phx {

const char *const kBrowserUA =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) "
    "Chrome/140.0.0.0 Safari/537.36";

namespace {

struct Parts {
    std::string host, path, query;  // host lowercased; path without query; query without '?'
};

bool split(const std::string &url, Parts &p) {
    size_t at;
    if (url.rfind("https://", 0) == 0) at = 8;
    else if (url.rfind("http://", 0) == 0) at = 7;
    else return false;
    size_t end = url.find_first_of("/?#", at);
    std::string host = url.substr(at, end == std::string::npos ? std::string::npos : end - at);
    if (const size_t col = host.find(':'); col != std::string::npos) host.erase(col);
    if (const size_t ua = host.find('@'); ua != std::string::npos) return false;  // no userinfo tricks
    if (host.empty()) return false;
    for (char &c : host) c = char(std::tolower((unsigned char)c));
    p.host = host;
    p.path.clear();
    p.query.clear();
    if (end != std::string::npos) {
        std::string rest = url.substr(end);
        if (const size_t h = rest.find('#'); h != std::string::npos) rest.erase(h);
        if (const size_t q = rest.find('?'); q != std::string::npos) {
            p.query = rest.substr(q + 1);
            rest.erase(q);
        }
        p.path = rest;
    }
    return true;
}

std::vector<std::string> segments(const std::string &path) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < path.size()) {
        const size_t j = path.find('/', i);
        const std::string s = path.substr(i, j == std::string::npos ? std::string::npos : j - i);
        if (!s.empty()) out.push_back(s);
        if (j == std::string::npos) break;
        i = j + 1;
    }
    return out;
}

bool ends_with_ci(const std::string &s, const std::string &suf) {
    if (s.size() < suf.size()) return false;
    for (size_t i = 0; i < suf.size(); i++)
        if (std::tolower((unsigned char)s[s.size() - suf.size() + i]) != suf[i]) return false;
    return true;
}

std::string lower(std::string s) {
    for (char &c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

bool is_host(const std::string &h, const std::string &domain) {
    return h == domain || (h.size() > domain.size() && h.compare(h.size() - domain.size() - 1, std::string::npos, "." + domain) == 0);
}

bool is_id(const std::string &s) {
    if (s.empty() || s.size() > 64) return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '-'; });
}

}  // namespace

Target classify_url(const std::string &url) {
    Target t;
    Parts p;
    if (!split(url, p)) return t;
    const std::vector<std::string> seg = segments(p.path);

    if (p.host == "v.redd.it") {
        if (seg.empty() || !is_id(seg[0])) return t;
        t.host = Host::Dash;
        t.url = "https://v.redd.it/" + seg[0] + "/DASHPlaylist.mpd";
        return t;
    }
    if (is_host(p.host, "redgifs.com")) {
        // /watch/<id>, /ifr/<id>, /i/<id>.jpg (id may have a suffix like -mobile)
        if (seg.size() >= 2 && (seg[0] == "watch" || seg[0] == "ifr" || seg[0] == "i")) {
            std::string id = seg[1];
            if (seg[0] == "i") id = id.substr(0, id.find('.'));
            if (is_id(id)) {
                t.host = Host::Redgifs;
                t.id = lower(id);
                return t;
            }
        }
        return t;
    }
    if (p.host == "streamable.com" || p.host == "www.streamable.com") {
        if (seg.size() == 1 && is_id(seg[0])) {
            t.host = Host::Streamable;
            t.id = seg[0];
            return t;
        }
        if (seg.size() == 2 && (seg[0] == "o" || seg[0] == "e") && is_id(seg[1])) {
            t.host = Host::Streamable;
            t.id = seg[1];
            return t;
        }
        return t;
    }
    if (p.host == "i.imgur.com" && ends_with_ci(p.path, ".gifv")) {
        t.host = Host::File;
        t.url = "https://i.imgur.com" + p.path.substr(0, p.path.size() - 5) + ".mp4";
        return t;
    }
    // Also Reddit's MP4 rendition of a gif: https://preview.redd.it/<id>.gif?format=mp4&s=...
    const bool redd_mp4 = (p.host == "redd.it" || ends_with_ci(p.host, ".redd.it")) &&
                          ("&" + p.query + "&").find("&format=mp4&") != std::string::npos;
    if (ends_with_ci(p.path, ".mp4") || redd_mp4) {
        t.host = Host::File;
        t.url = url.substr(0, url.find('#'));
        return t;
    }
    return t;
}

bool parse_redgifs_token(std::string_view body, std::string &token) {
    JsonDoc doc;
    std::string err;
    if (!JsonDoc::parse(body, doc, err)) return false;
    token = doc.root()["token"].string();
    return !token.empty();
}

static bool pick_url(Json a, Json b, std::string &url) {  // a first, b as the fallback
    url = a.string();
    if (url.empty()) url = b.string();
    return !url.empty();
}

bool parse_redgifs_gif(std::string_view body, int max_height, std::string &url) {
    JsonDoc doc;
    std::string err;
    if (!JsonDoc::parse(body, doc, err)) return false;
    const Json urls = doc.root()["gif"]["urls"];
    return max_height <= 480 ? pick_url(urls["sd"], urls["hd"], url) : pick_url(urls["hd"], urls["sd"], url);
}

bool parse_streamable(std::string_view body, int max_height, std::string &url) {
    JsonDoc doc;
    std::string err;
    if (!JsonDoc::parse(body, doc, err)) return false;
    const Json files = doc.root()["files"];
    if (max_height <= 480) {
        if (!pick_url(files["mp4-mobile"]["url"], files["mp4"]["url"], url)) return false;
    } else if (!pick_url(files["mp4"]["url"], files["mp4-mobile"]["url"], url)) {
        return false;
    }
    if (url.rfind("https:https://", 0) == 0) url.erase(0, 6);  // seen live: "https:https://cdn..."
    if (url.rfind("//", 0) == 0) url = "https:" + url;
    return true;
}

bool Resolver::resolve(const std::string &url, int max_height, Http &http, const std::atomic<bool> &cancel,
                       Source &out, ResolveError &err) {
    const Target t = classify_url(url);
    out = Source{};
    auto fail = [&](const char *code, std::string msg) {
        err = {code, std::move(msg)};
        return false;
    };
    // One GET: false with err set on any failure; the body in `r`.
    auto get = [&](const std::string &u, std::vector<std::pair<std::string, std::string>> h, HttpResponse &r,
                   bool allow401) {
        HttpRequest req;
        req.url = u;
        req.headers = std::move(h);
        req.headers.emplace_back("User-Agent", kBrowserUA);
        req.timeout_s = 15;
        req.cancel = &cancel;
        r = http.send(req);
        if (cancel) return fail("cancelled", "cancelled");
        if (allow401 && r.status == 401) return true;
        if (!r.ok()) {
            if (r.status == 404 || r.status == 410 || r.status == 403) return fail("not_found", "not found: " + u);
            return fail("network", r.error.empty() ? "status " + std::to_string(r.status) : r.error);
        }
        return true;
    };

    switch (t.host) {
        case Host::None:
            return fail("unsupported", "no resolver for this url");
        case Host::Dash:
            out.dash = true;
            out.url = t.url;
            out.headers = {{"User-Agent", kBrowserUA}};
            return true;
        case Host::File:
            out.url = t.url;
            out.headers = {{"User-Agent", kBrowserUA}};
            return true;
        case Host::Streamable: {
            HttpResponse r;
            if (!get("https://api.streamable.com/videos/" + t.id, {}, r, false)) return false;
            if (!parse_streamable(r.body, max_height, out.url)) return fail("unsupported", "streamable: no mp4 file");
            out.headers = {{"User-Agent", kBrowserUA}};
            return true;
        }
        case Host::Redgifs: {
            HttpResponse r;
            for (int attempt = 0; attempt < 2; attempt++) {
                if (token_.empty()) {
                    if (!get("https://api.redgifs.com/v2/auth/temporary", {}, r, false)) return false;
                    if (!parse_redgifs_token(r.body, token_)) return fail("network", "redgifs: no token");
                }
                if (!get("https://api.redgifs.com/v2/gifs/" + t.id, {{"Authorization", "Bearer " + token_}}, r, true))
                    return false;
                if (r.status == 401) {
                    token_.clear();  // expired: ask again once
                    continue;
                }
                if (!parse_redgifs_gif(r.body, max_height, out.url)) return fail("unsupported", "redgifs: no mp4 file");
                out.headers = {{"User-Agent", kBrowserUA}};
                return true;
            }
            return fail("network", "redgifs: token refused");
        }
    }
    return fail("unsupported", "no resolver for this url");
}

}  // namespace phx
