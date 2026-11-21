.pragma library

// Pure helpers for the pages (stateless: no engine, no QML objects), so that node can run them
// (app/tests/format_test.js). Plain ES5: QML's JavaScript is Qt 4.8's. Words the user reads are
// the pages' (qsTr); what is here is units ("5m", "1.2k") and paths.

// "now", "5m", "3h", "2d", "4mo", "1y": how long ago, from unix seconds.
function age(created, now) {
    var s = Math.floor(now - created);
    if (!(s >= 60)) {
        return "now";
    }
    if (s < 3600) {
        return Math.floor(s / 60) + "m";
    }
    if (s < 86400) {
        return Math.floor(s / 3600) + "h";
    }
    var d = Math.floor(s / 86400);
    if (d < 30) {
        return d + "d";
    }
    if (d < 365) {
        return Math.min(11, Math.floor(d / 30)) + "mo";
    }
    return Math.floor(d / 365) + "y";
}

// 999, "1.2k", "34k", "1.2M": a count, cut (not rounded) so that 999999 is "999k".
function count(n) {
    n = Math.floor(Number(n));
    if (!isFinite(n)) {
        return "0";
    }
    if (n < 0) {
        return "-" + count(-n);
    }
    if (n < 1000) {
        return String(n);
    }
    var unit = n < 1000000 ? "k" : "M";
    var v = n / (n < 1000000 ? 1000 : 1000000);
    if (v < 10) {
        var tenths = Math.floor(v * 10) / 10;
        return (tenths == Math.floor(tenths) ? String(tenths) : tenths.toFixed(1)) + unit;
    }
    return Math.floor(v) + unit;
}

// "0:14", "1:02:03".
function duration(s) {
    s = Math.max(0, Math.floor(Number(s) || 0));
    var h = Math.floor(s / 3600);
    var m = Math.floor((s % 3600) / 60);
    var r = s % 60;
    var rr = (r < 10 ? "0" : "") + r;
    if (h > 0) {
        return h + ":" + (m < 10 ? "0" : "") + m + ":" + rr;
    }
    return m + ":" + rr;
}

// A listing's sorts, in the order the Sort dialog shows them, and the ones that take a time.
var SORTS = ["hot", "new", "top", "rising", "controversial"];
var TIMED = { "top": true, "controversial": true };
var TIMES = ["hour", "day", "week", "month", "year", "all"];

function isSort(word) {
    return word == "best" || word == "hot" || word == "new" || word == "top" || word == "rising" || word == "controversial";
}

// A sorted listing's path as {base, sort}: "/r/pics/top" -> {"/r/pics", "top"}, "/best" -> {"", "best"}.
// Anything else (a user's posts, a search) has no sort in its path: {base: path, sort: ""}.
function splitSort(path) {
    var parts = path.split("/");              // "/r/pics/top" -> ["", "r", "pics", "top"]
    var last = parts[parts.length - 1];
    var front = parts.length == 2 && isSort(last);
    var sub = parts.length == 4 && parts[1] == "r" && isSort(last);
    if (front || sub) {
        return { "base": parts.slice(0, parts.length - 1).join("/"), "sort": last };
    }
    return { "base": path, "sort": "" };
}

// The path of a sorted listing: ("/r/pics", "top") -> "/r/pics/top", ("", "best") -> "/best".
function listingPath(base, sort) {
    return base + "/" + sort;
}

// The remembered sort ("top:week", "hot") as {sort, time}.
function parseSort(text, fallback) {
    var parts = String(text || "").split(":");
    var sort = isSort(parts[0]) ? parts[0] : fallback;
    return { "sort": sort, "time": TIMED[sort] && TIMES.indexOf(parts[1]) >= 0 ? parts[1] : (TIMED[sort] ? "day" : "") };
}

function joinSort(sort, time) {
    return TIMED[sort] && time ? sort + ":" + time : sort;
}

// The post's address for sharing and copying.
function permalinkUrl(permalink) {
    return "https://www.reddit.com" + permalink;
}

