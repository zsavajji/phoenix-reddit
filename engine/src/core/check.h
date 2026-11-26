// The check for new messages with the app closed (docs/protocol.md): `phoenixd --check`, or the
// headless launch by the recurrence timer. One request to Reddit, a notification when there is
// something new, and the process ends.
#pragma once
#include <cstdint>
#include <string>

#include "util/json.h"

namespace phx {

struct NewMessages {
    int count = 0;
    std::string line;    // the notification's text, "" when count is 0; language-neutral
    int64_t newest = 0;  // created_utc of the newest of them; `since` when count is 0
};

// What in a /message/unread listing was created after `since` (unix seconds).
NewMessages new_since(Json listing_root, int64_t since);

// The whole check. <data_dir>/check-since holds what needs no telling any more; only the UI creates
// it, and without it nothing is asked or written. The exit code.
int run_check(const std::string &data_dir);

}  // namespace phx
