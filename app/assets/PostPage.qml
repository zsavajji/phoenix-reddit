import bb.cascades 1.4
import bb.system 1.2
import phoenix 1.0
import "format.js" as Fmt

// A post and its comments: one list whose first row is the post (PostHead) and the rest the
// comments (CommentRow) and the places where more can be had (MoreRow). Opened from a row with
// `post` (shown at once, the engine then adds its text and the comments), or with `postId`
// (and, for a comment's thread, `comment` and `context`). Pushed by main.qml (router.go): the
// properties are set, then start() is called.
Page {
    id: page
    // The bar goes while the post scrolls down and comes back on a scroll up (the user, 2026-11-21).
    // It hides only over the content (Overlay: the SDK's Page docs); the "pad" row at the end of
    // the list keeps the last comment clear of it.
    actionBarVisibility: ChromeVisibility.Overlay
    actionBarAutoHideBehavior: ActionBarAutoHideBehavior.HideOnScroll
    property variant post
    property string postId: ""
    property string comment: ""
    property int context: 0
    property string sort: "confidence"

    property bool started: false
    property string phase: "wait"       // wait, ok, error
    property string errorCode: ""
    property string errorMessage: ""
    property string reqId: ""
    property bool loading: false
    property bool revealShown: false
    property variant moreReqs           // request id -> the More row's key
    property int now: 0
    property variant sorts: ["confidence", "top", "new", "controversial", "old", "qa"]

    // the account's writes
    property string tag: ""             // what the sheets' answers are matched by (router.sheetDone)
    property variant ops                // write request id -> what it was, to undo or finish
    property variant acts               // the account's actions now on the page, by name
    property string deleteName: ""      // what the Delete dialog is about (a comment's name; "" for the post)
    // a tap on a link in a comment and a tap on the comment can both arrive: see noteInner
    property real innerAt: 0
    property variant held

    function pid() {
        return page.post ? page.post.id : page.postId;
    }

    function postUrl() {
        return page.post ? Fmt.permalinkUrl(page.post.permalink) : "https://www.reddit.com/comments/" + page.postId;
    }

    // ---- the header row ----------------------------------------------------------------------

    function sortLabel(s) {
        if (s == "top") {
            return qsTr("Comments · Top");
        }
        if (s == "new") {
            return qsTr("Comments · New");
        }
        if (s == "controversial") {
            return qsTr("Comments · Controversial");
        }
        if (s == "old") {
            return qsTr("Comments · Old");
        }
        if (s == "qa") {
            return qsTr("Comments · Q&A");
        }
        return qsTr("Comments · Best");
    }

    function sortName(s) {
        return page.sortLabel(s).substring(11);
    }

    function pictureOf(p) {
        if (p.kind == "gallery" && p.gallery && p.gallery.length > 0) {
            return p.gallery[0].preview;
        }
        return p.preview;
    }

    function makeHead(p) {
        var pic = page.pictureOf(p);
        var picUrl = pic && pic.url ? pic.url : "";
        var kind = p.kind;
        var shown = kind == "image" || kind == "gallery" || kind == "video" || kind == "gif" || (kind == "link" && picUrl != "");
        var meta = ["r/" + p.subreddit, "u/" + p.author, Fmt.age(p.created, page.now)];
        if (p.edited) {
            meta.push(qsTr("edited"));
        }
        if (p.crosspost_from) {
            meta.push(qsTr("crosspost from r/%1").arg(p.crosspost_from));
        }
        var stats = [];
        if (p.ratio > 0) {
            stats.push(qsTr("%1% upvoted").arg(Math.round(p.ratio * 100)));
        }
        stats.push(qsTr("%1 comments").arg(Fmt.count(p.comments)));
        var badge = "";
        if (kind == "gallery" && p.gallery) {
            badge = qsTr("1 / %1").arg(p.gallery.length);
        } else if ((kind == "video" || kind == "gif") && p.duration_s > 0) {
            badge = Fmt.duration(p.duration_s);
        } else if (kind == "gif") {
            badge = qsTr("GIF");
        }
        var polls = [];
        if (kind == "poll" && p.poll) {
            var o = p.poll.options ? p.poll.options : [];
            for (var i = 0; i < o.length && i < 6; i ++) {
                polls.push({
                    "text": o[i].text,
                    "votes": o[i].votes,
                    "pct": o[i].votes >= 0 ? Fmt.percent(o[i].votes, p.poll.total) : 0
                });
            }
            if (p.poll.total > 0 && p.poll.options && p.poll.options[0].votes >= 0) {
                stats.push(qsTr("%1 votes").arg(Fmt.count(p.poll.total)));
            }
        }
        var ratio = pic && pic.w > 0 && pic.h > 0 ? pic.h / pic.w : 0.6;
        return {
            "t": "head",
            "post": p,
            "meta": meta.join(" · "),
            "points": p.score_hidden ? qsTr("score hidden") : qsTr("%1 points").arg(Fmt.count(p.score)),
            "stats": " · " + stats.join(" · "),
            "flair": Fmt.truncate(p.flair, 30),
            "hasPicture": shown,
            "previewUrl": shown ? picUrl : "",
            "previewFile": shown && picUrl != "" ? thumbs.file(picUrl) : "",
            "ratio": ratio,
            "playable": kind == "video" || kind == "gif",
            "badge": badge,
            "caption": "",
            "html": p.text ? p.text : "",
            "snippet": p.snippet ? p.snippet : "",
            "polls": polls,
            "single": page.comment != "",
            "sortLabel": page.sortLabel(page.sort),
            "loading": page.loading
        };
    }

    // The header again (a picture arrived, the text came, the sort or the loading changed).
    function refreshHead() {
        if (rows.isEmpty() || rows.value(0).t != "head") {
            return;
        }
        rows.replace(0, page.makeHead(page.post));
    }

    // ---- comments ----------------------------------------------------------------------------

    function commentRow(c) {
        var color = "#B0B0B0";
        if (c.distinguished == "moderator") {
            color = "#3DDC84";
        } else if (c.distinguished == "admin") {
            color = "#FF5050";
        } else if (c.author == "[deleted]") {
            color = "#808080";
        } else if (c.op) {
            color = "#FF6A1A";
        }
        var info = [Fmt.age(c.created, page.now)];
        if (c.edited) {
            info.push(qsTr("edited"));
        }
        if (c.stickied) {
            info.push(qsTr("pinned"));
        }
        if (c.saved) {
            info.push(qsTr("saved"));
        }
        var open = !(page.post && (page.post.locked || page.post.archived));
        return {
            "t": "comment",
            "c": c,
            "depth": c.depth,
            "authorColor": color,
            "op": c.op && c.distinguished == "",
            "points": c.score_hidden ? qsTr("score hidden") : qsTr("%1 points").arg(Fmt.count(c.score)),
            "info": " · " + info.join(" · "),
            "canVote": !(page.post && page.post.archived),
            "canReply": open && !c.locked,
            "canEdit": c.mine && c.body_md ? true : false,
            "canDelete": c.mine ? true : false,
            "flair": Fmt.truncate(c.flair, 24),
            "folded": false,
            "spoiler": Fmt.hasSpoiler(c.body),
            "foldStart": c.collapsed ? true : false,
            "hidden": [],
            "hiddenCount": 0
        };
    }

    function moreRow(m, text) {
        return {
            "t": "more",
            "m": m,
            "depth": m.depth,
            "busy": false,
            "text": text ? text : (m.count > 0 ? qsTr("Load %1 more replies").arg(m.count) : qsTr("Continue this thread"))
        };
    }

    function thingRows(list) {
        var out = [];
        for (var i = 0; i < list.length; i ++) {
            if (list[i].t == "comment") {
                out.push(page.commentRow(list[i]));
            } else if (list[i].t == "more") {
                out.push(page.moreRow(list[i], ""));
            }
        }
        return out;
    }

    // The rows beneath row i (deeper than it) leave the list and wait on the row itself.
    function foldAt(i) {
        var r = rows.value(i);
        var hidden = [];
        var j = i + 1;
        while (j < rows.size()) {
            var n = rows.value(j);
            if (n.depth <= r.depth) {
                break;
            }
            hidden.push(n);
            j ++;
        }
        for (var k = j - 1; k > i; k --) {
            rows.removeAt(k);
        }
        var count = 0;
        for (var h = 0; h < hidden.length; h ++) {
            if (hidden[h].t == "comment") {
                count ++;
            }
        }
        r.folded = true;
        r.hidden = hidden;
        r.hiddenCount = count;
        rows.replace(i, r);
    }

    function unfoldAt(i) {
        var r = rows.value(i);
        var hidden = r.hidden;
        r.folded = false;
        r.hidden = [];
        r.hiddenCount = 0;
        rows.replace(i, r);
        for (var k = 0; k < hidden.length; k ++) {
            rows.insert(i + 1 + k, hidden[k]);
        }
    }

    // Comments that Reddit folds by default start folded; from the end, so that a folded child is
    // already on its parent when the parent folds.
    function foldStarting() {
        for (var i = rows.size() - 1; i > 0; i --) {
            var r = rows.value(i);
            if (r.t == "comment" && r.foldStart) {
                page.foldAt(i);
            }
        }
    }

    function moreKey(m) {
        return m.parent + "|" + (m.children && m.children.length > 0 ? m.children[0] : "");
    }

    function findMore(key) {
        for (var i = 0; i < rows.size(); i ++) {
            var r = rows.value(i);
            if (r.t == "more" && page.moreKey(r.m) == key) {
                return i;
            }
        }
        return -1;
    }

    function tapRow(i) {
        var r = rows.value(i);
        if (r.t == "comment") {
            if (r.folded) {
                page.unfoldAt(i);
            } else {
                page.foldAt(i);
            }
        } else if (r.t == "more") {
            page.openMore(i, r);
        }
    }

    function openMore(i, r) {
        if (r.busy) {
            return;
        }
        var m = r.m;
        if (m.count == 0 && (!m.children || m.children.length == 0)) {
            router.go("post", {
                "postId": page.pid(),
                "comment": Fmt.bare(m.parent),
                "context": 0
            });
            return;
        }
        var id = engine.request("more", {
            "link": page.post ? page.post.name : "t3_" + page.postId,
            "children": m.children.slice(0, 100),
            "sort": page.sort
        });
        if (id == "") {
            notice.body = qsTr("The engine is not connected.");
            notice.show();
            return;
        }
        var reqs = page.moreReqs;
        reqs[id] = page.moreKey(m);
        page.moreReqs = reqs;
        r.busy = true;
        rows.replace(i, r);
    }

    function moreDone(id, ok, result, code, message) {
        var key = page.moreReqs[id];
        var reqs = page.moreReqs;
        delete reqs[id];
        page.moreReqs = reqs;
        var i = page.findMore(key);
        if (!ok) {
            if (i >= 0) {
                var r = rows.value(i);
                r.busy = false;
                rows.replace(i, r);
            }
            notice.body = code == "reddit" && message ? message : qsTr("Could not load more replies.");
            notice.show();
            return;
        }
        if (i < 0) {
            return;     // folded away meanwhile: its parent keeps the row as it was
        }
        var m = rows.value(i).m;
        var made = page.thingRows(Fmt.rebase(result.comments ? result.comments : [], m.depth));
        // What was not asked (a hundred at a time) stays as a More row.
        if (m.children && m.children.length > 100) {
            var rest = m.children.slice(100);
            made.push(page.moreRow({
                "t": "more",
                "parent": m.parent,
                "depth": m.depth,
                "count": rest.length,
                "children": rest
            }, ""));
        }
        rows.removeAt(i);
        for (var k = 0; k < made.length; k ++) {
            rows.insert(i + k, made[k]);
        }
        page.syncReveal();
    }

    // ---- loading -----------------------------------------------------------------------------

    function load() {
        page.reqId = "";
        page.moreReqs = {};
        page.now = Math.floor(new Date().getTime() / 1000);
        page.errorCode = "";
        page.loading = true;
        if (page.post) {
            // What the row already knew, at once; the comments follow.
            rows.clear();
            rows.append(page.makeHead(page.post));
            page.phase = "ok";
        } else {
            rows.clear();
            page.phase = "wait";
        }
        var fields = {
            "id": page.pid(),
            "sort": page.sort
        };
        if (page.comment != "") {
            fields.comment = page.comment;
            fields.context = page.context;
        }
        page.reqId = engine.request("post", fields);
        if (page.reqId == "") {
            page.loading = false;
            page.fail("disconnected", "");
        }
    }

    function fail(code, message) {
        page.errorCode = code;
        page.errorMessage = message ? message : "";
        if (rows.isEmpty()) {
            page.phase = "error";
        } else {
            page.refreshHead();
            notice.body = code == "reddit" && message ? message : qsTr("The comments could not be loaded.");
            notice.show();
        }
    }

    function start() {
        if (page.started) {
            return;
        }
        page.started = true;
        page.syncAccount();
        page.load();
    }

    function onReply(id, ok, result, code, message) {
        if (id == "") {
            return;
        }
        if (page.ops && page.ops[id] !== undefined) {
            page.opDone(id, ok, code, message);
            return;
        }
        if (page.moreReqs && page.moreReqs[id] !== undefined) {
            page.moreDone(id, ok, result, code, message);
            return;
        }
        if (id != page.reqId) {
            return;
        }
        page.reqId = "";
        page.loading = false;
        if (!ok) {
            page.fail(code, message);
            return;
        }
        page.post = result.post;
        // The head already on show (load() leaves just it) is drawn again in place, not cleared:
        // a clear takes the list back to the top under a finger that was scrolling.
        if (rows.size() == 1 && rows.value(0).t == "head") {
            page.refreshHead();
        } else {
            rows.clear();
            rows.append(page.makeHead(result.post));
        }
        var made = page.thingRows(result.comments ? result.comments : []);
        if (made.length > 0) {
            rows.append(made);
        }
        // Room under the last comment for the bar, which lies over the list. Depth -1: no fold
        // takes it in, and nothing is put after it (new comments go under the head or their parent).
        rows.append({
            "t": "pad",
            "depth": -1
        });
        page.foldStarting();
        page.phase = "ok";
        page.syncReveal();
        page.syncAccount();
    }

    function onLink() {
        if (engine.connected && page.started && page.errorCode == "disconnected") {
            page.load();
        }
    }

    // The post's own picture has arrived.
    function onThumb(url, file) {
        if (!rows.isEmpty() && rows.value(0).t == "head" && rows.value(0).previewUrl == url) {
            page.refreshHead();
        }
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
            }
            router.report(code, message);
            return;
        }
        if (info.kind == "hide") {
            page.setThing(info.name, {
                "hidden": info.on
            });
            if (info.on) {
                router.gone(info.name);
            }
        } else if (info.kind == "delete") {
            router.gone(info.name);
            if (info.post) {
                router.pop(page.tag);
            } else {
                var i = page.findName(info.name);
                if (i >= 0) {
                    rows.removeAt(i);
                }
            }
        }
    }

    function findName(name) {
        for (var i = 1; i < rows.size(); i ++) {
            var r = rows.value(i);
            if (r.t == "comment" && r.c.name == name) {
                return i;
            }
        }
        return -1;
    }

    // The comment row at i drawn again from c, its fold kept.
    function redrawComment(i, c) {
        var old = rows.value(i);
        var n = page.commentRow(c);
        n.folded = old.folded;
        n.hidden = old.hidden;
        n.hiddenCount = old.hiddenCount;
        rows.replace(i, n);
    }

    // Changes fields of the post, or of the comment, called `name`, and draws it again.
    function setThing(name, changes) {
        var k;
        if (page.post && page.post.name == name) {
            var p = page.post;
            for (k in changes) {
                p[k] = changes[k];
            }
            page.post = p;
            page.refreshHead();
            return;
        }
        var i = page.findName(name);
        if (i < 0) {
            return;
        }
        var c = rows.value(i).c;
        for (k in changes) {
            c[k] = changes[k];
        }
        page.redrawComment(i, c);
    }

    // A vote on the post or on a comment (th: the thing itself): the same direction again clears it.
    function voteThing(th, dir) {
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

    function saveThing(th) {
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

    function hidePost() {
        var on = !page.post.hidden;
        page.write("hide", {
            "name": page.post.name,
            "on": on
        }, {
            "kind": "hide",
            "name": page.post.name,
            "on": on
        });
    }

    function askDeletePost() {
        page.deleteName = "";
        deleteDialog.title = qsTr("Delete this post?");
        deleteDialog.show();
    }

    function confirmDelete() {
        if (page.deleteName != "") {
            page.write("delete", {
                "name": page.deleteName
            }, {
                "kind": "delete",
                "name": page.deleteName,
                "post": false
            });
            page.deleteName = "";
        } else if (page.post) {
            page.write("delete", {
                "name": page.post.name
            }, {
                "kind": "delete",
                "name": page.post.name,
                "post": true
            });
        }
    }

    // The comment sheet: kind "comment" (on the post), "reply", "edit", "editpost".
    function openCompose(kind, target, author, quote, initial) {
        router.go("compose", {
            "tag": page.tag,
            "kind": kind,
            "target": target,
            "quoteAuthor": author,
            "quoteText": quote,
            "initial": initial
        });
    }

    function commentOnPost() {
        var p = page.post;
        if (p) {
            page.openCompose("comment", p.name, "u/" + p.author, Fmt.truncate(p.title, 240), "");
        }
    }

    function editPost() {
        var p = page.post;
        if (p) {
            page.openCompose("editpost", p.name, "", "", p.text_md);
        }
    }

    // A new comment: top-level ones go under the header, a reply right after its parent, one deeper.
    function insertComment(c, parentName) {
        var at = 1;
        var depth = 0;
        if (parentName) {
            var i = page.findName(parentName);
            if (i < 0) {
                return;
            }
            if (rows.value(i).folded) {
                page.unfoldAt(i);
            }
            at = i + 1;
            depth = rows.value(i).c.depth + 1;
        }
        c.depth = depth;
        rows.insert(at, page.commentRow(c));
        var p = page.post;
        if (p) {
            p.comments = p.comments + 1;
            page.post = p;
            page.refreshHead();
        }
        list.scrollToItem([at], ScrollAnimation.Smooth);
    }

    // What a comment sheet sent: placed in the page.
    function onSheetDone(tag, result) {
        if (tag != page.tag) {
            return;
        }
        if ((result.kind == "comment" || result.kind == "reply") && result.comment) {
            page.insertComment(result.comment, result.kind == "reply" ? result.target : "");
        } else if (result.kind == "edit" && result.comment) {
            var i = page.findName(result.target);
            if (i >= 0) {
                var c = rows.value(i).c;
                c.body = result.comment.body;
                c.body_md = result.comment.body_md ? result.comment.body_md : "";
                c.edited = true;
                page.redrawComment(i, c);
                page.syncReveal();
            }
        } else if (result.kind == "editpost" && result.post && page.post) {
            var p = page.post;
            p.text = result.post.text;
            p.text_md = result.post.text_md ? result.post.text_md : "";
            p.edited = true;
            page.post = p;
            page.refreshHead();
            page.syncReveal();
        }
    }

    // The account's actions are on the page while signed in and the post is known (an action cannot
    // be hidden: it is added and taken away); Edit and Delete only for the account's own post.
    function present(name, action, want, placement) {
        var a = page.acts;
        if (want && !a[name]) {
            page.addAction(action, placement);
            a[name] = true;
        } else if (!want && a[name]) {
            page.removeAction(action);
            a[name] = false;
        }
        page.acts = a;
    }

    // A guest's tap on what an account does: the question to sign in is asked, and true comes back.
    function asGuest() {
        if (session.state == "in") {
            return false;
        }
        router.report("signed_out", "");
        return true;
    }

    function syncAccount() {
        var on = session.state == "in" && page.post != undefined;
        var mine = on && page.post.mine ? true : false;
        // The votes and Comment are there for a guest too: a tap then asks to sign in (the user,
        // 2026-11-21). The rest shows only with an account.
        var seen = (session.state == "in" || session.state == "anon") && page.post != undefined;
        page.present("up", upAction, seen, ActionBarPlacement.OnBar);
        page.present("down", downAction, seen, ActionBarPlacement.OnBar);
        page.present("comment", commentAction, seen, ActionBarPlacement.OnBar);
        page.present("save", saveAction, on, ActionBarPlacement.InOverflow);
        page.present("hide", hideAction, on, ActionBarPlacement.InOverflow);
        page.present("edit", editAction, mine && page.post.kind == "self" && page.post.text_md, ActionBarPlacement.InOverflow);
        page.present("delete", deleteAction, mine, ActionBarPlacement.InOverflow);
    }

    // ---- taps --------------------------------------------------------------------------------

    // Something inside a row (a link in a comment) was tapped: a tap on the row, which folds the
    // comment, may follow or have come first, in no promised order. The row's own tap waits 80 ms
    // for it, and is dropped if it arrives within 150 ms after.
    function noteInner() {
        tapTimer.stop();
        page.held = null;
        page.innerAt = new Date().getTime();
    }

    function rowKey(r) {
        return r.t == "comment" ? r.c.name : (r.t == "more" ? page.moreKey(r.m) : r.t);
    }

    function rowTapped(i) {
        if (new Date().getTime() - page.innerAt < 150) {
            return;
        }
        page.held = {
            "i": i,
            "key": page.rowKey(rows.value(i))
        };
        tapTimer.stop();
        tapTimer.start();
    }

    function tapSettled() {
        var h = page.held;
        page.held = null;
        // The list may have moved in the 80 ms: only the row that was tapped.
        if (h && h.i < rows.size() && page.rowKey(rows.value(h.i)) == h.key) {
            page.tapRow(h.i);
        }
    }

    // ---- sort and the rest -------------------------------------------------------------------

    function chooseSort() {
        sortDialog.clearList();
        for (var i = 0; i < page.sorts.length; i ++) {
            sortDialog.appendItem(page.sortName(page.sorts[i]), true, page.sorts[i] == page.sort);
        }
        sortDialog.show();
    }

    function viewAll() {
        router.go("post", {
            "postId": page.pid()
        });
    }

    // The post's picture, gallery or video; else its link.
    function openContent() {
        var p = page.post;
        if (!p) {
            return;
        }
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
                "preview": p.preview && p.preview.url ? p.preview.url : ""
            });
        } else if (p.kind == "link") {
            router.link(p.url);
        }
    }

    function openSub() {
        if (page.post) {
            router.go("list", {
                "path": "/r/" + page.post.subreddit + "/hot",
                "title": "r/" + page.post.subreddit,
                "sub": page.post.subreddit
            });
        }
    }

    function openUser(name) {
        if (name && name != "[deleted]") {
            router.go("list", {
                "path": "/user/" + name + "/submitted",
                "title": "u/" + name
            });
        }
    }

    // The long-press menu of a comment.
    function act(what, indexPath) {
        var r = rows.data(indexPath);
        if (r.t != "comment") {
            return;
        }
        if (what == "copy") {
            opener.copy(Fmt.stripHtml(r.c.body));
            notice.body = qsTr("Text copied");
            notice.show();
        } else if (what == "share") {
            opener.share(Fmt.permalinkUrl(r.c.permalink));
        } else if (what == "author") {
            page.openUser(r.c.author);
        } else if (what == "reveal") {
            var i = indexPath[0];
            r.c.body = Fmt.reveal(r.c.body);
            r.spoiler = false;
            rows.replace(i, r);
            page.syncReveal();
        } else if (what == "up") {
            page.voteThing(r.c, 1);
        } else if (what == "down") {
            page.voteThing(r.c, -1);
        } else if (what == "save") {
            page.saveThing(r.c);
        } else if (what == "reply") {
            page.openCompose("reply", r.c.name, "u/" + r.c.author, Fmt.firstLines(Fmt.stripHtml(r.c.body), 3, 240), "");
        } else if (what == "edit") {
            page.openCompose("edit", r.c.name, "", "", r.c.body_md);
        } else if (what == "delete") {
            page.deleteName = r.c.name;
            deleteDialog.title = qsTr("Delete this comment?");
            deleteDialog.show();
        }
    }

    // Whether anything on the page (the post's text, a comment on show) has a veiled spoiler.
    function anySpoiler() {
        if (page.post && Fmt.hasSpoiler(page.post.text)) {
            return true;
        }
        for (var i = 1; i < rows.size(); i ++) {
            if (rows.value(i).spoiler) {
                return true;
            }
        }
        return false;
    }

    // The page action is there only while there is something to reveal.
    function syncReveal() {
        var want = page.anySpoiler();
        if (want && !page.revealShown) {
            page.addAction(revealAction, ActionBarPlacement.InOverflow);
            page.revealShown = true;
        } else if (!want && page.revealShown) {
            page.removeAction(revealAction);
            page.revealShown = false;
        }
    }

    function revealAll() {
        if (page.post && Fmt.hasSpoiler(page.post.text)) {
            var pp = page.post;
            pp.text = Fmt.reveal(pp.text);
            page.post = pp;
            page.refreshHead();
        }
        for (var i = 1; i < rows.size(); i ++) {
            var r = rows.value(i);
            if (r.spoiler) {
                r.c.body = Fmt.reveal(r.c.body);
                r.spoiler = false;
                rows.replace(i, r);
            }
        }
        page.syncReveal();
    }

    // Called by main.qml when the page has been popped.
    function cleanup() {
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
            thumbs.ready.disconnect(page.onThumb);
        } catch (e2) {
        }
        try {
            session.changed.disconnect(page.syncAccount);
        } catch (e3) {
        }
        try {
            router.sheetDone.disconnect(page.onSheetDone);
        } catch (e4) {
        }
    }

    onCreationCompleted: {
        page.ops = {};
        page.acts = {};
        page.tag = "post" + new Date().getTime() + "." + Math.floor(Math.random() * 1000000);
        engine.reply.connect(page.onReply);
        engine.connectedChanged.connect(page.onLink);
        thumbs.ready.connect(page.onThumb);
        session.changed.connect(page.syncAccount);
        router.sheetDone.connect(page.onSheetDone);
    }

    titleBar: TitleBar {
        title: page.post ? "r/" + page.post.subreddit : qsTr("Post")
    }

    actions: [
        // No letter key: R comments (the account's actions below).
        ActionItem {
            title: qsTr("Refresh")
            imageSource: "asset:///images/ic_refresh.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                page.load();
            }
        },
        ActionItem {
            title: qsTr("Sort")
            imageSource: "asset:///images/ic_sort.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: {
                page.chooseSort();
            }
        },
        ActionItem {
            title: qsTr("Share")
            imageSource: "asset:///images/ic_share.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                opener.share(page.postUrl());
            }
        },
        ActionItem {
            title: qsTr("Open in browser")
            imageSource: "asset:///images/ic_open.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                opener.openUrl(page.postUrl());
            }
        },
        ActionItem {
            title: qsTr("Open subreddit")
            imageSource: "asset:///images/ic_subs.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: page.post != undefined
            onTriggered: {
                page.openSub();
            }
        },
        ActionItem {
            title: qsTr("Open author")
            imageSource: "asset:///images/ic_user.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: page.post != undefined
            onTriggered: {
                page.openUser(page.post.author);
            }
        }
    ]

    Container {
        layout: StackLayout {
        }

        ConnectionBar {
        }
        ErrorNote {
            visible: page.phase == "error"
            code: page.errorCode
            message: page.errorMessage
            onRetry: {
                page.load();
            }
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
                // What the bar's hide-on-scroll follows: by default the page picks a scroller
                // itself, and this list (hidden until the post has come) was not picked.
                scrollRole: ScrollRole.Main
                visible: page.phase == "ok"
                dataModel: ArrayDataModel {
                    id: rows
                }

                // The rows call these (list items cannot see this page's ids).
                function act(what, indexPath) {
                    page.act(what, indexPath);
                }
                function openContent() {
                    page.openContent();
                }
                // A link in a comment: not also a tap on the comment (see noteInner).
                function link(href) {
                    page.noteInner();
                    router.link(href);
                }
                function sortTap() {
                    page.chooseSort();
                }
                function viewAll() {
                    page.viewAll();
                }

                function itemType(data, indexPath) {
                    return data.t;
                }

                listItemComponents: [
                    ListItemComponent {
                        type: "head"
                        PostHead {
                            item: ListItemData
                        }
                    },
                    ListItemComponent {
                        type: "comment"
                        CommentRow {
                            item: ListItemData
                        }
                    },
                    ListItemComponent {
                        type: "more"
                        MoreRow {
                            item: ListItemData
                        }
                    },
                    // The bar's height (12 du on the Q10), empty.
                    ListItemComponent {
                        type: "pad"
                        CustomListItem {
                            highlightAppearance: HighlightAppearance.None
                            navigation.focusPolicy: NavigationFocusPolicy.NotFocusable
                            dividerVisible: false
                            Container {
                                preferredHeight: ui.du(12)
                            }
                        }
                    }
                ]

                onTriggered: {
                    page.rowTapped(indexPath[0]);
                }
            }
            ActivityIndicator {
                running: page.phase == "wait"
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: ui.du(8)
                preferredHeight: ui.du(8)
            }
        }
    }

    attachedObjects: [
        Timer {
            id: tapTimer
            singleShot: true
            interval: 80
            onTimeout: {
                page.tapSettled();
            }
        },
        // The account's actions: added to the page by syncAccount while signed in.
        ActionItem {
            id: upAction
            title: page.post && page.post.likes == 1 ? qsTr("Clear upvote") : qsTr("Upvote")
            // Filled when given, empty when not.
            imageSource: page.post && page.post.likes == 1 ? "asset:///images/ic_up.png" : "asset:///images/ic_up_outline.png"
            enabled: !(page.post && page.post.archived)
            shortcuts: Shortcut {
                key: "u"
                enabled: !session.modal
            }
            onTriggered: {
                if (page.asGuest()) {
                    return;
                }
                page.voteThing(page.post, 1);
            }
        },
        ActionItem {
            id: downAction
            title: page.post && page.post.likes == -1 ? qsTr("Clear downvote") : qsTr("Downvote")
            imageSource: page.post && page.post.likes == -1 ? "asset:///images/ic_down.png" : "asset:///images/ic_down_outline.png"
            enabled: !(page.post && page.post.archived)
            shortcuts: Shortcut {
                key: "d"
                enabled: !session.modal
            }
            onTriggered: {
                if (page.asGuest()) {
                    return;
                }
                page.voteThing(page.post, -1);
            }
        },
        ActionItem {
            id: commentAction
            title: qsTr("Comment")
            imageSource: "asset:///images/ic_reply.png"
            enabled: !(page.post && (page.post.locked || page.post.archived))
            shortcuts: [
                Shortcut {
                    key: "c"
                    enabled: !session.modal
                },
                Shortcut {
                    key: "r"
                    enabled: !session.modal
                }
            ]
            onTriggered: {
                if (page.asGuest()) {
                    return;
                }
                page.commentOnPost();
            }
        },
        ActionItem {
            id: saveAction
            title: page.post && page.post.saved ? qsTr("Unsave") : qsTr("Save")
            imageSource: "asset:///images/ic_bookmark.png"
            shortcuts: Shortcut {
                key: "s"
                enabled: !session.modal
            }
            onTriggered: {
                page.saveThing(page.post);
            }
        },
        ActionItem {
            id: hideAction
            title: page.post && page.post.hidden ? qsTr("Unhide") : qsTr("Hide")
            imageSource: "asset:///images/ic_hide.png"
            onTriggered: {
                page.hidePost();
            }
        },
        ActionItem {
            id: editAction
            title: qsTr("Edit")
            imageSource: "asset:///images/ic_edit.png"
            onTriggered: {
                page.editPost();
            }
        },
        ActionItem {
            id: deleteAction
            title: qsTr("Delete")
            imageSource: "asset:///images/ic_delete.png"
            onTriggered: {
                page.askDeletePost();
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
            id: revealAction
            title: qsTr("Reveal spoilers")
            imageSource: "asset:///images/ic_info.png"
            onTriggered: {
                page.revealAll();
            }
        },
        SystemListDialog {
            id: sortDialog
            title: qsTr("Sort comments by")
            selectionMode: ListSelectionMode.Single
            confirmButton.label: qsTr("OK")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection && sortDialog.selectedIndices.length > 0) {
                    var s = page.sorts[sortDialog.selectedIndices[0]];
                    if (s != page.sort) {
                        page.sort = s;
                        page.load();
                    }
                }
            }
        },
        SystemToast {
            id: notice
            autoUpdateEnabled: true
        }
    ]
}
