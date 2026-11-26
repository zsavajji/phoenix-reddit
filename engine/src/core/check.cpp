#include "core/check.h"

#ifdef __QNX__
#include <bps/bps.h>
#include <bps/navigator.h>
#include <bps/notification.h>
#endif

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <string_view>
#include <vector>

#include "core/reddit_commands.h"
#include "net/http.h"
#include "util/log.h"

namespace phx {
namespace {

// The first line with something on it, at most `max` bytes, cut between two characters.
std::string first_line(std::string_view text, size_t max) {
    const size_t from = text.find_first_not_of(" \t\r\n");
    if (from == std::string_view::npos) return "";
    text.remove_prefix(from);
    text = text.substr(0, text.find_first_of("\r\n"));
    if (text.size() > max) {
        size_t n = max;
        while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) n--;  // a UTF-8 continuation byte
        text = text.substr(0, n);
    }
    return std::string(text);
}

// A subreddit's message has no author.
std::string sender(Json d) {
    if (!d["author"].str().empty()) return "u/" + d["author"].string();
    if (!d["subreddit"].str().empty()) return "r/" + d["subreddit"].string();
    return d["subject"].string();
}

void write_since(const std::string &path, int64_t since) {
    std::ofstream out(path, std::ios::trunc);
    out << since << '\n';
    if (!out.flush()) log_error("check: cannot write " + path);
}

#ifdef __QNX__
// The navigator kills a headless process that has not reached it within 6 s.
struct Navigator {
    Navigator() {
        if (bps_initialize() != BPS_SUCCESS || navigator_request_events(0) != BPS_SUCCESS)
            log_warn(std::string("check: cannot reach the navigator: ") + std::strerror(errno));
    }
    ~Navigator() { bps_shutdown(); }
};
#endif

// One notification, which replaces the one before; a tap on it opens the app on the inbox.
bool post(const std::string &line) {
#ifdef __QNX__
    notification_message_t *msg = nullptr;
    if (notification_message_create(&msg) != BPS_SUCCESS) {
        log_error(std::string("check: no notification: ") + std::strerror(errno));
        return false;
    }
    static const char payload[] = "inbox";
    bool ok = notification_message_set_item_id(msg, "phoenix_unread") == BPS_SUCCESS &&
              notification_message_set_title(msg, "Phoenix") == BPS_SUCCESS &&
              notification_message_set_subtitle(msg, line.c_str()) == BPS_SUCCESS &&
              notification_message_set_invocation_target(msg, "com.zsavajji.phoenix") == BPS_SUCCESS &&
              notification_message_set_invocation_action(msg, "bb.action.OPEN") == BPS_SUCCESS &&
              notification_message_set_invocation_type(msg, "application/vnd.zsavajji.phoenix.inbox") == BPS_SUCCESS &&
              notification_message_set_invocation_payload(msg, payload, sizeof payload - 1) == BPS_SUCCESS;
    if (ok) {
        notification_delete(msg);  // nothing to delete the first time
        ok = notification_notify(msg) == BPS_SUCCESS;
    }
    if (!ok) log_error(std::string("check: the notification was not posted: ") + std::strerror(errno));
    else log_info("check: notification posted");
    notification_message_destroy(&msg);
    return ok;
#else
    log_info("check: would notify: " + line);
    return true;
#endif
}

}  // namespace

NewMessages new_since(Json listing_root, int64_t since) {
    NewMessages r;
    r.newest = since;
    std::vector<std::string> who;  // distinct, in the listing's order (newest first), at most 3
    std::string body;
    for (Json child : listing_root["data"]["children"].items()) {
        const Json d = child["data"];
        const int64_t created = d["created_utc"].i64();
        if (created <= since) continue;
        r.newest = std::max(r.newest, created);
        if (r.count++ == 0) body = first_line(d["body"].str(), 100);
        const std::string from = sender(d);
        if (who.size() < 3 && std::find(who.begin(), who.end(), from) == who.end()) who.push_back(from);
    }
    if (r.count == 1) {
        r.line = who[0] + ": " + body;
    } else if (r.count > 1) {
        r.line = std::to_string(r.count) + " · " + who[0];
        for (size_t i = 1; i < who.size(); i++) r.line += ", " + who[i];
    }
    return r;
}

int run_check(const std::string &data_dir) {
#ifdef __QNX__
    const Navigator navigator;  // first: before any network or file work
#endif
    reddit::Session session(reddit_config(data_dir));
    if (session.client_id().empty() || !session.signed_in()) {
        log_info("check: no API key or not signed in");
        return 0;
    }
    const std::string path = data_dir + "/check-since";
    int64_t since = 0;
    if (!(std::ifstream(path) >> since) || since <= 0) {  // the check is off, whatever the timer says
        log_info("check: no check-since: nothing to do");
        return 0;
    }
    Http http;
    // ponytail: one page of 25; more new ones than that are counted as 25.
    const reddit::Answer a = session.api(http, "GET", "/message/unread", {{"limit", "25"}, {"mark", "false"}});
    if (!a.ok()) {
        log_warn("check: " + a.error.code + ": " + a.error.message);
        return 0;
    }
    const NewMessages n = new_since(a.root(), since);
    log_info("check: " + std::to_string(n.count) + " new");
    if (n.count > 0 && post(n.line)) write_since(path, n.newest);
    return 0;
}

}  // namespace phx
