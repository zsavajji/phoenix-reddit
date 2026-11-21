#include "reddit/session.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>
#include <thread>

#include "util/base64.h"
#include "util/log.h"

namespace phx::reddit {
namespace {

constexpr const char *kScopes = "identity read mysubreddits vote save subscribe submit edit history privatemessages report";

Error err(std::string code, std::string message) { return {std::move(code), std::move(message)}; }

std::string seconds_text(double s) { return std::to_string(int64_t(std::ceil(std::max(s, 0.0)))); }

// Reddit's own error text from a body: json.errors joined, else reason / explanation / message.
std::string reddit_errors(Json root) {
    std::string out;
    for (Json e : root["json"]["errors"].items()) {
        std::string one = e[0].string();
        if (!e[1].str().empty()) one += (one.empty() ? "" : ": ") + e[1].string();
        if (!one.empty()) out += (out.empty() ? "" : "; ") + one;
    }
    return out;
}
std::string reason(Json root, const std::string &dflt) {
    if (!root["reason"].str().empty()) return root["reason"].string();
    if (!root["explanation"].str().empty()) return root["explanation"].string();
    if (!root["message"].str().empty()) return root["message"].string();
    return dflt;
}

}  // namespace

std::string random_string(size_t n) {
    static const char abc[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    std::string bytes(n, '\0');
    std::ifstream in("/dev/urandom", std::ios::binary);
    if (!in.read(bytes.data(), std::streamsize(n))) {
        std::random_device rd;
        for (char &c : bytes) c = char(rd());
    }
    std::string out;
    for (const char c : bytes) out += abc[(unsigned char)c % 36];
    return out;
}

Session::Session(Config cfg) : cfg_(std::move(cfg)) {
    if (!cfg_.now)
        cfg_.now = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    if (!cfg_.sleep) cfg_.sleep = [](double s) { std::this_thread::sleep_for(std::chrono::duration<double>(s)); };
    std::ifstream in(cfg_.data_dir + "/account.json");
    std::stringstream ss;
    ss << in.rdbuf();
    JsonDoc doc;
    std::string e;
    if (!ss.str().empty() && JsonDoc::parse(ss.str(), doc, e)) {
        const Json r = doc.root();
        client_id_ = r["client_id"].string();
        device_id_ = r["device_id"].string();
        refresh_ = r["refresh_token"].string();
        name_ = r["name"].string();
        icon_ = {r["icon"]["url"].string(), r["icon"]["w"].i64(), r["icon"]["h"].i64()};
        if (client_id_.empty()) refresh_.clear();
    } else if (!ss.str().empty()) {
        log_warn("reddit: account.json unreadable, starting without an account: " + e);
    }
    std::lock_guard<std::mutex> lk(m_);
    if (device_id_.size() < 20 || device_id_.size() > 30) {
        device_id_ = random_string(25);
        save_locked();
    }
}

double Session::now() const { return cfg_.now(); }

std::string Session::fields_locked(const std::string &error) const {
    const char *state = client_id_.empty() ? "none" : refresh_.empty() ? "anon" : "in";
    return JsonOut().str("state", state).str("client_id", client_id_).str("name", refresh_.empty() ? "" : name_)
        .raw("icon", image_json(refresh_.empty() ? Image{} : icon_)).str("error", error).fields();
}

std::string Session::account_json(const std::string &error) const {
    std::lock_guard<std::mutex> lk(m_);
    return "{" + fields_locked(error) + "}";
}
std::string Session::client_id() const {
    std::lock_guard<std::mutex> lk(m_);
    return client_id_;
}
bool Session::signed_in() const {
    std::lock_guard<std::mutex> lk(m_);
    return !refresh_.empty();
}
std::string Session::name() const {
    std::lock_guard<std::mutex> lk(m_);
    return refresh_.empty() ? "" : name_;
}

void Session::emit(const std::string &fields) const {
    if (cfg_.on_account) cfg_.on_account(fields);
}

void Session::save_locked() const {
    const std::string path = cfg_.data_dir + "/account.json", tmp = path + ".tmp";
    const std::string text = JsonOut().str("client_id", client_id_).str("device_id", device_id_).str("refresh_token", refresh_)
                                 .str("name", name_).raw("icon", image_json(icon_)).object() + "\n";
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    bool ok = fd >= 0 && ::fchmod(fd, 0600) == 0;
    for (size_t off = 0; ok && off < text.size();) {
        const ssize_t n = ::write(fd, text.data() + off, text.size() - off);
        if (n <= 0) ok = false;
        else off += size_t(n);
    }
    if (ok) ok = ::fsync(fd) == 0;
    if (fd >= 0) ::close(fd);
    if (!ok || std::rename(tmp.c_str(), path.c_str()) != 0) {
        log_error("reddit: cannot write " + path);
        ::unlink(tmp.c_str());
    }
}

std::string Session::user_agent_locked() const {
    std::string ua = "bb10:com.zsavajji.phoenix:v" + cfg_.version;
    if (!refresh_.empty() && !name_.empty()) ua += " (by /u/" + name_ + ")";
    return ua;
}

std::string Session::authorize_url(const std::string &state) const {
    const std::string id = client_id();
    if (id.empty()) return "";
    return cfg_.www + "/api/v1/authorize.compact?" +
           form_encode({{"client_id", id}, {"response_type", "code"}, {"state", state}, {"redirect_uri", kRedirectUri},
                        {"duration", "permanent"}, {"scope", kScopes}});
}

Session::Grant Session::grant(Http &http, const std::string &client_id, const Params &form) const {
    HttpRequest req;
    req.method = "POST";
    req.url = cfg_.www + "/api/v1/access_token";
    req.body = form_encode(form);
    req.timeout_s = 20;
    const std::string basic = client_id + ":";
    {
        std::lock_guard<std::mutex> lk(m_);
        req.headers = {{"Authorization", "Basic " + base64_encode((const uint8_t *)basic.data(), basic.size())},
                       {"User-Agent", user_agent_locked()},
                       {"Content-Type", "application/x-www-form-urlencoded"},
                       {"Expect", ""}};
    }
    const HttpResponse r = http.send(req);
    Grant g;
    if (!r.error.empty() || r.status == 0 || r.status >= 500) {
        g.error = err("network", r.error.empty() ? "token: HTTP " + std::to_string(r.status) : r.error);
    } else if (r.status == 429) {
        const std::string reset = r.header("x-ratelimit-reset");
        g.error = err("rate_limited", reset.empty() ? "60" : seconds_text(std::atof(reset.c_str())));
    } else {
        JsonDoc doc;
        std::string e;
        JsonDoc::parse(r.body, doc, e);
        const Json root = doc.root();
        g.access = root["access_token"].string();
        g.refresh = root["refresh_token"].string();
        g.expires_in = root["expires_in"].num(3600);
        if (g.access.empty() || r.status != 200)
            g.error = err("refused", "Reddit refused the token (HTTP " + std::to_string(r.status) + ": " +
                                         (root["error"].is_string() ? root["error"].string() : reason(root, "no token")) + ")");
    }
    log_info(std::string("reddit: token (") + (form.empty() ? "" : form[0].second) + "): " +
             (g.error.ok() ? "ok" : g.error.code + ", " + g.error.message));
    return g;
}

void Session::revoke(Http &http, const std::string &client_id, const std::string &refresh) const {
    if (client_id.empty() || refresh.empty()) return;
    HttpRequest req;
    req.method = "POST";
    req.url = cfg_.www + "/api/v1/revoke_token";
    req.body = form_encode({{"token", refresh}, {"token_type_hint", "refresh_token"}});
    req.timeout_s = 10;
    const std::string basic = client_id + ":";
    req.headers = {{"Authorization", "Basic " + base64_encode((const uint8_t *)basic.data(), basic.size())},
                   {"User-Agent", "bb10:com.zsavajji.phoenix:v" + cfg_.version},
                   {"Content-Type", "application/x-www-form-urlencoded"},
                   {"Expect", ""}};
    const HttpResponse r = http.send(req);
    log_info("reddit: revoke: " + (r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error));
}

// A valid access token, fetched once for everyone who needs it at the same time (single flight).
Session::Token Session::token(Http &http) {
    std::unique_lock<std::mutex> lk(m_);
    for (;;) {
        const uint64_t seen = fetches_;
        while (fetching_) cv_.wait(lk);
        if (client_id_.empty()) return {"", "", err("no_client_id", "no API key is set")};
        if (!access_.empty() && now() < expires_) return {access_, refresh_, {}};
        if (fetches_ != seen && !fetch_error_.ok()) return {"", "", fetch_error_};  // the fetch we waited for failed

        fetching_ = true;
        const std::string id = client_id_, refresh = refresh_;
        const uint64_t gen = account_gen_;
        const Params form = refresh.empty()
            ? Params{{"grant_type", "https://oauth.reddit.com/grants/installed_client"}, {"device_id", device_id_}}
            : Params{{"grant_type", "refresh_token"}, {"refresh_token", refresh}};
        lk.unlock();
        const Grant g = grant(http, id, form);
        lk.lock();
        fetching_ = false;
        fetches_++;
        fetch_error_ = {};
        cv_.notify_all();
        if (gen != account_gen_) continue;  // the account changed meanwhile: that answer was for another one
        if (g.error.ok()) {
            access_ = g.access;
            expires_ = now() + std::max(g.expires_in - 60, g.expires_in / 2);
            return {access_, refresh_, {}};
        }
        fetch_error_ = g.error;
        if (g.error.code != "refused" || refresh.empty()) return {"", "", g.error};
        // The sign-in is gone: a guest from now on.
        log_warn("reddit: the refresh token was refused: signed out");
        refresh_.clear();
        access_.clear();
        account_gen_++;
        save_locked();
        fetch_error_.message = "Reddit no longer accepts the sign-in: sign in again.";
        const std::string event = fields_locked(fetch_error_.message);
        const Error e = fetch_error_;
        lk.unlock();
        emit(event);
        return {"", "", e};
    }
}

void Session::invalidate(const std::string &access) {
    std::lock_guard<std::mutex> lk(m_);
    if (access_ == access) access_.clear();
}

Error Session::wait_for_allowance() {
    double wait;
    {
        std::lock_guard<std::mutex> lk(m_);
        const double t = now();
        if (remaining_ >= 1 || t >= reset_at_) return {};
        wait = reset_at_ - t;
    }
    if (wait > 10) return err("rate_limited", seconds_text(wait));
    log_info("reddit: allowance spent, waiting " + seconds_text(wait) + " s");
    cfg_.sleep(wait);
    std::lock_guard<std::mutex> lk(m_);
    if (now() >= reset_at_) remaining_ = 1e9;  // a new window; the next answer says how much
    return {};
}

void Session::note_allowance(const HttpResponse &r) {
    const std::string rem = r.header("x-ratelimit-remaining"), reset = r.header("x-ratelimit-reset");
    if (rem.empty() || reset.empty()) return;
    std::lock_guard<std::mutex> lk(m_);
    remaining_ = std::atof(rem.c_str());
    reset_at_ = now() + std::atof(reset.c_str());
}

Answer Session::api(Http &http, const std::string &method, const std::string &path, const Params &params) {
    Answer a;
    const auto fail = [&](Error e) {
        if (e.code != "not_found") log_warn("reddit: " + method + " " + path + ": " + e.code + " " + e.message);
        a.error = std::move(e);
        return std::move(a);
    };
    for (int attempt = 0, limited = 0;;) {
        const Token t = token(http);
        if (!t.error.ok()) return fail(t.error);
        if (Error e = wait_for_allowance(); !e.ok()) return fail(e);

        HttpRequest req;
        req.method = method;
        req.url = cfg_.oauth + path + "?raw_json=1";
        if (method == "GET") {
            if (!params.empty()) req.url += "&" + form_encode(params);
        } else {
            req.body = form_encode(params);
        }
        {
            std::lock_guard<std::mutex> lk(m_);
            req.headers = {{"Authorization", "bearer " + t.access}, {"User-Agent", user_agent_locked()}};
        }
        if (method != "GET") {
            req.headers.emplace_back("Content-Type", "application/x-www-form-urlencoded");
            req.headers.emplace_back("Expect", "");
        }
        const HttpResponse r = http.send(req);
        note_allowance(r);
        log_debug("reddit: " + method + " " + path + ": " + (r.error.empty() ? std::to_string(r.status) : r.error));

        if (!r.error.empty() || r.status == 0) return fail(err("network", r.error.empty() ? "no answer" : r.error));
        if (r.status == 401) {
            if (attempt++ == 0) {  // expired or revoked: a new token (refreshed, or a new guest one) once
                invalidate(t.access);
                continue;
            }
            std::string event;
            {
                std::lock_guard<std::mutex> lk(m_);
                if (!t.refresh.empty() && refresh_ == t.refresh) {
                    refresh_.clear();
                    access_.clear();
                    account_gen_++;
                    save_locked();
                    event = fields_locked("Reddit no longer accepts the sign-in: sign in again.");
                }
            }
            if (!event.empty()) emit(event);
            return fail(err("refused", "Reddit refused the token twice"));
        }
        if (r.status == 429) {
            const std::string h = r.header("x-ratelimit-reset");
            const double wait = h.empty() ? 60 : std::atof(h.c_str());
            if (limited++ == 0 && wait <= 10) {
                cfg_.sleep(wait);
                continue;
            }
            return fail(err("rate_limited", seconds_text(wait)));
        }

        JsonDoc doc;
        std::string perr;
        const bool parsed = JsonDoc::parse(r.body.empty() ? "{}" : r.body, doc, perr);
        const Json root = doc.root();
        long status = r.status;
        if (status == 200 && root["error"].is_number()) status = long(root["error"].i64());  // {"error":403,...}
        if (status >= 500) return fail(err("network", "HTTP " + std::to_string(status)));
        if (status == 403) return fail(err("forbidden", reason(root, "forbidden")));
        if (status == 404) return fail(err("not_found", reason(root, "not found")));
        if (status < 200 || status >= 300) {  // 400, 409, 413...: Reddit's words when it has some
            std::string e = reddit_errors(root);
            if (e.empty() && root["reason"].is_string() && root["explanation"].is_string())
                e = root["reason"].string() + ": " + root["explanation"].string();
            if (e.empty()) e = reason(root, "HTTP " + std::to_string(status));
            return fail(err("reddit", e));
        }
        if (!parsed) return fail(err("network", "Reddit's answer is not JSON"));
        if (const std::string e = reddit_errors(root); !e.empty()) return fail(err("reddit", e));
        a.doc = std::move(doc);
        a.body = r.body;
        return a;
    }
}

Error Session::set_client_id(Http &http, const std::string &id) {
    std::string old_id, old_refresh, event;
    if (id.empty()) {
        {
            std::lock_guard<std::mutex> lk(m_);
            if (client_id_.empty()) return {};
            old_id = client_id_;
            old_refresh = refresh_;
            client_id_.clear();
            refresh_.clear();
            name_.clear();
            icon_ = {};
            access_.clear();
            account_gen_++;
            save_locked();
            event = fields_locked("");
        }
        log_info("reddit: the API key was removed");
        emit(event);
        revoke(http, old_id, old_refresh);
        return {};
    }
    std::string device;
    {
        std::lock_guard<std::mutex> lk(m_);
        if (id == client_id_) return {};
        device = device_id_;
    }
    const Grant g = grant(http, id, {{"grant_type", "https://oauth.reddit.com/grants/installed_client"}, {"device_id", device}});
    if (!g.error.ok()) {
        Error e = g.error;
        if (e.code == "refused") e.message = "Reddit does not know this API key (" + e.message + ")";
        return e;
    }
    {
        std::lock_guard<std::mutex> lk(m_);
        old_id = client_id_;
        old_refresh = refresh_;
        client_id_ = id;
        refresh_.clear();
        name_.clear();
        icon_ = {};
        access_ = g.access;
        expires_ = now() + std::max(g.expires_in - 60, g.expires_in / 2);
        account_gen_++;
        save_locked();
        event = fields_locked("");
    }
    log_info("reddit: a new API key is set");
    emit(event);
    revoke(http, old_id, old_refresh);
    return {};
}

void Session::sign_out(Http &http) {
    std::string id, refresh, event;
    {
        std::lock_guard<std::mutex> lk(m_);
        if (refresh_.empty()) return;
        id = client_id_;
        refresh = refresh_;
        refresh_.clear();
        name_.clear();
        icon_ = {};
        access_.clear();
        account_gen_++;
        save_locked();
        event = fields_locked("");
    }
    log_info("reddit: signed out");
    emit(event);
    revoke(http, id, refresh);
}

Error Session::sign_in(Http &http, const std::string &code) {
    const std::string id = client_id();
    const auto failed = [&](Error e) {
        log_warn("reddit: sign-in failed: " + e.code + " " + e.message);
        std::string fields;
        {
            std::lock_guard<std::mutex> lk(m_);
            fields = fields_locked(e.message);
        }
        emit(fields);
        return e;
    };
    if (id.empty()) return failed(err("no_client_id", "Set an API key first."));
    Grant g = grant(http, id, {{"grant_type", "authorization_code"}, {"code", code}, {"redirect_uri", kRedirectUri}});
    if (!g.error.ok()) {
        if (g.error.code == "refused") g.error.message = "Reddit refused the sign-in code. Press Sign in again. (" + g.error.message + ")";
        return failed(g.error);
    }
    if (g.refresh.empty()) return failed(err("refused", "Reddit gave no lasting sign-in (no refresh token)."));

    HttpRequest req;
    req.url = cfg_.oauth + "/api/v1/me?raw_json=1";
    req.timeout_s = 20;
    req.headers = {{"Authorization", "bearer " + g.access}, {"User-Agent", "bb10:com.zsavajji.phoenix:v" + cfg_.version}};
    const HttpResponse r = http.send(req);
    JsonDoc doc;
    std::string e;
    if (!r.ok() || !JsonDoc::parse(r.body, doc, e) || doc.root()["name"].str().empty())
        return failed(err(r.error.empty() && r.status < 500 ? "refused" : "network",
                          "Signed in, but Reddit did not say who you are (" + (r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error) + ")."));
    const Json me = doc.root();
    std::string event, old_refresh;
    {
        std::lock_guard<std::mutex> lk(m_);
        if (client_id_ != id) return failed(err("refused", "The API key changed during the sign-in."));
        old_refresh = refresh_;
        refresh_ = g.refresh;
        access_ = g.access;
        expires_ = now() + std::max(g.expires_in - 60, g.expires_in / 2);
        name_ = me["name"].string();
        icon_ = {unescape_amp(me["icon_img"].str()), 0, 0};
        account_gen_++;
        save_locked();
        event = fields_locked("");
    }
    log_info("reddit: signed in as " + me["name"].string());
    emit(event);
    if (old_refresh != g.refresh) revoke(http, id, old_refresh);
    return {};
}

}  // namespace phx::reddit