// Label HTML -> plain text, for Copy: line breaks kept, tags gone, entities decoded.
function stripHtml(html) {
    var s = String(html || "");
    s = s.replace(/<br\s*\/?>/gi, "\n").replace(/<\/p>\s*<p[^>]*>/gi, "\n\n").replace(/<\/p>/gi, "\n");
    s = s.replace(/<[^>]*>/g, "");
    s = s.replace(/&nbsp;/g, " ").replace(/&lt;/g, "<").replace(/&gt;/g, ">").replace(/&quot;/g, "\"")
        .replace(/&#39;/g, "'").replace(/&amp;/g, "&");
    return s.replace(/^\s+|\s+$/g, "");
}

// A fullname's id: "t3_1abcde" -> "1abcde" (an id without its prefix stays).
function bare(id) {
    return String(id || "").replace(/^t\d_/, "");
}

// How the engine veils a spoiler in Label HTML; revealing is replacing that tag with a bare span.
var SPOILER = "<span style='color:#666666;background-color:#666666'>";

function hasSpoiler(html) {
    return String(html || "").indexOf(SPOILER) >= 0;
}

function reveal(html) {
    return String(html || "").split(SPOILER).join("<span>");
}

function truncate(text, n) {
    text = String(text || "");
    return text.length > n ? text.substring(0, n - 1) + "…" : text;
}

// A share of a total as a whole percent; 0 when the total is.
function percent(part, total) {
    return total > 0 ? Math.round(part * 100 / total) : 0;
}

// The colours of a comment thread's bars, by depth.
var LEVELS = ["#FF6A1A", "#4DA3FF", "#4CC38A", "#E0B030", "#C070E0", "#E06080", "#50C8D0", "#A0A0A0"];
function levelColor(level) {
    return LEVELS[level % LEVELS.length];
}

// One line of a post's or comment's stats as parts to join: the pages add the words.
function indent(depth, step, cap) {
    return Math.min(depth, cap) * step;
}

// ---- the account's writes ---------------------------------------------------------------------

// The vote a tap asks for: the same direction again clears it. cur and dir are 1, -1 or 0.
function nextVote(cur, dir) {
    return Number(cur) == dir ? 0 : dir;
}

// A score after the vote moves from cur to next (Reddit's own count is not asked again).
function voteScore(score, cur, next) {
    return Number(score) + Number(next) - Number(cur);
}

// The first lines of a text, for the quote in a reply: at most `lines` lines and `max` characters.
function firstLines(text, lines, max) {
    var parts = String(text || "").replace(/\r/g, "").split("\n");
    var out = [];
    for (var i = 0; i < parts.length && out.length < lines; i++) {
        var p = parts[i].replace(/^\s+|\s+$/g, "");
        if (p != "") {
            out.push(p);
        }
    }
    return truncate(out.join("\n"), max);
}

// An address that Reddit takes as a link post: http or https, then something.
function isWebUrl(url) {
    return /^https?:\/\/\S+$/i.test(String(url || "").replace(/^\s+|\s+$/g, ""));
}

// An address that ends in a picture file (the query is not part of it).
function isPictureUrl(url) {
    return /^https?:\/\/[^?#]+\.(jpe?g|png|gif)([?#].*)?$/i.test(String(url || ""));
}

// "r/pics", "/r/pics", "pics" -> "pics"; "" when it is not a subreddit's name.
function subName(text) {
    var m = /^\s*\/?(?:r\/)?([A-Za-z0-9_]{2,21})\s*$/.exec(String(text || ""));
    return m ? m[1] : "";
}

// Cake day: "21 Nov 2026", from unix seconds (UTC).
var MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];
function dateText(created) {
    var d = new Date(Number(created) * 1000);
    return d.getUTCDate() + " " + MONTHS[d.getUTCMonth()] + " " + d.getUTCFullYear();
}

// The rows a `more` answers carry Reddit's absolute depths; a thread view (a post opened at one
// comment) counts from its own top. Shift them so the shallowest sits at the More row's depth.
function rebase(list, depth) {
    var min = -1;
    var i;
    for (i = 0; i < list.length; i ++) {
        if (min < 0 || list[i].depth < min) {
            min = list[i].depth;
        }
    }
    if (min < 0 || min == depth) {
        return list;
    }
    for (i = 0; i < list.length; i ++) {
        list[i].depth = list[i].depth - min + depth;
    }
    return list;
}

// A download's progress: "1.2 MB / 23 MB", "1.2 MB" while the whole is not known, "" before any byte.
function megabytes(bytes) {
    var mb = bytes / 1048576;
    return (mb < 10 ? Math.round(mb * 10) / 10 : Math.round(mb)) + " MB";
}

function progressText(done, total) {
    if (total > 0) {
        return megabytes(done) + " / " + megabytes(total);
    }
    return done > 0 ? megabytes(done) : "";
}

// Which of the ring's 25 pictures (images/ring/ring_00.png to ring_24.png) shows done of total.
function ringFrame(done, total) {
    var k = total > 0 ? Math.round(done / total * 24) : 0;
    k = k < 0 ? 0 : (k > 24 ? 24 : k);
    return (k < 10 ? "0" : "") + k;
}
