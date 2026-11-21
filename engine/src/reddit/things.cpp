#include "reddit/things.h"

#include <cctype>
#include <cstdio>
#include <functional>
#include <map>

#include "reddit/url.h"
#include "text/label_html.h"

namespace phx::reddit {
namespace {

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
    return true;
}

bool mine(Json d, const std::string &me) { return !me.empty() && iequals(d["author"].str(), me); }

int64_t likes(Json d) { return d["likes"].is_bool() ? (d["likes"].boolean() ? 1 : -1) : 0; }
bool edited(Json d) { return d["edited"].is_bool() ? d["edited"].boolean() : d["edited"].num() > 0; }

std::string short_num(double v) {  // 0.97, not 0.96999999999999997
    char b[32];
    std::snprintf(b, sizeof b, "%.4g", v);
    return b;
}

std::string strip_prefix(std::string_view fullname) {  // t3_abc -> abc
    return fullname.size() > 3 && fullname[0] == 't' && fullname[2] == '_' ? std::string(fullname.substr(3)) : std::string(fullname);
}

std::string one_paragraph(std::string s) {
    for (char &c : s)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    std::string out;
    for (char c : s)
        if (c != ' ' || (!out.empty() && out.back() != ' ')) out += c;
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

Image image(Json url, Json w, Json h) { return {unescape_amp(url.str()), w.i64(), h.i64()}; }
Image web_image(Json url) {  // an icon or a banner: a url or nothing
    const std::string u = unescape_amp(url.str());
    return {u.rfind("http", 0) == 0 ? u : "", 0, 0};
}

// The post's own url (absolute: a crosspost of a self post has a bare path).
std::string post_url(Json d) {
    std::string u = d["url_overridden_by_dest"].string();
    if (u.empty()) u = d["url"].string();
    if (!u.empty() && u[0] == '/') u = "https://www.reddit.com" + u;
    return unescape_amp(u);
}

struct GalleryItem {
    Pictures pics;
    std::string caption, link, media;
};

std::vector<GalleryItem> gallery(Json d) {
    std::vector<GalleryItem> out;
    for (Json it : d["gallery_data"]["items"].items()) {
        const Json m = d["media_metadata"][it["media_id"].str()];
        if (m["status"].str() != "valid") continue;
        std::vector<Image> rs;
        for (Json p : m["p"].items()) rs.push_back(image(p["u"], p["x"], p["y"]));
        const Json s = m["s"];
        GalleryItem g;
        g.pics = pick_pictures(rs, image(s["u"].is_string() ? s["u"] : s["gif"], s["x"], s["y"]));
        g.caption = it["caption"].string();
        g.link = it["outbound_url"].string();
        if (m["e"].str() == "AnimatedImage") g.media = unescape_amp(s["mp4"].str());
        out.push_back(std::move(g));
    }
    return out;
}

// thumb, preview, full: from the preview, else the gallery's first entry; `thumbnail` last.
Pictures pictures(Json d) {
    const Json img = d["preview"]["images"][0];
    Pictures p;
    if (img.is_object()) {
        std::vector<Image> rs;
        for (Json r : img["resolutions"].items()) rs.push_back(image(r["url"], r["width"], r["height"]));
        const Json s = img["source"];
        p = pick_pictures(rs, image(s["url"], s["width"], s["height"]));
    } else if (const std::vector<GalleryItem> g = gallery(d); !g.empty()) {
        p = g[0].pics;
    }
    if (p.thumb.url.empty() && d["thumbnail"].str().rfind("http", 0) == 0)
        p.thumb = image(d["thumbnail"], d["thumbnail_width"], d["thumbnail_height"]);
    return p;
}

std::string first_media(std::initializer_list<Json> urls) {
    for (Json u : urls)
        if (std::string m = media_url(unescape_amp(u.str())); !m.empty()) return m;
    return "";
}

std::string poll_json(Json p) {
    std::vector<std::string> opts;
    for (Json o : p["options"].items())
        opts.push_back(JsonOut().str("text", o["text"].str()).num("votes", o["vote_count"].is_number() ? o["vote_count"].i64() : -1).object());
    return JsonOut().num("total", p["total_vote_count"].i64()).num("ends", p["voting_end_timestamp"].i64() / 1000)
        .raw("options", json_array(opts)).object();
}

Kind only(const char *kind) {
    Kind k;
    k.kind = kind;
    return k;
}

std::string strings_json(Json arr) {
    std::vector<std::string> v;
    for (Json s : arr.items())
        if (s.is_string()) v.push_back(json_quote(s.str()));
    return json_array(v);
}

}  // namespace

std::string image_json(const Image &i) { return JsonOut().str("url", i.url).num("w", i.w).num("h", i.h).object(); }

Pictures pick_pictures(const std::vector<Image> &renditions, const Image &source) {
    std::vector<Image> rs, all;
    for (const Image &r : renditions)
        if (!r.url.empty()) rs.push_back(r);
    all = rs;
    if (!source.url.empty()) all.push_back(source);
    Pictures p;
    const Image *t = nullptr, *pv = nullptr;
    for (const Image &i : all) {  // ties: the first one
        if (!t || (t->w < 200 ? i.w > t->w : (i.w >= 200 && i.w < t->w))) t = &i;
        if (!pv || (pv->w > 720 ? i.w < pv->w : (i.w <= 720 && i.w > pv->w))) pv = &i;
    }
    if (t) p.thumb = *t;
    if (pv) p.preview = *pv;
    const auto fits = [](const Image &i) { return i.w <= 2048 && i.h <= 2048; };
    if (!source.url.empty() && fits(source)) {
        p.full = source;
        return p;
    }
    const Image *f = nullptr;
    for (const Image &i : rs)
        if (fits(i) && (!f || i.w > f->w)) f = &i;
    for (const Image &i : rs)  // none fits: the largest
        if (!f || (!fits(*f) && i.w > f->w)) f = &i;
    p.full = f ? *f : source;
    return p;
}

// A gif's MP4 rendition for the phone: of Reddit's sizes (`resolutions` and `source`) the largest
// within 720p (shorter side at most 720, longer at most 1280), else the smallest. The source alone
// can be 1080p or more, which costs the phone's decoder its memory. Reddit's steps are 108, 216,
// 320, 640, 960 wide, so a tighter limit drops a tall gif to 320.
// ponytail: fixed; the UI's video quality setting reaches v.redd.it streams only.
static std::string_view gif_mp4(Json mp4) {
    std::string_view best, least;
    int64_t best_side = -1, least_side = -1;
    auto offer = [&](Json r) {
        const std::string_view url = r["url"].str();
        if (url.empty()) return;
        const int64_t w = r["width"].i64(), h = r["height"].i64(), side = w < h ? w : h, longer = w < h ? h : w;
        if (side <= 720 && longer <= 1280 && side > best_side) best = url, best_side = side;
        if (least_side < 0 || side < least_side) least = url, least_side = side;
    };
    for (Json r : mp4["resolutions"].items()) offer(r);
    offer(mp4["source"]);
    return best.empty() ? least : best;
}

Kind post_kind(Json d) {
    Kind k;
    const std::string url = post_url(d);
    Json rv = d["media"]["reddit_video"];
    if (!rv.is_object()) rv = d["secure_media"]["reddit_video"];
    if (rv.is_object()) {
        k.kind = rv["is_gif"].boolean() ? "gif" : "video";
        k.media = first_media({rv["dash_url"], rv["fallback_url"], rv["hls_url"]});
        if (k.media.empty()) k.media = media_url(url);
        k.duration_s = rv["duration"].i64();
        k.audio = rv["has_audio"].boolean(true);
        return k;
    }
    if (d["is_gallery"].boolean() && d["gallery_data"]["items"].size() > 0) return only("gallery");
    if (d["poll_data"].is_object()) return only("poll");
    if (d["is_self"].boolean()) return only("self");

    const Json rvp = d["preview"]["reddit_video_preview"];
    const std::string preview_media = first_media({rvp["dash_url"], rvp["fallback_url"]});
    const bool picture = d["post_hint"].str() == "image" || is_picture_url(url);
    const std::string mp4 = unescape_amp(gif_mp4(d["preview"]["images"][0]["variants"]["mp4"]));
    if (picture && !mp4.empty()) {
        // Reddit's own transcode when there is one: the media module plays v.redd.it today.
        k.kind = "gif";
        k.media = preview_media.empty() ? mp4 : preview_media;
        if (!preview_media.empty()) k.duration_s = rvp["duration"].i64();
        return k;
    }
    if (picture) return only("image");
    if (const std::string m = media_url(url); !m.empty()) {
        k.kind = m.find("://i.imgur.com/") != std::string::npos ? "gif" : "video";
        k.media = m;
        return k;
    }
    if (!preview_media.empty()) {
        k.kind = "video";
        k.media = preview_media;
        k.duration_s = rvp["duration"].i64();
        return k;
    }
    return only("link");
}

std::string post_json(Json d, const std::string &me, bool full) {
    const Json xp = d["crosspost_parent_list"][0];
    const Json src = xp.is_object() ? xp : d;  // a crosspost shows its parent's media
    const Kind k = post_kind(src);
    Pictures pics = pictures(src);
    if (pics.thumb.url.empty() && pics.preview.url.empty() && xp.is_object()) pics = pictures(d);
    const bool is_mine = mine(d, me);
    std::string body = d["selftext_html"].string();
    if (body.empty()) body = src["selftext_html"].string();
    std::string author = d["author"].string();
    if (author.empty()) author = "[deleted]";
    std::string name = d["name"].string();
    if (name.empty() && !d["id"].str().empty()) name = "t3_" + d["id"].string();

    JsonOut o;
    o.str("t", "post").str("id", d["id"].str()).str("name", name).str("kind", k.kind).str("title", d["title"].str())
        .str("subreddit", d["subreddit"].str()).str("author", author).num("created", d["created_utc"].i64())
        .str("domain", d["domain"].str()).str("url", post_url(src)).str("permalink", d["permalink"].str())
        .num("score", d["score"].i64()).boolean("score_hidden", d["hide_score"].boolean())
        .raw("ratio", short_num(d["upvote_ratio"].num())).num("comments", d["num_comments"].i64())
        .str("flair", d["link_flair_text"].str()).str("author_flair", d["author_flair_text"].str())
        .str("distinguished", d["distinguished"].str()).boolean("nsfw", d["over_18"].boolean())
        .boolean("spoiler", d["spoiler"].boolean()).boolean("stickied", d["stickied"].boolean())
        .boolean("locked", d["locked"].boolean()).boolean("archived", d["archived"].boolean())
        .boolean("saved", d["saved"].boolean()).boolean("hidden", d["hidden"].boolean()).boolean("edited", edited(d))
        .boolean("mine", is_mine).num("likes", likes(d)).str("crosspost_from", xp.is_object() ? xp["subreddit"].str() : "")
        .raw("thumb", image_json(pics.thumb)).raw("preview", image_json(pics.preview)).raw("full", image_json(pics.full))
        .str("snippet", k.kind == "self" || k.kind == "poll" ? text::plain(body, 300) : "")
        .str("text", full ? text::label_html(body) : "")
        .str("text_md", full && is_mine ? text::decode_entities(d["selftext"].str()) : "");
    if (k.kind == "gallery") {
        std::vector<std::string> items;
        for (const GalleryItem &g : gallery(src))
            items.push_back(JsonOut().raw("preview", image_json(g.pics.preview)).raw("full", image_json(g.pics.full))
                                .str("caption", g.caption).str("link", g.link).str("media", g.media).object());
        o.raw("gallery", json_array(items));
    }
    o.str("media", k.media).num("duration_s", k.duration_s).boolean("audio", k.audio);
    if (k.kind == "poll") o.raw("poll", poll_json(src["poll_data"]));
    return o.object();
}

std::string comment_json(Json d, int depth, const std::string &me) {
    const bool is_mine = mine(d, me);
    std::string author = d["author"].string();
    if (author.empty()) author = "[deleted]";
    std::string name = d["name"].string();
    if (name.empty() && !d["id"].str().empty()) name = "t1_" + d["id"].string();
    return JsonOut().str("t", "comment").str("id", d["id"].str()).str("name", name).str("parent", d["parent_id"].str())
        .num("depth", depth).str("author", author).boolean("op", d["is_submitter"].boolean()).boolean("mine", is_mine)
        .str("body", text::label_html(d["body_html"].str()))
        .str("body_md", is_mine ? text::decode_entities(d["body"].str()) : "")
        .num("score", d["score"].i64()).boolean("score_hidden", d["score_hidden"].boolean())
        .num("created", d["created_utc"].i64()).boolean("edited", edited(d)).num("likes", likes(d))
        .boolean("saved", d["saved"].boolean()).boolean("stickied", d["stickied"].boolean())
        .boolean("locked", d["locked"].boolean()).str("distinguished", d["distinguished"].str())
        .str("flair", d["author_flair_text"].str()).boolean("collapsed", d["collapsed"].boolean())
        .str("permalink", d["permalink"].str()).str("subreddit", d["subreddit"].str())
        .str("link_id", strip_prefix(d["link_id"].str())).str("link_title", d["link_title"].str())
        .object();
}

std::string more_json(Json d, int depth) {
    return JsonOut().str("t", "more").str("parent", d["parent_id"].str()).num("depth", depth).num("count", d["count"].i64())
        .raw("children", strings_json(d["children"])).object();
}

std::string sub_json(Json d, bool about) {
    const Json html = d["public_description_html"];
    const std::string desc = one_paragraph(html.is_string() && !html.str().empty() ? text::plain(html.str(), 1000)
                                                                                   : d["public_description"].string());
    int64_t active = -1;
    if (d["active_user_count"].is_number()) active = d["active_user_count"].i64();
    else if (d["accounts_active"].is_number()) active = d["accounts_active"].i64();
    Image icon = web_image(d["community_icon"]);
    if (icon.url.empty()) icon = {web_image(d["icon_img"]).url, d["icon_size"][0].i64(), d["icon_size"][1].i64()};
    Image banner = {web_image(d["banner_img"]).url, d["banner_size"][0].i64(), d["banner_size"][1].i64()};
    if (banner.url.empty()) banner = web_image(d["mobile_banner_image"]);
    if (banner.url.empty()) banner = web_image(d["banner_background_image"]);
    std::string fullname = d["name"].string();
    if (fullname.empty() && !d["id"].str().empty()) fullname = "t5_" + d["id"].string();
    JsonOut o;
    o.str("t", "sub").str("name", d["display_name"].str()).str("fullname", fullname).str("title", d["title"].str())
        .str("desc", desc).num("subscribers", d["subscribers"].i64()).num("active", active)
        .raw("icon", image_json(icon)).raw("banner", image_json(banner)).boolean("nsfw", d["over18"].boolean())
        .boolean("subscribed", d["user_is_subscriber"].boolean()).num("created", d["created_utc"].i64());
    if (about) {
        const Json st = d["submit_text_html"];
        const std::string allow = d["submission_type"].string();
        o.str("about", text::label_html(d["description_html"].str()))
            .str("submit_text", st.is_string() && !st.str().empty() ? text::plain(st.str(), 10000) : d["submit_text"].string())
            .str("allow", allow == "self" || allow == "link" ? allow : "any");
    }
    return o.object();
}

std::string user_json(Json d) {
    Image icon = {web_image(d["icon_img"]).url, d["subreddit"]["icon_size"][0].i64(), d["subreddit"]["icon_size"][1].i64()};
    if (icon.url.empty()) icon = web_image(d["snoovatar_img"]);
    return JsonOut().str("t", "user").str("name", d["name"].str()).str("id", d["id"].str()).raw("icon", image_json(icon))
        .num("link_karma", d["link_karma"].i64()).num("comment_karma", d["comment_karma"].i64())
        .num("created", d["created_utc"].i64()).str("desc", one_paragraph(d["subreddit"]["public_description"].string()))
        .boolean("nsfw", d["subreddit"]["over_18"].boolean()).boolean("suspended", d["is_suspended"].boolean())
        .object();
}

std::string msg_json(Json child) {
    const Json d = child["data"];
    const bool comment = child["kind"].str() == "t1";
    std::string kind = "message";
    if (comment) {
        const std::string_view type = d["type"].str();
        kind = type == "post_reply" ? "post_reply" : type == "username_mention" ? "mention" : "comment_reply";
    }
    std::string name = d["name"].string();
    if (name.empty() && !d["id"].str().empty()) name = (comment ? "t1_" : "t4_") + d["id"].string();
    return JsonOut().str("t", "msg").str("id", d["id"].str()).str("name", name).str("kind", kind).str("author", d["author"].str())
        .str("dest", d["dest"].str()).str("subject", d["subject"].str()).str("body", text::label_html(d["body_html"].str()))
        .num("created", d["created_utc"].i64()).boolean("new", d["new"].boolean()).str("subreddit", d["subreddit"].str())
        .str("link_title", d["link_title"].str()).str("context", comment ? d["context"].str() : "")
        .str("parent", d["parent_id"].str()).object();
}

std::string thing_json(Json child, const std::string &me, bool inbox) {
    const std::string_view kind = child["kind"].str();
    const Json d = child["data"];
    if (!d.is_object()) return "";
    if (kind == "t3") return post_json(d, me, false);
    if (kind == "t1") return inbox ? msg_json(child) : comment_json(d, 0, me);
    if (kind == "t4") return msg_json(child);
    if (kind == "t5") return sub_json(d, false);
    if (kind == "t2") return user_json(d);
    return "";
}

void flatten_comments(Json children, int depth, const std::string &me, std::vector<std::string> &out) {
    if (depth > 200) return;  // Reddit stops at about 10; this only bounds the recursion
    for (Json c : children.items()) {
        const std::string_view kind = c["kind"].str();
        const Json d = c["data"];
        if (kind == "t1") {
            out.push_back(comment_json(d, depth, me));
            flatten_comments(d["replies"]["data"]["children"], depth + 1, me, out);
        } else if (kind == "more") {
            out.push_back(more_json(d, depth));
        }
    }
}

std::vector<std::string> order_more(Json things, const std::string &me) {
    std::vector<Json> all;
    for (Json t : things.items())
        if (t["kind"].str() == "t1" || t["kind"].str() == "more") all.push_back(t);
    std::map<std::string, size_t> by_name;  // t1 fullname -> index
    for (size_t i = 0; i < all.size(); i++)
        if (all[i]["kind"].str() == "t1") by_name.emplace(all[i]["data"]["name"].string(), i);
    std::vector<std::vector<size_t>> kids(all.size());
    std::vector<size_t> roots;
    for (size_t i = 0; i < all.size(); i++) {
        const auto p = by_name.find(all[i]["data"]["parent_id"].string());
        if (p != by_name.end() && p->second != i) kids[p->second].push_back(i);
        else roots.push_back(i);
    }
    std::vector<std::string> out;
    std::vector<bool> seen(all.size());
    std::function<void(size_t, int, int)> visit = [&](size_t i, int guess, int level) {
        if (seen[i] || level > 200) return;  // bounds the recursion; Reddit nests about 10
        seen[i] = true;
        const Json d = all[i]["data"];
        const int depth = d["depth"].is_number() ? int(d["depth"].i64()) : guess;
        out.push_back(all[i]["kind"].str() == "t1" ? comment_json(d, depth, me) : more_json(d, depth));
        for (size_t k : kids[i]) visit(k, depth + 1, level + 1);
    };
    for (size_t r : roots) visit(r, 0, 0);
    return out;  // a cycle of parent_ids has no root: those are left out
}

}  // namespace phx::reddit
