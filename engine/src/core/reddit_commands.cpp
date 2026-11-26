#include "core/reddit_commands.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "reddit/session.h"
#include "reddit/things.h"
#include "reddit/url.h"
#include "setup/server.h"
#include "util/json.h"
#include "util/log.h"

#ifndef PHX_VERSION
#define PHX_VERSION "0"
#endif

namespace phx {
namespace {

using reddit::Params;

std::string env_or(const char *name, const char *dflt) {
    const char *v = std::getenv(name);
    return v && *v ? v : dflt;
}

// The module's state. Members go in reverse order: the setup page (whose hooks use the session
// and hook_http) stops first.
struct Reddit {
    Reddit(Dispatcher &dispatcher, const std::string &data)
        : d(dispatcher), session([&] {
              reddit::Config c = reddit_config(data);
              c.on_account = [this](const std::string &fields) { emit(fields); };
              return c;
          }()) {}
    void emit(const std::string &fields) { d.emit("account", fields); }
    Dispatcher &d;
    reddit::Session session;
    std::mutex m;  // guards the three below
    std::string answer;  // signin_start's, while the page runs
    std::unique_ptr<Http> hook_http;  // the page's thread's own
    std::unique_ptr<setup::Server> server;
};

Reply ok(std::string result) {
    Reply r;
    r.result = std::move(result);
    return r;
}
Reply bad(const std::string &message) { return Reply::error("bad_request", message); }
Reply fail(const reddit::Error &e) { return Reply::error(e.code, e.message); }

bool chars_ok(std::string_view s, size_t max, const char *extra, bool lower_only = false) {
    if (s.empty() || s.size() > max) return false;
    for (const char c : s) {
        const bool alnum = lower_only ? (std::islower((unsigned char)c) || std::isdigit((unsigned char)c)) : std::isalnum((unsigned char)c);
        if (!alnum && std::string_view(extra).find(c) == std::string_view::npos) return false;
    }
    return true;
}
bool is_id(std::string_view s) { return chars_ok(s, 16, "", true); }  // Reddit's base 36
bool is_sub(std::string_view s) { return chars_ok(s, 64, "_"); }
bool is_user(std::string_view s) { return chars_ok(s, 64, "_-"); }
// A fullname of one of the kinds in `kinds` ("13": t1_ or t3_).
bool is_fullname(std::string_view s, std::string_view kinds) {
    return s.size() > 3 && s[0] == 't' && kinds.find(s[1]) != std::string_view::npos && s[2] == '_' && is_id(s.substr(3));
}

// Optional fields: false when present with the wrong type.
bool opt_str(Json req, const char *key, std::string &out) {
    if (req[key].is_null()) return true;
    if (!req[key].is_string()) return false;
    out = req[key].string();
    return true;
}
bool opt_bool(Json req, const char *key, bool &out) {
    if (req[key].is_null()) return true;
    if (!req[key].is_bool()) return false;
    out = req[key].boolean();
    return true;
}

const char *const kSorts[] = {"confidence", "top", "new", "controversial", "old", "qa"};
bool sort_ok(const std::string &s) {
    for (const char *k : kSorts)
        if (s == k) return true;
    return false;
}

// Listing paths that only an account can read.
bool needs_account(const std::string &path) {
    std::string p;
    for (const char c : path) p += char(std::tolower((unsigned char)c));
    if (p.rfind("/message/", 0) == 0 || p.rfind("/subreddits/mine", 0) == 0 || p.rfind("/api/v1/me", 0) == 0) return true;
    std::vector<std::string> seg;  // /user/<name>/saved...
    for (size_t i = 1; i <= p.size(); i = p.find('/', i) + 1) {
        seg.push_back(p.substr(i, p.find('/', i) - i));
        if (p.find('/', i) == std::string::npos) break;
    }
    if (seg.size() < 3 || (seg[0] != "user" && seg[0] != "u")) return false;
    return seg[2] == "saved" || seg[2] == "upvoted" || seg[2] == "downvoted" || seg[2] == "hidden";
}

std::string strip_braces(const std::string &obj) { return obj.size() >= 2 ? obj.substr(1, obj.size() - 2) : ""; }

}  // namespace

reddit::Config reddit_config(const std::string &data_dir) {
    reddit::Config c;
    c.data_dir = data_dir;
    c.version = PHX_VERSION;
    c.www = env_or("PHX_REDDIT_WWW", "https://www.reddit.com");     // tests point these at
    c.oauth = env_or("PHX_REDDIT_OAUTH", "https://oauth.reddit.com");  // a loopback server
    return c;
}

std::shared_ptr<void> register_reddit_commands(Dispatcher &d, const std::string &data_dir) {
    auto owner = std::make_shared<Reddit>(d, data_dir);
    Reddit *rp = owner.get();
    reddit::Session &s = rp->session;

    // The checks every command that asks Reddit makes, after its own fields are checked.
    const auto need = [rp](bool account) -> std::string {
        if (rp->session.client_id().empty()) return "no_client_id";
        if (account && !rp->session.signed_in()) return "signed_out";
        return "";
    };
    const auto refuse = [](const std::string &code) {
        return Reply::error(code, code == "no_client_id" ? "no API key is set" : "this needs a signed-in account");
    };

    // ---- the account ----

    d.on("account", [&s](Json req, Http &http) {
        const bool has_id = !req["client_id"].is_null(), has_out = !req["sign_out"].is_null();
        if (has_id && has_out) return bad("one of client_id, sign_out");
        if (has_id) {
            if (!req["client_id"].is_string()) return bad("client_id must be a string");
            std::string id = req["client_id"].string();
            while (!id.empty() && std::isspace((unsigned char)id.back())) id.pop_back();
            id.erase(0, std::min(id.size(), id.find_first_not_of(" \t\r\n")));
            if (!id.empty() && !chars_ok(id, 64, "_-")) return bad("client_id has characters an API key does not have");
            if (const reddit::Error e = s.set_client_id(http, id); !e.ok()) return fail(e);
        }
        if (has_out) {
            if (!req["sign_out"].is_bool()) return bad("sign_out must be a boolean");
            if (req["sign_out"].boolean()) s.sign_out(http);
        }
        return ok(s.account_json());
    });

    d.on("signin_start", [rp](Json, Http &) {
        std::lock_guard<std::mutex> lk(rp->m);
        if (rp->server && rp->server->running()) return ok(rp->answer);
        rp->server.reset();  // before the Http its hooks use
        const std::string state = reddit::random_string(24);
        auto http = std::make_unique<Http>();
        Http *hh = http.get();
        setup::Hooks h;
        h.client_id = [rp] { return rp->session.client_id(); };
        h.set_client_id = [rp, hh](const std::string &id) -> std::string {
            if (!id.empty() && !chars_ok(id, 64, "_-")) return "That is not an API key: it has characters a key does not have.";
            const reddit::Error e = rp->session.set_client_id(*hh, id);
            return e.ok() ? "" : e.message;
        };
        h.authorize_url = [rp, state] { return rp->session.authorize_url(state); };
        h.finish = [rp, hh, state](const std::string &st, const std::string &code) -> std::string {
            if (st != state) {
                const std::string m = "This sign-in was started from another page. Press Sign in with Reddit again.";
                rp->emit(strip_braces(rp->session.account_json(m)));
                return m;
            }
            const reddit::Error e = rp->session.sign_in(*hh, code);
            return e.ok() ? "" : e.message;
        };
        h.signed_in_as = [rp] { return rp->session.name(); };
        auto server = std::make_unique<setup::Server>(std::move(h));
        std::string err;
        const int port = std::atoi(env_or("PHX_SETUP_PORT", "8970").c_str());
        if (!server->start(port, err)) return Reply::error("network", "the setup page cannot open its port: " + err);
        const std::string p = std::to_string(server->port()), lan = setup::lan_address();
        rp->hook_http = std::move(http);
        rp->server = std::move(server);
        rp->answer = JsonOut().str("url", lan.empty() ? "" : "http://" + lan + ":" + p + "/").str("local_url", "http://127.0.0.1:" + p + "/")
                         .str("redirect_uri", reddit::kRedirectUri).object();
        log_info("reddit: the setup page is open on port " + p);
        return ok(rp->answer);
    });

    d.on("signin_stop", [rp](Json, Http &) {
        std::lock_guard<std::mutex> lk(rp->m);
        if (rp->server) {
            rp->server->stop();  // waits for a hook that is running
            rp->server.reset();
            rp->hook_http.reset();
            log_info("reddit: the setup page is closed");
        }
        return ok("{}");
    });

    d.on("me", [&s, need, refuse](Json, Http &http) {
        if (const std::string c = need(true); !c.empty()) return refuse(c);
        const reddit::Answer a = s.api(http, "GET", "/api/v1/me");
        if (!a.ok()) return fail(a.error);
        return ok(JsonOut().raw("user", reddit::user_json(a.root())).num("inbox_count", a.root()["inbox_count"].i64()).object());
    });

    // ---- reading ----

    d.on("listing", [&s, need, refuse](Json req, Http &http) {
        std::string path, after;
        if (!req["path"].is_string() || !reddit::listing_path_ok(req["path"].str()))
            return bad("path must be a Reddit listing path: /..., without ? # % .. or spaces");
        path = req["path"].string();
        if (!opt_str(req, "after", after)) return bad("after must be a string");
        if (!req["limit"].is_null() && !req["limit"].is_number()) return bad("limit must be a number");
        const int64_t limit = std::clamp<int64_t>(req["limit"].i64(25), 1, 100);
        const Json params = req["params"];
        if (!params.is_null() && !params.is_object()) return bad("params must be an object of strings");
        Params q;
        for (auto [k, v] : params.members()) {
            if (!v.is_string()) return bad("params must be an object of strings");
            if (k == "raw_json" || k == "limit" || k == "after") continue;  // the engine's
            q.emplace_back(std::string(k), v.string());
        }
        q.emplace_back("limit", std::to_string(limit));
        if (!after.empty()) q.emplace_back("after", after);
        if (const std::string c = need(needs_account(path)); !c.empty()) return refuse(c);

        const reddit::Answer a = s.api(http, "GET", path, q);
        if (!a.ok()) return fail(a.error);
        const Json root = a.root();
        const bool inbox = path.rfind("/message/", 0) == 0;
        const std::string me = s.name();
        std::vector<std::string> items;
        std::string next;
        const auto take = [&](Json listing) {
            for (Json c : listing["data"]["children"].items())
                if (std::string t = reddit::thing_json(c, me, inbox); !t.empty()) items.push_back(std::move(t));
            if (next.empty()) next = listing["data"]["after"].string();
        };
        if (root.is_array()) {  // a search of several types answers one listing each
            for (Json l : root.items()) take(l);
        } else {
            take(root);
        }
        return ok(JsonOut().raw("items", json_array(items)).str("after", next).object());
    });

    d.on("post", [&s, need, refuse](Json req, Http &http) {
        std::string id, sort = "confidence", comment;
        if (!req["id"].is_string() || !is_id(req["id"].str())) return bad("id must be a post's id (base 36)");
        id = req["id"].string();
        if (!opt_str(req, "sort", sort) || !sort_ok(sort)) return bad("sort must be confidence, top, new, controversial, old or qa");
        if (!opt_str(req, "comment", comment) || (!comment.empty() && !is_id(comment))) return bad("comment must be a comment's id");
        if (!req["context"].is_null() && (!req["context"].is_number() || req["context"].i64(-1) < 0 || req["context"].i64(-1) > 8))
            return bad("context must be 0 to 8");
        if (const std::string c = need(false); !c.empty()) return refuse(c);

        Params q = {{"sort", sort}, {"limit", "200"}, {"threaded", "true"}};
        if (!comment.empty()) {
            q.emplace_back("comment", comment);
            q.emplace_back("context", std::to_string(req["context"].i64(0)));
        }
        const reddit::Answer a = s.api(http, "GET", "/comments/" + id, q);
        if (!a.ok()) return fail(a.error);
        const Json post = a.root()[size_t(0)]["data"]["children"][size_t(0)]["data"];
        if (!post.is_object()) return Reply::error("not_found", "no such post");
        const std::string me = s.name();
        std::vector<std::string> rows;
        reddit::flatten_comments(a.root()[1]["data"]["children"], 0, me, rows);
        return ok(JsonOut().raw("post", reddit::post_json(post, me, true)).raw("comments", json_array(rows)).object());
    });

    d.on("more", [&s, need, refuse](Json req, Http &http) {
        std::string sort = "confidence";
        if (!req["link"].is_string() || !is_fullname(req["link"].str(), "3")) return bad("link must be a post's fullname (t3_...)");
        const Json kids = req["children"];
        if (!kids.is_array() || kids.size() == 0 || kids.size() > 100) return bad("children must be 1 to 100 ids");
        std::string list;
        for (Json k : kids.items()) {
            if (!k.is_string() || !is_id(k.str())) return bad("children must be comment ids");
            list += (list.empty() ? "" : ",") + k.string();
        }
        if (!opt_str(req, "sort", sort) || !sort_ok(sort)) return bad("sort must be confidence, top, new, controversial, old or qa");
        if (const std::string c = need(false); !c.empty()) return refuse(c);
        const reddit::Answer a = s.api(http, "GET", "/api/morechildren",
                                       {{"api_type", "json"}, {"link_id", req["link"].string()}, {"children", list}, {"sort", sort},
                                        {"limit_children", "false"}});
        if (!a.ok()) return fail(a.error);
        return ok("{\"comments\":" + json_array(reddit::order_more(a.root()["json"]["data"]["things"], s.name())) + "}");
    });

    d.on("sub_about", [&s, need, refuse](Json req, Http &http) {
        if (!req["name"].is_string() || !is_sub(req["name"].str())) return bad("name must be a subreddit's name");
        if (const std::string c = need(false); !c.empty()) return refuse(c);
        const reddit::Answer a = s.api(http, "GET", "/r/" + req["name"].string() + "/about");
        if (!a.ok()) return fail(a.error);
        if (a.root()["kind"].str() != "t5") return Reply::error("not_found", "no such subreddit");  // Reddit answers a search
        return ok("{\"sub\":" + reddit::sub_json(a.root()["data"], true) + "}");
    });

    d.on("user_about", [&s, need, refuse](Json req, Http &http) {
        if (!req["name"].is_string() || !is_user(req["name"].str())) return bad("name must be a user's name");
        if (const std::string c = need(false); !c.empty()) return refuse(c);
        const reddit::Answer a = s.api(http, "GET", "/user/" + req["name"].string() + "/about");
        if (!a.ok()) return fail(a.error);
        if (a.root()["kind"].str() != "t2") return Reply::error("not_found", "no such user");
        return ok("{\"user\":" + reddit::user_json(a.root()["data"]) + "}");
    });

    d.on("route", [](Json req, Http &) {
        if (!req["url"].is_string()) return bad("url must be a string");
        return ok(reddit::route(req["url"].str()));
    });

    // ---- writing: each needs an account ----

    // A POST that answers nothing worth keeping: {} on success.
    const auto write = [&s, need, refuse](Http &http, const std::string &path, const Params &form) {
        if (const std::string c = need(true); !c.empty()) return refuse(c);
        const reddit::Answer a = s.api(http, "POST", path, form);
        return a.ok() ? ok("{}") : fail(a.error);
    };

    d.on("vote", [write](Json req, Http &http) {
        if (!req["name"].is_string() || !is_fullname(req["name"].str(), "13")) return bad("name must be a post's or a comment's fullname");
        const int64_t dir = req["dir"].i64(9);
        if (!req["dir"].is_number() || dir < -1 || dir > 1) return bad("dir must be 1, 0 or -1");
        return write(http, "/api/vote", {{"id", req["name"].string()}, {"dir", std::to_string(dir)}});
    });

    d.on("save", [write](Json req, Http &http) {
        if (!req["name"].is_string() || !is_fullname(req["name"].str(), "13")) return bad("name must be a post's or a comment's fullname");
        if (!req["on"].is_bool()) return bad("on must be a boolean");
        return write(http, req["on"].boolean() ? "/api/save" : "/api/unsave", {{"id", req["name"].string()}});
    });

    d.on("hide", [write](Json req, Http &http) {
        if (!req["name"].is_string() || !is_fullname(req["name"].str(), "3")) return bad("name must be a post's fullname");
        if (!req["on"].is_bool()) return bad("on must be a boolean");
        return write(http, req["on"].boolean() ? "/api/hide" : "/api/unhide", {{"id", req["name"].string()}});
    });

    d.on("subscribe", [write](Json req, Http &http) {
        if (!req["sub"].is_string() || !is_sub(req["sub"].str())) return bad("sub must be a subreddit's name");
        if (!req["on"].is_bool()) return bad("on must be a boolean");
        if (req["on"].boolean())
            return write(http, "/api/subscribe", {{"action", "sub"}, {"sr_name", req["sub"].string()}, {"skip_initial_defaults", "true"}});
        return write(http, "/api/subscribe", {{"action", "unsub"}, {"sr_name", req["sub"].string()}});
    });

    // comment and edit answer the thing as Reddit now has it: json.data.things[0].
    d.on("comment", [&s, need, refuse](Json req, Http &http) {
        if (!req["parent"].is_string() || !is_fullname(req["parent"].str(), "134")) return bad("parent must be a post's, a comment's or a message's fullname");
        if (!req["text"].is_string() || req["text"].str().empty()) return bad("text must be a non-empty string");
        if (const std::string c = need(true); !c.empty()) return refuse(c);
        const reddit::Answer a = s.api(http, "POST", "/api/comment",
                                       {{"api_type", "json"}, {"thing_id", req["parent"].string()}, {"text", req["text"].string()}});
        if (!a.ok()) return fail(a.error);
        const Json t = a.root()["json"]["data"]["things"][size_t(0)];
        if (t["kind"].str() == "t1") return ok("{\"comment\":" + reddit::comment_json(t["data"], 0, s.name()) + "}");
        if (t["kind"].str() == "t4") return ok("{\"msg\":" + reddit::msg_json(t) + "}");
        return Reply::error("reddit", "Reddit did not send the new reply back");
    });

    d.on("edit", [&s, need, refuse](Json req, Http &http) {
        if (!req["name"].is_string() || !is_fullname(req["name"].str(), "13")) return bad("name must be a comment's or a post's fullname");
        if (!req["text"].is_string() || req["text"].str().empty()) return bad("text must be a non-empty string");
        if (const std::string c = need(true); !c.empty()) return refuse(c);
        const reddit::Answer a = s.api(http, "POST", "/api/editusertext",
                                       {{"api_type", "json"}, {"thing_id", req["name"].string()}, {"text", req["text"].string()}});
        if (!a.ok()) return fail(a.error);
        const Json t = a.root()["json"]["data"]["things"][size_t(0)];
        if (t["kind"].str() == "t1") return ok("{\"comment\":" + reddit::comment_json(t["data"], 0, s.name()) + "}");
        if (t["kind"].str() == "t3") return ok("{\"post\":" + reddit::post_json(t["data"], s.name(), true) + "}");
        return Reply::error("reddit", "Reddit did not send the edited text back");
    });

    d.on("delete", [write](Json req, Http &http) {
        if (!req["name"].is_string() || !is_fullname(req["name"].str(), "13")) return bad("name must be a post's or a comment's fullname");
        return write(http, "/api/del", {{"id", req["name"].string()}});
    });

    d.on("submit", [&s, need, refuse](Json req, Http &http) {
        std::string text, url;
        bool nsfw = false, spoiler = false;
        if (!req["sub"].is_string() || !is_sub(req["sub"].str())) return bad("sub must be a subreddit's name");
        const std::string kind = req["kind"].string();
        if (kind != "self" && kind != "link") return bad("kind must be self or link");
        if (!req["title"].is_string() || req["title"].str().empty()) return bad("title must be a non-empty string");
        if (!opt_str(req, "text", text) || !opt_str(req, "url", url)) return bad("text and url must be strings");
        if (kind == "link" && url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) return bad("a link needs an http(s) url");
        if (!opt_bool(req, "nsfw", nsfw) || !opt_bool(req, "spoiler", spoiler)) return bad("nsfw and spoiler must be booleans");
        if (const std::string c = need(true); !c.empty()) return refuse(c);
        Params f = {{"api_type", "json"}, {"sr", req["sub"].string()}, {"kind", kind}, {"title", req["title"].string()}};
        f.emplace_back(kind == "self" ? "text" : "url", kind == "self" ? text : url);
        f.insert(f.end(), {{"nsfw", nsfw ? "true" : "false"}, {"spoiler", spoiler ? "true" : "false"}, {"resubmit", "true"}, {"sendreplies", "true"}});
        const reddit::Answer a = s.api(http, "POST", "/api/submit", f);
        if (!a.ok()) return fail(a.error);
        const Json data = a.root()["json"]["data"];
        std::string id = data["id"].string(), name = data["name"].string(), link = data["url"].string();
        if (id.empty()) return Reply::error("reddit", "Reddit did not say where the post went");
        if (name.empty()) name = "t3_" + id;
        if (const size_t p = link.find("://"); p != std::string::npos) link.erase(0, std::min(link.size(), link.find('/', p + 3)));
        return ok(JsonOut().str("id", id).str("name", name).str("permalink", link).object());
    });

    d.on("compose", [write](Json req, Http &http) {
        if (!req["to"].is_string() || !is_user(req["to"].str())) return bad("to must be a user's name");
        if (!req["subject"].is_string() || req["subject"].str().empty()) return bad("subject must be a non-empty string");
        if (!req["text"].is_string() || req["text"].str().empty()) return bad("text must be a non-empty string");
        return write(http, "/api/compose",
                     {{"api_type", "json"}, {"to", req["to"].string()}, {"subject", req["subject"].string()}, {"text", req["text"].string()}});
    });

    d.on("read", [write](Json req, Http &http) {
        bool all = false, on = true;
        if (!opt_bool(req, "all", all) || !opt_bool(req, "on", on)) return bad("all and on must be booleans");
        const Json names = req["names"];
        if (all) {
            if (!names.is_null()) return bad("names or all, not both");
            if (!on) return bad("all marks everything as read; it cannot mark everything unread");
            return write(http, "/api/read_all_messages", {});
        }
        if (!names.is_array() || names.size() == 0 || names.size() > 100) return bad("names must be 1 to 100 fullnames");
        std::string ids;
        for (Json n : names.items()) {
            if (!n.is_string() || !is_fullname(n.str(), "14")) return bad("names must be messages' fullnames (t4_, t1_)");
            ids += (ids.empty() ? "" : ",") + n.string();
        }
        return write(http, on ? "/api/read_message" : "/api/unread_message", {{"id", ids}});
    });

    return owner;
}

}  // namespace phx
