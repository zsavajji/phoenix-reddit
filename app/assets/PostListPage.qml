import bb.cascades 1.4
import bb.system 1.2
import phoenix 1.0
import "format.js" as Fmt

// Every list of things from Reddit: the Home feeds (mode "feed", a feed chooser in the title bar),
// a subreddit's or a user's posts (mode "list"), the Subreddits tab (mode "subs": a field, the
// account's subscriptions or the popular ones, autocomplete while typing) and the Search tab
// (mode "search": a field and Posts | Subreddits | Users). The rows are by `t`: post, comment,
// sub, user; a row of another `t` is left out. Paging is by `after`: a last row ("loading") asks
// for the next page when it comes into view.
// Pushed by main.qml (router.go): the properties are set, then start() is called. A tab's first
// page sets autoStart.
Page {
    id: page
    property string path: ""            // the listing's path; for "list" it may end in a sort
    property variant params             // the listing's own params (restrict_sr, ...)
    property string title: ""
    property string mode: "list"
    property string sub: ""             // set when the list is that subreddit's: hides it in the meta, offers About
    property string user: ""            // set when the list is a user's (not the account's own): Posts, Comments, About, Send message
    property bool rootPage: false       // a tab's first page: its actions go in the action menu
    property bool autoStart: false

    property bool started: false
    property string base: ""            // the path without its sort
    property string defSort: ""         // "" when the path takes no sort; else the sort to start from
    property string sort: ""
    property string time: ""
    property string after: ""
    property string phase: "wait"       // wait, loading, ok, empty, idle, error
    property string errorCode: ""
    property string errorMessage: ""
    property string reqId: ""
    property string moreId: ""
    property string query: ""
    property string searchType: "link"
    property string loadedState: ""
    property bool mine: false           // the subscriptions are being gathered, all pages, to be sorted by name
    property variant pool
    property variant sortList
    property variant pendingSort
    property bool settingFeed: false
    property int now: 0
    property bool typing: field.focused
    property bool needsSetup: session.state == "none"
    property bool fieldMode: page.mode == "subs" || page.mode == "search"

    // the account's writes
    property string tag: ""             // what the sheets' answers are matched by (router.sheetDone)
    property variant ops                // write request id -> what it was, to undo or finish
    property bool acctShown: false      // the account's actions are on the page
    property bool subscribed: false
    property bool subKnown: false
    property string aboutId: ""
    property bool subsStale: false      // (subs) the subscriptions changed while the tab was away
    property string userView: "submitted"
    property string deleteName: ""
    // a tap on something inside a row (the thumbnail, a link) and a tap on the row can both arrive
    property real innerAt: 0
    property variant held

    titleBar: TitleBar {
        id: bar
        kind: page.mode == "feed" ? TitleBarKind.Segmented : TitleBarKind.Default
        title: page.title
        options: [
            Option {
                text: qsTr("Home")
                value: "home"
            },
            Option {
                text: qsTr("Popular")
                value: "popular"
            },
            Option {
                text: qsTr("All")
                value: "all"
            }
        ]
        onSelectedIndexChanged: {
            page.feedChosen(bar.selectedIndex);
        }
    }

    // ---- what to ask -------------------------------------------------------------------------

    function feedBase(i) {
        return i == 1 ? "/r/popular" : (i == 2 ? "/r/all" : "");
    }

    function sortKey() {
        return "sort." + (page.base == "" ? "/" : page.base);
    }

    // The path's base, and the sort to start from (the remembered one, else `def`; "" for no sort).
    function setBase(base, def) {
        page.base = base;
        page.defSort = def;
        var p = Fmt.parseSort(prefs.get(page.sortKey(), ""), def);
        page.sort = def == "" ? "" : p.sort;
        page.time = def == "" ? "" : p.time;
    }

    function makeSpec(afterToken) {
        var spec = {};
        var p = {};
        var src = page.params ? page.params : {};
        for (var k in src) {
            p[k] = src[k];
        }
        if (page.mode == "subs") {
            if (page.query == "") {
                if (page.mine) {
                    spec.path = "/subreddits/mine/subscriber";
                    spec.limit = 100;
                } else {
                    spec.path = "/subreddits/popular";
                }
            } else {
                spec.path = "/api/subreddit_autocomplete_v2";
                p.query = page.query;
                p.include_over_18 = "true";
                p.include_profiles = "false";
            }
        } else if (page.mode == "search") {
            spec.path = page.path != "" ? page.path : "/search";
            p.q = page.query;
            p.type = page.searchType;
            p.sort = "relevance";
        } else {
            spec.path = page.defSort != "" ? Fmt.listingPath(page.base, page.sort) : page.base;
            if (page.defSort != "" && Fmt.TIMED[page.sort]) {
                p.t = page.time;
            }
        }
        spec.params = p;
        if (afterToken != "") {
            spec.after = afterToken;
        }
        return spec;
    }

    // ---- what comes back ---------------------------------------------------------------------

    function thumbOf(image) {
        return image && image.url ? image.url : "";
    }

    function postRow(p) {
        var veiled = (p.nsfw || p.spoiler) && prefs.get("blurNsfw", true);
        var thumbUrl = page.thumbOf(p.thumb);
        var meta = [];
        if (page.sub == "" || p.subreddit.toLowerCase() != page.sub.toLowerCase()) {
            meta.push("r/" + p.subreddit);
        }
        meta.push("u/" + p.author);
        meta.push(Fmt.age(p.created, page.now));
        var stats = [qsTr("%1 comments").arg(Fmt.count(p.comments))];
        if (p.domain && p.kind != "self") {
            stats.push(p.domain);
        }
        return {
            "t": "post",
            "post": p,
            "meta": meta.join(" · "),
            "score": p.score_hidden ? "•" : Fmt.count(p.score),   // between the row's two arrows
            "stats": stats.join(" · "),
            "flair": Fmt.truncate(p.flair, 22),
            "veil": veiled ? (p.nsfw ? "NSFW" : "SPOILER") : "",
            "thumbUrl": thumbUrl,
            "thumbFile": !veiled && thumbUrl != "" ? thumbs.file(thumbUrl) : ""
        };
    }

    function commentRow(c) {
        return {
            "t": "comment",
            "c": c,
            "points": c.score_hidden ? qsTr("score hidden") : qsTr("%1 points").arg(Fmt.count(c.score)),
            "meta": " · " + ["r/" + c.subreddit, "u/" + c.author, Fmt.age(c.created, page.now)].join(" · ")
        };
    }

    function subRow(s) {
        var iconUrl = page.thumbOf(s.icon);
        return {
            "t": "sub",
            "name": s.name,
            "title": "r/" + s.name,
            "line": s.subscribers > 0 ? qsTr("%1 members").arg(Fmt.count(s.subscribers)) : "",
            "desc": Fmt.truncate(s.desc, 140),
            "iconUrl": iconUrl,
            "iconFile": iconUrl != "" ? thumbs.file(iconUrl) : ""
        };
    }

    function userRow(u) {
        var iconUrl = page.thumbOf(u.icon);
        return {
            "t": "user",
            "name": u.name,
            "title": "u/" + u.name,
            "line": qsTr("%1 karma").arg(Fmt.count(u.link_karma + u.comment_karma)),
            "desc": Fmt.truncate(u.desc, 140),
            "iconUrl": iconUrl,
            "iconFile": iconUrl != "" ? thumbs.file(iconUrl) : ""
        };
    }

    // null for a thing this page has no row for.
    function makeRow(it) {
        if (it.t == "post") {
            return page.postRow(it);
        }
        if (it.t == "comment") {
            return page.commentRow(it);
        }
        if (it.t == "sub") {
            return page.subRow(it);
        }
        if (it.t == "user") {
            return page.userRow(it);
        }
        return null;
    }

    function byName(a, b) {
        var x = a.name.toLowerCase();
        var y = b.name.toLowerCase();
        return x < y ? -1 : (x > y ? 1 : 0);
    }

    function removeFooter() {
        var last = rows.size() - 1;
        if (last >= 0) {
            var t = rows.value(last).t;
            if (t == "loading" || t == "retry") {
                rows.removeAt(last);
            }
        }
    }

    function fail(code, message) {
        page.phase = "error";
        page.errorCode = code;
        page.errorMessage = message ? message : "";
    }

    function onReply(id, ok, result, code, message) {
        if (id == "") {
            return;
        }
        if (page.ops && page.ops[id] !== undefined) {
            page.opDone(id, ok, code, message);
            return;
        }
        if (id == page.aboutId) {
            page.aboutId = "";
            if (ok && result.sub) {
                page.subscribed = result.sub.subscribed ? true : false;
                page.subKnown = true;
            }
            return;
        }
        var first = id == page.reqId;
        if (!first && id != page.moreId) {
            return;
        }
        if (first) {
            page.reqId = "";
        } else {
            page.moreId = "";
        }
        if (!ok) {
            if (first) {
                page.fail(code, message);
            } else {
                page.moreFailed();
            }
            return;
        }
        var items = result.items ? result.items : [];
        var next = result.after ? result.after : "";
        var made = [];
        for (var i = 0; i < items.length; i ++) {
            var r = page.makeRow(items[i]);
            if (r) {
                made.push(r);
            }
        }
        if (page.mine) {
            // All of them, then by name.
            page.pool = page.pool.concat(made);
            if (next != "" && page.pool.length < 1500) {
                page.reqId = engine.request("listing", page.makeSpec(next));
                if (page.reqId == "") {
                    page.fail("disconnected", "");
                }
                return;
            }
            made = page.pool;
            made.sort(page.byName);
            page.pool = [];
            next = "";
        }
        if (!first) {
            page.removeFooter();
        }
        page.after = next;
        if (made.length > 0) {
            rows.append(made);
        }
        if (next != "") {
            rows.append({
                "t": "loading"
            });
        }
        if (first) {
            page.phase = rows.isEmpty() ? "empty" : "ok";
        }
    }

    function moreFailed() {
        var last = rows.size() - 1;
        if (last >= 0 && rows.value(last).t == "loading") {
            rows.replace(last, {
                "t": "retry"
            });
        }
    }

    // The last row came into view (or was tapped after a failure): the next page.
    function loadMore() {
        if (page.moreId != "" || page.reqId != "" || page.after == "") {
            return;
        }
        page.moreId = engine.request("listing", page.makeSpec(page.after));
        var last = rows.size() - 1;
        if (page.moreId == "") {
            page.moreFailed();
        } else if (last >= 0 && rows.value(last).t == "retry") {
            rows.replace(last, {
                "t": "loading"
            });
        }
    }

    // A picture that was asked for has arrived: the rows that wait for it.
    function onThumb(url, file) {
        for (var i = 0; i < rows.size(); i ++) {
            var r = rows.value(i);
            if (r.thumbUrl == url && r.thumbFile != file) {
                r.thumbFile = file;
                rows.replace(i, r);
            } else if (r.iconUrl == url && r.iconFile != file) {
                r.iconFile = file;
                rows.replace(i, r);
            }
        }
    }

    // ---- loading -----------------------------------------------------------------------------

    function load() {
        page.reqId = "";
        page.moreId = "";
        rows.clear();
        page.after = "";
        page.pool = [];
        page.now = Math.floor(new Date().getTime() / 1000);
        page.loadedState = session.state;
        page.mine = page.mode == "subs" && page.query == "" && session.state == "in";
        page.phase = "loading";
        page.errorCode = "";
        page.reqId = engine.request("listing", page.makeSpec(""));
        if (page.reqId == "") {
            page.fail("disconnected", "");
        }
    }

    // Asks, when there is something to ask and someone to ask: not before the engine has said
    // whether there is a key (onSession comes back here), not with a search that is empty.
    function kick() {
        if (page.fieldMode && page.mode == "search" && page.query == "") {
            rows.clear();
            page.phase = "idle";
            return;
        }
        if (session.state == "none" || session.state == "unknown") {
            page.phase = "wait";
            return;
        }
        page.load();
    }

    function start() {
        if (page.started) {
            return;
        }
        page.started = true;
        if (page.mode == "feed") {
            var key = prefs.get("feed", "home");
            var i = key == "popular" ? 1 : (key == "all" ? 2 : 0);
            page.settingFeed = true;
            bar.selectedIndex = i;
            page.settingFeed = false;
            page.setBase(page.feedBase(i), i == 0 ? "best" : "hot");
        } else if (page.mode == "list") {
            var sp = Fmt.splitSort(page.path);
            page.setBase(sp.base, sp.sort);
        }
        if (page.defSort != "") {
            page.addAction(sortAction, page.rootPage ? ActionBarPlacement.InOverflow : ActionBarPlacement.OnBar);
        }
        if (page.sub != "" && page.mode == "list") {
            page.addAction(aboutAction, ActionBarPlacement.InOverflow);
            page.addAction(searchInAction, ActionBarPlacement.InOverflow);
        }
        if (page.user != "" && page.mode == "list") {
            page.addAction(postsAction, ActionBarPlacement.InOverflow);
            page.addAction(commentsAction, ActionBarPlacement.InOverflow);
            page.addAction(userAboutAction, ActionBarPlacement.InOverflow);
        }
        page.syncAccount();
        page.kick();
    }

    function reload() {
        page.kick();
    }

    // The engine's account state moved: a key arrived, a sign-in happened. An icon or a name did not.
    function onSession() {
        if (page.started) {
            page.syncAccount();
        }
        if (!page.started || session.state == page.loadedState) {
            return;
        }
        if (session.state != "anon" && session.state != "in") {
            return;
        }
        if (page.loadedState == "" || page.phase == "error" || page.mode == "feed" || page.mode == "subs") {
            page.kick();
        }
    }

    // The engine is back after a drop: what failed for that is asked again.
    function onLink() {
        if (engine.connected && page.started) {
            page.syncAccount();
            if (page.phase == "error" && page.errorCode == "disconnected") {
                page.kick();
            }
        }
    }

    function feedChosen(i) {
        if (page.settingFeed || !page.started || page.mode != "feed") {
            return;
        }
        prefs.set("feed", i == 1 ? "popular" : (i == 2 ? "all" : "home"));
        page.setBase(page.feedBase(i), i == 0 ? "best" : "hot");
        page.kick();
    }

    // ---- the field (subs, search) ------------------------------------------------------------

    function trimmed(text) {
        return text.replace(/^\s+|\s+$/g, "");
    }

    function typed(text) {
        if (page.mode == "subs") {
            typeTimer.stop();
            typeTimer.start();
        }
    }

    // 400 ms after the last key: look it up, or go back to the plain list when the field is empty.
    function applyQuery(text) {
        var q = page.trimmed(text);
        if (q == page.query && page.started) {
            return;
        }
        page.query = q;
        page.kick();
    }

    function submitted(text) {
        var q = page.trimmed(text);
        if (page.mode == "subs") {
            typeTimer.stop();
            var m = /^\/?(?:r\/)?([A-Za-z0-9_]{2,21})$/.exec(q);
            if (m) {
                page.openSub(m[1]);
                return;
            }
            page.applyQuery(q);
            return;
        }
        if (q != "") {
            page.query = q;
            page.kick();
        }
    }

    // ---- sort --------------------------------------------------------------------------------

    function sortLabel(s) {
        if (s == "best") {
            return qsTr("Best");
        }
        if (s == "hot") {
            return qsTr("Hot");
        }
        if (s == "new") {
            return qsTr("New");
        }
        if (s == "top") {
            return qsTr("Top");
        }
        if (s == "rising") {
            return qsTr("Rising");
        }
        return qsTr("Controversial");
    }

    function timeLabel(t) {
        if (t == "hour") {
            return qsTr("Past hour");
        }
        if (t == "day") {
            return qsTr("Past 24 hours");
        }
        if (t == "week") {
            return qsTr("Past week");
        }
        if (t == "month") {
            return qsTr("Past month");
        }
        if (t == "year") {
            return qsTr("Past year");
        }
        return qsTr("All time");
    }

    function chooseSort() {
        var list = page.defSort == "best" ? ["best"].concat(Fmt.SORTS) : Fmt.SORTS;
        page.sortList = list;
        sortDialog.clearList();
        for (var i = 0; i < list.length; i ++) {
            sortDialog.appendItem(page.sortLabel(list[i]), true, list[i] == page.sort);
        }
        sortDialog.show();
    }

    function sortChosen(s) {
        if (Fmt.TIMED[s]) {
            page.pendingSort = s;
            timeDialog.clearList();
            for (var i = 0; i < Fmt.TIMES.length; i ++) {
                timeDialog.appendItem(page.timeLabel(Fmt.TIMES[i]), true, Fmt.TIMES[i] == (page.time != "" ? page.time : "day"));
            }
            timeDialog.show();
        } else {
            page.applySort(s, "");
        }
    }

    function applySort(s, t) {
        page.sort = s;
        page.time = t;
        prefs.set(page.sortKey(), Fmt.joinSort(s, t));
        page.kick();
    }

    // ---- the account's writes ----------------------------------------------------------------

    // Sends a write; what it was is kept under its id for the answer. false (and the user told)
    // when the engine is not there.
    function write(cmd, fields, info) {
        var id = engine.request(cmd, fields);
        if (id == "") {
            router.report("disconnected", "");
            return false;
        }
        var o = page.ops;
        o[id] = info;
        page.ops = o;
        return true;
    }

    function opDone(id, ok, code, message) {
        var info = page.ops[id];
        var o = page.ops;
        delete o[id];
        page.ops = o;
        if (!ok) {
            // Put back what was changed at once.
            if (info.kind == "vote") {
                page.setThing(info.name, {
                    "likes": info.likes,
                    "score": info.score
                });
            } else if (info.kind == "save") {
                page.setThing(info.name, {
                    "saved": info.was
                });
            } else if (info.kind == "sub") {
                page.subscribed = !info.on;
            }
            router.report(code, message);
            return;
        }
        if (info.kind == "hide") {
            if (info.on) {
                page.dropRow(info.name);
            } else {
                page.setThing(info.name, {
                    "hidden": false
                });
            }
        } else if (info.kind == "delete") {
            page.dropRow(info.name);
            router.gone(info.name);
        } else if (info.kind == "sub") {
            router.subsMoved();
        }
    }

    function findName(name) {
        for (var i = 0; i < rows.size(); i ++) {
            var r = rows.value(i);
            if ((r.t == "post" && r.post.name == name) || (r.t == "comment" && r.c.name == name)) {
                return i;
            }
        }
        return -1;
    }

    // Changes fields of the post or comment of the row named `name` and draws the row again.
    function setThing(name, changes) {
        var i = page.findName(name);
        if (i < 0) {
            return;
        }
        var r = rows.value(i);
        var th = r.t == "post" ? r.post : r.c;
        for (var k in changes) {
            th[k] = changes[k];
        }
        rows.replace(i, r.t == "post" ? page.postRow(th) : page.commentRow(th));
    }

    function dropRow(name) {
        var i = page.findName(name);
        if (i >= 0) {
            rows.removeAt(i);
            page.phase = rows.isEmpty() ? "empty" : "ok";
        }
    }

    function thingOf(r) {
        return r.t == "post" ? r.post : r.c;
    }

    function voteRow(r, dir) {
        var th = page.thingOf(r);
        var cur = th.likes ? th.likes : 0;
        var next = Fmt.nextVote(cur, dir);
        if (page.write("vote", {
            "name": th.name,
            "dir": next
        }, {
            "kind": "vote",
            "name": th.name,
            "likes": cur,
            "score": th.score
        })) {
            page.setThing(th.name, {
                "likes": next,
                "score": Fmt.voteScore(th.score, cur, next)
            });
        }
    }

    function saveRow(r) {
        var th = page.thingOf(r);
        var was = th.saved ? true : false;
        if (page.write("save", {
            "name": th.name,
            "on": !was
        }, {
            "kind": "save",
            "name": th.name,
            "was": was
        })) {
            page.setThing(th.name, {
                "saved": !was
            });
        }
    }

    function hideRow(r) {
        var on = !r.post.hidden;
        page.write("hide", {
            "name": r.post.name,
            "on": on
        }, {
            "kind": "hide",
            "name": r.post.name,
            "on": on
        });
    }

    function askDelete(r) {
        page.deleteName = page.thingOf(r).name;
        deleteDialog.show();
    }

    function confirmDelete() {
        if (page.deleteName != "") {
            page.write("delete", {
                "name": page.deleteName
            }, {
                "kind": "delete",
                "name": page.deleteName
            });
            page.deleteName = "";
        }
    }

    function replyTo(r) {
        var c = r.c;
        router.go("compose", {
            "tag": page.tag,
            "kind": "reply",
            "target": c.name,
            "quoteAuthor": "u/" + c.author,
            "quoteText": Fmt.firstLines(Fmt.stripHtml(c.body), 3, 240)
        });
    }

    function onSheetDone(tag, result) {
        if (tag == page.tag) {
            router.say(qsTr("Reply sent"));
        }
    }

    // A post or comment deleted on another page.
    function onRemoved(name) {
        page.dropRow(name);
    }

    function toggleSub() {
        if (!page.subKnown) {
            return;
        }
        var on = !page.subscribed;
        if (page.write("subscribe", {
            "sub": page.sub,
            "on": on
        }, {
            "kind": "sub",
            "on": on
        })) {
            page.subscribed = on;
        }
    }

    // The account's actions are on the page while signed in (an action cannot be hidden: it is added
    // and taken away). Asks too whether the account is on this sub.
    function syncAccount() {
        var want = session.state == "in";
        if (want && !page.acctShown) {
            if (page.sub != "" && page.mode == "list") {
                page.addAction(subscribeAction, ActionBarPlacement.InOverflow);
                page.addAction(newPostAction, ActionBarPlacement.InOverflow);
            }
            if (page.user != "" && page.mode == "list") {
                page.addAction(messageAction, ActionBarPlacement.InOverflow);
            }
            page.acctShown = true;
        } else if (!want && page.acctShown) {
            if (page.sub != "" && page.mode == "list") {
                page.removeAction(subscribeAction);
                page.removeAction(newPostAction);
            }
            if (page.user != "" && page.mode == "list") {
                page.removeAction(messageAction);
            }
            page.acctShown = false;
        }
        if (want && page.sub != "" && page.mode == "list" && !page.subKnown && page.aboutId == "" && engine.connected) {
            page.aboutId = engine.request("sub_about", {
                "name": page.sub
            });
        }
    }

    // A user's page: their posts or their comments.
    function showUser(what) {
        page.userView = what;
        page.setBase("/user/" + page.user + "/" + what, "");
        page.title = "u/" + page.user + (what == "comments" ? " · " + qsTr("comments") : "");
        page.kick();
    }

    // The tab is on show again (or this page is the top again): subscriptions that changed meanwhile.
    function shown() {
        if (page.subsStale && page.started && page.mode == "subs") {
            page.subsStale = false;
            page.kick();
        }
    }

    function onSubsMoved() {
        if (page.mode == "subs") {
            page.subsStale = true;
        }
    }

    function onTab(name) {
        if (name == "subs") {
            page.shown();
        }
    }

    // ---- taps --------------------------------------------------------------------------------

    // Something inside a row was tapped (its thumbnail, a link): a tap on the row may follow or
    // have come first, in no promised order. The row's own tap waits 80 ms for it, and is dropped
    // if it arrives within 150 ms after.
    function noteInner() {
        tapTimer.stop();
        page.held = null;
        page.innerAt = new Date().getTime();
    }

    function rowTapped(r) {
        if (new Date().getTime() - page.innerAt < 150) {
            return;
        }
        page.held = r;
        tapTimer.stop();
        tapTimer.start();
    }

    function tapSettled() {
        var r = page.held;
        page.held = null;
        if (r) {
            page.openRow(r);
        }
    }

    // ---- going somewhere ---------------------------------------------------------------------

    function openSub(name) {
        router.go("list", {
            "path": "/r/" + name + "/hot",
            "title": "r/" + name,
            "sub": name
        });
    }

    function openUser(name) {
        if (name == "" || name == "[deleted]") {
            return;
        }
        router.go("list", {
            "path": "/user/" + name + "/submitted",
            "title": "u/" + name,
            "user": name
        });
    }

    // The post's own content: the picture, the gallery, the video; else the post.
    function openContent(p) {
        if (p.kind == "image") {
            router.go("image", {
                "items": [{
                    "preview": p.preview,
                    "full": p.full,
                    "caption": "",
                    "link": p.url,
                    "media": ""
                }],
                "index": 0,
                "title": p.title
            });
        } else if (p.kind == "gallery" && p.gallery && p.gallery.length > 0) {
            router.go("image", {
                "items": p.gallery,
                "index": 0,
                "title": p.title
            });
        } else if ((p.kind == "video" || p.kind == "gif") && p.media != "") {
            router.go("video", {
                "media": p.media,
                "gif": p.kind == "gif",
                "title": p.title,
                "preview": page.thumbOf(p.preview)
            });
        } else {
            router.go("post", {
                "post": p
            });
        }
    }

    function openRow(r) {
        if (r.t == "post") {
            router.go("post", {
                "post": r.post
            });
        } else if (r.t == "comment") {
            router.go("post", {
                "postId": Fmt.bare(r.c.link_id),
                "comment": r.c.id,
                "context": 3
            });
        } else if (r.t == "sub") {
            page.openSub(r.name);
        } else if (r.t == "user") {
            page.openUser(r.name);
        } else if (r.t == "retry") {
            page.loadMore();
        }
    }

    // The long-press menu of a row, and the thumbnail's tap.
    function act(what, indexPath) {
        var r = rows.data(indexPath);
        var p = r.t == "post" ? r.post : r.c;
        var url = Fmt.permalinkUrl(p.permalink);
        if (what == "sub") {
            page.openSub(p.subreddit);
        } else if (what == "author") {
            page.openUser(p.author);
        } else if (what == "share") {
            opener.share(url);
        } else if (what == "copy") {
            opener.copy(url);
            notice.body = qsTr("Link copied");
            notice.show();
        } else if (what == "browser") {
            opener.openUrl(url);
        } else if (what == "content") {
            page.noteInner();
            page.openContent(p);
        } else if (what == "up") {
            page.voteRow(r, 1);
        } else if (what == "down") {
            page.voteRow(r, -1);
        } else if (what == "tapup" || what == "tapdown") {
            // The row's own arrows: the tap is theirs, not the row's; without an account it says so.
            page.noteInner();
            if (session.state != "in") {
                router.report("signed_out", "");
            } else if (!p.archived) {
                page.voteRow(r, what == "tapup" ? 1 : -1);
            }
        } else if (what == "save") {
            page.saveRow(r);
        } else if (what == "hide") {
            page.hideRow(r);
        } else if (what == "reply") {
            page.replyTo(r);
        } else if (what == "delete") {
            page.askDelete(r);
        }
    }

    function emptyText() {
        if (page.mode == "search") {
            return qsTr("No results.");
        }
        if (page.mode == "subs") {
            return qsTr("No subreddits found.");
        }
        return qsTr("Nothing here.");
    }

    // Called by main.qml when the page has been popped. One try each: a disconnect that throws
    // must not leave the others connected.
    function cleanup() {
        typeTimer.stop();
        tapTimer.stop();
        try {
            engine.reply.disconnect(page.onReply);
        } catch (e0) {
        }
        try {
            engine.connectedChanged.disconnect(page.onLink);
        } catch (e1) {
        }
        try {
            session.changed.disconnect(page.onSession);
        } catch (e2) {
        }
        try {
            thumbs.ready.disconnect(page.onThumb);
        } catch (e3) {
        }
        try {
            router.sheetDone.disconnect(page.onSheetDone);
        } catch (e4) {
        }
        try {
            router.removed.disconnect(page.onRemoved);
        } catch (e5) {
        }
        try {
            router.subsChanged.disconnect(page.onSubsMoved);
        } catch (e6) {
        }
        try {
            router.tabChanged.disconnect(page.onTab);
        } catch (e7) {
        }
    }

    onCreationCompleted: {
        page.ops = {};
        page.tag = "list" + new Date().getTime() + "." + Math.floor(Math.random() * 1000000);
        router.sheetDone.connect(page.onSheetDone);
        router.removed.connect(page.onRemoved);
        router.subsChanged.connect(page.onSubsMoved);
        router.tabChanged.connect(page.onTab);
        engine.reply.connect(page.onReply);
        engine.connectedChanged.connect(page.onLink);
        session.changed.connect(page.onSession);
        thumbs.ready.connect(page.onThumb);
        if (page.autoStart) {
            page.start();
        }
    }

    actions: [
        ActionItem {
            title: qsTr("Refresh")
            imageSource: "asset:///images/ic_refresh.png"
            ActionBar.placement: page.rootPage ? ActionBarPlacement.InOverflow : ActionBarPlacement.OnBar
            // R refreshes; not while a field has the keyboard, or the letter would be taken.
            enabled: !page.typing
            shortcuts: Shortcut {
                key: "r"
                enabled: !page.typing && !session.modal
            }
            onTriggered: {
                page.reload();
            }
        }
    ]

    Container {
        layout: StackLayout {
        }

        ConnectionBar {
        }
        Container {
            visible: page.fieldMode
            horizontalAlignment: HorizontalAlignment.Fill
            leftPadding: ui.du(1)
            rightPadding: ui.du(1)
            topPadding: ui.du(1)
            TextField {
                id: field
                hintText: page.mode == "subs" ? qsTr("Subreddit or search") : qsTr("Search Reddit")
                clearButtonVisible: true
                input.submitKey: SubmitKey.Search
                input.flags: TextInputFlag.AutoCapitalizationOff | TextInputFlag.AutoCorrectionOff | TextInputFlag.SpellCheckOff
                onTextChanging: {
                    page.typed(text);
                }
                input.onSubmitted: {
                    page.submitted(field.text);
                }
            }
        }
        // Search's kinds. In a Container that is shown or not: on the phone (0.1.0.6, the Q10,
        // 2026-11-21) the control's own `visible: false` left it on Home, under the title bar.
        Container {
            visible: page.mode == "search" && page.sub == ""
            horizontalAlignment: HorizontalAlignment.Fill
            topPadding: ui.du(1)
            SegmentedControl {
                Option {
                    text: qsTr("Posts")
                    value: "link"
                    selected: true
                }
                Option {
                    text: qsTr("Subreddits")
                    value: "sr"
                }
                Option {
                    text: qsTr("Users")
                    value: "user"
                }
                onSelectedValueChanged: {
                    page.searchType = selectedValue;
                    if (page.started && page.query != "") {
                        page.kick();
                    }
                }
            }
        }
        SetupNote {
            visible: page.needsSetup
        }
        ErrorNote {
            visible: !page.needsSetup && page.phase == "error"
            code: page.errorCode
            message: page.errorMessage
            onRetry: {
                page.kick();
            }
        }
        Label {
            visible: page.phase == "idle" && !page.needsSetup
            text: qsTr("Type what to look for, then press Enter.")
            textFormat: TextFormat.Plain
            multiline: true
            horizontalAlignment: HorizontalAlignment.Center
            topMargin: ui.du(4)
            textStyle.color: Color.create("#969696")
        }

        // The list (or the page's content) fills what is left; the spinner lies over it, in the middle.
        Container {
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            horizontalAlignment: HorizontalAlignment.Fill
            layout: DockLayout {
            }
            ListView {
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Fill
                id: list
                // What hide-on-scroll follows, where the page has it (Home): see PostPage's list.
                scrollRole: ScrollRole.Main
                visible: !page.needsSetup
                dataModel: ArrayDataModel {
                    id: rows
                }

                // The rows' long-press menus and thumbnails call these (list items cannot see this page's ids).
                function act(what, indexPath) {
                    page.act(what, indexPath);
                }
                function loadMore() {
                    page.loadMore();
                }
                // A link in a row's text: not also a tap on the row.
                function link(href) {
                    page.noteInner();
                    router.link(href);
                }

                function itemType(data, indexPath) {
                    return data.t;
                }

                listItemComponents: [
                    ListItemComponent {
                        type: "post"
                        PostRow {
                            item: ListItemData
                        }
                    },
                    ListItemComponent {
                        type: "comment"
                        ListComment {
                            item: ListItemData
                        }
                    },
                    ListItemComponent {
                        type: "sub"
                        SubRow {
                            item: ListItemData
                        }
                    },
                    ListItemComponent {
                        type: "user"
                        SubRow {
                            item: ListItemData
                        }
                    },
                    ListItemComponent {
                        type: "loading"
                        FooterRow {
                            kind: "loading"
                        }
                    },
                    ListItemComponent {
                        type: "retry"
                        FooterRow {
                            kind: "retry"
                        }
                    }
                ]

                onTriggered: {
                    page.rowTapped(dataModel.data(indexPath));
                }
            }
            ActivityIndicator {
                running: !page.needsSetup && (page.phase == "loading" || page.phase == "wait")
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: ui.du(8)
                preferredHeight: ui.du(8)
            }
            // Nothing to show: in the middle, like the spinner.
            Label {
                visible: page.phase == "empty" && !page.needsSetup
                text: page.emptyText()
                textFormat: TextFormat.Plain
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                textStyle.color: Color.create("#969696")
            }
        }
    }

    attachedObjects: [
        Timer {
            id: typeTimer
            singleShot: true
            interval: 400
            onTimeout: {
                page.applyQuery(field.text);
            }
        },
        ActionItem {
            id: sortAction
            title: qsTr("Sort")
            imageSource: "asset:///images/ic_sort.png"
            onTriggered: {
                page.chooseSort();
            }
        },
        Timer {
            id: tapTimer
            singleShot: true
            interval: 80
            onTimeout: {
                page.tapSettled();
            }
        },
        ActionItem {
            id: subscribeAction
            title: page.subscribed ? qsTr("Unsubscribe") : qsTr("Subscribe")
            imageSource: page.subscribed ? "asset:///images/ic_sub_remove.png" : "asset:///images/ic_sub_add.png"
            enabled: page.subKnown
            onTriggered: {
                page.toggleSub();
            }
        },
        ActionItem {
            id: newPostAction
            title: qsTr("New post")
            imageSource: "asset:///images/ic_newpost.png"
            onTriggered: {
                router.go("submit", {
                    "sub": page.sub
                });
            }
        },
        ActionItem {
            id: postsAction
            title: qsTr("Posts")
            imageSource: "asset:///images/ic_subs.png"
            enabled: page.userView != "submitted"
            onTriggered: {
                page.showUser("submitted");
            }
        },
        ActionItem {
            id: commentsAction
            title: qsTr("Comments")
            imageSource: "asset:///images/ic_reply.png"
            enabled: page.userView != "comments"
            onTriggered: {
                page.showUser("comments");
            }
        },
        ActionItem {
            id: userAboutAction
            title: qsTr("About")
            imageSource: "asset:///images/ic_info.png"
            onTriggered: {
                router.go("userabout", {
                    "name": page.user
                });
            }
        },
        ActionItem {
            id: messageAction
            title: qsTr("Send message")
            imageSource: "asset:///images/ic_send.png"
            onTriggered: {
                router.go("pm", {
                    "to": page.user
                });
            }
        },
        SystemDialog {
            id: deleteDialog
            title: qsTr("Delete this comment?")
            body: qsTr("It cannot be brought back.")
            confirmButton.label: qsTr("Delete")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection) {
                    page.confirmDelete();
                } else {
                    page.deleteName = "";
                }
            }
        },
        ActionItem {
            id: aboutAction
            title: qsTr("About")
            imageSource: "asset:///images/ic_info.png"
            onTriggered: {
                router.go("about", {
                    "name": page.sub
                });
            }
        },
        ActionItem {
            id: searchInAction
            title: qsTr("Search in r/%1").arg(page.sub)
            imageSource: "asset:///images/ic_search.png"
            onTriggered: {
                router.go("list", {
                    "mode": "search",
                    "path": "/r/" + page.sub + "/search",
                    "params": {
                        "restrict_sr": "1"
                    },
                    "title": qsTr("Search r/%1").arg(page.sub),
                    "sub": page.sub
                });
            }
        },
        SystemListDialog {
            id: sortDialog
            title: qsTr("Sort by")
            selectionMode: ListSelectionMode.Single
            confirmButton.label: qsTr("OK")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection && sortDialog.selectedIndices.length > 0) {
                    page.sortChosen(page.sortList[sortDialog.selectedIndices[0]]);
                }
            }
        },
        SystemListDialog {
            id: timeDialog
            title: qsTr("From")
            selectionMode: ListSelectionMode.Single
            confirmButton.label: qsTr("OK")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection && timeDialog.selectedIndices.length > 0) {
                    page.applySort(page.pendingSort, Fmt.TIMES[timeDialog.selectedIndices[0]]);
                }
            }
        },
        SystemToast {
            id: notice
            autoUpdateEnabled: true
        }
    ]
}
