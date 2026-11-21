// Urls, pure: the form encoder, the listing path check, where a link leads (`route`) and which
// urls the media module plays. No network.
#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace phx::reddit {

using Params = std::vector<std::pair<std::string, std::string>>;

// Every byte but A-Z a-z 0-9 - . _ ~ as %XX (space is %20, + is %2B): right for a query and a
// form body alike.
std::string url_encode(std::string_view s);
std::string form_encode(const Params &p);  // a=1&b=2, both sides encoded

// A Reddit listing path as `listing` takes it: begins with '/', printable ASCII, no ? # % \ or "..".
bool listing_path_ok(std::string_view path);

// The url to hand to the `media` command for a url the media module resolves, else "".
// v.redd.it/<id>/... becomes https://v.redd.it/<id>/DASHPlaylist.mpd.
std::string media_url(std::string_view url);

bool is_picture_url(std::string_view url);  // the path ends in .jpg .jpeg .png or .gif

// The `route` result object: post, sub, user, image, video or link. Never throws.
std::string route(std::string_view url);

// "&amp;" -> "&": urls Reddit sometimes sends escaped even with raw_json=1.
std::string unescape_amp(std::string_view url);

}  // namespace phx::reddit
