// Reddit's JSON -> the protocol's things (docs/protocol.md, "Things"). Pure: no network, no state.
// The input is untrusted; every field may be missing or of the wrong type (the Json view gives
// defaults). `me` is the signed-in account's name, "" for a guest: it decides `mine`.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "util/json.h"

namespace phx::reddit {

struct Image {
    std::string url;
    int64_t w = 0, h = 0;
};
std::string image_json(const Image &i);

// thumb: the smallest at least 200 px wide, else the largest; preview: the widest up to 720 px,
// else the smallest above; full: `source` when both sides are up to 2048, else the largest
// rendition that fits (the largest of all when none does). Entries without a url are skipped.
struct Pictures {
    Image thumb, preview, full;
};
Pictures pick_pictures(const std::vector<Image> &renditions, const Image &source);

// The kind rule of the protocol, on a post's data (the crosspost parent's when there is one).
struct Kind {
    std::string kind, media;
    int64_t duration_s = 0;
    bool audio = true;
};
Kind post_kind(Json post);

// A t3's data. `full`: a `post` or `edit` reply, which also carries `text` and `text_md`.
std::string post_json(Json data, const std::string &me, bool full);
std::string comment_json(Json data, int depth, const std::string &me);
std::string more_json(Json data, int depth);
std::string sub_json(Json data, bool about);
std::string user_json(Json data);
std::string msg_json(Json child);  // {kind: t4 | t1, data}

// A listing's child ({kind, data}) as a row; "" for a kind that is not shown. In the inbox
// (`inbox`) a t1 is a message.
std::string thing_json(Json child, const std::string &me, bool inbox);

// A post's comment tree (the `children` of the second listing), flat in display order; each
// reply one deeper than its parent.
void flatten_comments(Json children, int depth, const std::string &me, std::vector<std::string> &out);

// /api/morechildren's `things`: flat and in no promised order. Rebuilt from parent_id (a reply
// follows its parent's last descendant); `depth` is Reddit's.
std::vector<std::string> order_more(Json things, const std::string &me);

}  // namespace phx::reddit
