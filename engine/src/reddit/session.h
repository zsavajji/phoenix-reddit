// The account and every request to Reddit. One Session per engine, shared by the workers and the
// setup page's thread: everything here is thread-safe. The account (key, device id, refresh
// token, name, icon) lives in <data_dir>/account.json (0600); the access token only in memory.
// Tokens and the key are never logged.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

#include "net/http.h"
#include "reddit/things.h"
#include "reddit/url.h"
#include "util/json.h"

namespace phx::reddit {

constexpr const char *kRedirectUri = "http://127.0.0.1:8970/cb";

struct Error {
    std::string code, message;  // code "" when there is none
    bool ok() const { return code.empty(); }
};

struct Answer {
    JsonDoc doc;       // the parsed body when ok()
    std::string body;  // the body as it came (for the live test's samples)
    Error error;
    bool ok() const { return error.ok(); }
    Json root() const { return doc.root(); }
};

struct Config {
    std::string data_dir;
    std::string version = "0";
    std::string www = "https://www.reddit.com", oauth = "https://oauth.reddit.com";
    std::function<void(const std::string &fields)> on_account;  // the `account` event's fields; any thread
    std::function<double()> now;        // seconds on a steady clock (default: steady_clock)
    std::function<void(double)> sleep;  // seconds (default: this_thread::sleep_for)
};

class Session {
public:
    explicit Session(Config cfg);

    // The `account` result: {"state":…,"client_id":…,"name":…,"icon":Image,"error":…}
    std::string account_json(const std::string &error = "") const;
    std::string client_id() const;
    bool signed_in() const;
    std::string name() const;  // the signed-in account's name, else ""

    // "" forgets the key and signs out. A new key is tried for a guest token first: on failure the
    // old one stays. Emits the account event when something changed.
    Error set_client_id(Http &http, const std::string &id);
    void sign_out(Http &http);  // revokes at Reddit (best effort), then a guest
    std::string authorize_url(const std::string &state) const;  // "" without a key
    // The code Reddit's redirect carried: tokens, then /api/v1/me for the name. Emits the account
    // event either way (with `error` when it failed).
    Error sign_in(Http &http, const std::string &code);

    // One request to the oauth host: bearer token, User-Agent, raw_json=1, the rate limit, and the
    // error policy (401 -> a new token once; 403 forbidden; 404 not_found; 429 / an empty
    // allowance -> wait up to 10 s or rate_limited; 5xx and transport -> network; Reddit's own
    // errors -> reddit). GET sends `params` in the query, POST in the form body.
    Answer api(Http &http, const std::string &method, const std::string &path, const Params &params = {});

private:
    struct Token {
        std::string access, refresh;  // refresh: what the account had when the token was taken
        Error error;
    };
    struct Grant {
        std::string access, refresh;
        double expires_in = 0;
        Error error;
    };
    Token token(Http &http);
    void invalidate(const std::string &access);
    Grant grant(Http &http, const std::string &client_id, const Params &form) const;
    void revoke(Http &http, const std::string &client_id, const std::string &refresh) const;
    Error wait_for_allowance();
    void note_allowance(const HttpResponse &r);
    std::string user_agent_locked() const;
    std::string fields_locked(const std::string &error) const;
    void save_locked() const;
    void emit(const std::string &fields) const;
    double now() const;

    Config cfg_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::string client_id_, device_id_, refresh_, name_;
    Image icon_;
    std::string access_;
    double expires_ = 0;
    bool fetching_ = false;
    uint64_t fetches_ = 0, account_gen_ = 0;  // finished token fetches; account changes
    Error fetch_error_;                       // of the last fetch
    double remaining_ = 1e9, reset_at_ = 0;   // the rate limit, from the last answer's headers
};

std::string random_string(size_t n);  // [a-z0-9], from /dev/urandom

}  // namespace phx::reddit
