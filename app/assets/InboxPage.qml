import bb.cascades 1.4
import phoenix 1.0
import "format.js" as Fmt

// The Inbox: `listing` on /message/inbox, /message/unread or /message/sent (a segmented title: All,
// Unread, Sent), paged by `after`. The rows are MsgRow. A tap marks the message read (`read`, at once
// on screen, put back if it fails) and opens what it is about: the post or comment for a reply or
// a mention (router.link on its context), MessagePage for a message. Long-press: Mark read or
// unread, Open author. Page actions: Mark all read, Refresh. After marking, the session asks `me`
// again so that the tab's count follows. Pushed by main.qml (router.go) with no properties, then
// start().
Page {
    id: page
    property bool started: false
    property string view: "inbox"       // inbox, unread, sent
    property string phase: "wait"       // wait, loading, ok, empty, error
    property string errorCode: ""
    property string errorMessage: ""
    property string reqId: ""
    property string moreId: ""
    property string after: ""
    property int now: 0
    property variant ops                // write request id -> what it was
    // a tap on a link in a body and a tap on the row can both arrive: see noteInner
    property real innerAt: 0
    property variant held

    titleBar: TitleBar {
        id: bar
        kind: TitleBarKind.Segmented
        title: qsTr("Inbox")
        options: [
            Option {
                text: qsTr("All")
                value: "inbox"
            },
            Option {
                text: qsTr("Unread")
                value: "unread"
            },
            Option {
                text: qsTr("Sent")
                value: "sent"
            }
        ]
        onSelectedIndexChanged: {
            page.viewChosen(bar.selectedIndex);
        }
    }

    // ---- what comes back ---------------------------------------------------------------------

    function msgRow(m) {
        var age = Fmt.age(m.created, page.now);
        var title = "";
        var meta = "";
        if (page.view == "sent") {
            title = m.subject ? m.subject : qsTr("(no subject)");
            meta = qsTr("to u/%1").arg(m.dest) + " · " + age;
        } else if (m.kind == "message") {
            title = m.subject ? m.subject : qsTr("(no subject)");
            meta = "u/" + m.author + " · " + age;
        } else if (m.kind == "mention") {
            title = qsTr("u/%1 mentioned you in r/%2 — %3").arg(m.author).arg(m.subreddit).arg(m.link_title);
            meta = age;
        } else {
            title = qsTr("u/%1 replied in r/%2 — %3").arg(m.author).arg(m.subreddit).arg(m.link_title);
            meta = age;
        }
        return {
            "t": "msg",
            "m": m,
            "title": title,
            "meta": meta,
            "unread": page.view != "sent" && m["new"] ? true : false
        };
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
            if (items[i].t == "msg") {
                made.push(page.msgRow(items[i]));
            }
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
            // The newest received message now on screen: the check need not tell of it.
            if (page.view != "sent" && made.length > 0) {
                var newest = 0;
                for (var j = 0; j < made.length; j ++) {
                    newest = Math.max(newest, made[j].m.created);
                }
                checker.seen(newest);
            }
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

    function spec(afterToken) {
        var s = {
            "path": "/message/" + page.view
        };
        if (afterToken != "") {
            s.after = afterToken;
        }
        return s;
    }

    // The last row came into view (or was tapped after a failure): the next page.
    function loadMore() {
        if (page.moreId != "" || page.reqId != "" || page.after == "") {
            return;
        }
        page.moreId = engine.request("listing", page.spec(page.after));
        var last = rows.size() - 1;
        if (page.moreId == "") {
            page.moreFailed();
        } else if (last >= 0 && rows.value(last).t == "retry") {
            rows.replace(last, {
                "t": "loading"
            });
        }
    }

    // ---- loading -----------------------------------------------------------------------------

    function load() {
        checker.clear();
        page.reqId = "";
        page.moreId = "";
        rows.clear();
        page.after = "";
        page.now = Math.floor(new Date().getTime() / 1000);
        page.phase = "loading";
        page.errorCode = "";
        page.reqId = engine.request("listing", page.spec(""));
        if (page.reqId == "") {
            page.fail("disconnected", "");
        }
    }

    function start() {
        if (page.started) {
            return;
        }
        page.started = true;
        page.load();
    }

    function viewChosen(i) {
        var v = i == 1 ? "unread" : (i == 2 ? "sent" : "inbox");
        if (!page.started || v == page.view) {
            return;
        }
        page.view = v;
        page.load();
    }

    // The engine is back after a drop: what failed for that is asked again.
    function onLink() {
        if (engine.connected && page.started && page.phase == "error" && page.errorCode == "disconnected") {
            page.load();
        }
    }

    // ---- writes ------------------------------------------------------------------------------

    function write(fields, info) {
        var id = engine.request("read", fields);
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
            if (info.kind == "read") {
                page.setNew(info.name, !info.on);
            }
            router.report(code, message);
            return;
        }
        if (info.kind == "all") {
            for (var i = 0; i < rows.size(); i ++) {
                var r = rows.value(i);
                if (r.t == "msg" && r.unread) {
                    r.unread = false;
                    r.m["new"] = false;
                    rows.replace(i, r);
                }
            }
        }
        session.refreshMe();
    }

    function findName(name) {
        for (var i = 0; i < rows.size(); i ++) {
            var r = rows.value(i);
            if (r.t == "msg" && r.m.name == name) {
                return i;
            }
        }
        return -1;
    }

    function setNew(name, unread) {
        var i = page.findName(name);
        if (i < 0) {
            return;
        }
        var r = rows.value(i);
        r.unread = unread;
        r.m["new"] = unread;
        rows.replace(i, r);
    }

    // Marks one message read or unread: on screen at once, put back if Reddit refuses.
    function mark(m, on) {
        if (page.write({
            "names": [m.name],
            "on": on
        }, {
            "kind": "read",
            "name": m.name,
            "on": on
        })) {
            page.setNew(m.name, !on);
        }
    }

    function markAll() {
        page.write({
            "all": true
        }, {
            "kind": "all"
        });
    }

    // ---- going somewhere ---------------------------------------------------------------------

    function openRow(r) {
        if (r.t == "retry") {
            page.loadMore();
            return;
        }
        if (r.t != "msg") {
            return;
        }
        if (r.unread && session.state == "in") {
            page.mark(r.m, true);
        }
        if (r.m.kind == "message") {
            router.go("message", {
                "msg": r.m
            });
        } else if (r.m.context) {
            router.link(r.m.context);
        }
    }

    // The long-press menu of a row.
    function act(what, indexPath) {
        var r = rows.data(indexPath);
        if (r.t != "msg") {
            return;
        }
        if (what == "read") {
            page.mark(r.m, r.unread);
        } else if (what == "author") {
            if (r.m.author && r.m.author != "[deleted]") {
                router.go("list", {
                    "path": "/user/" + r.m.author + "/submitted",
                    "title": "u/" + r.m.author,
                    "user": r.m.author
                });
            }
        }
    }

    // ---- taps --------------------------------------------------------------------------------

    // A link in a body was tapped: a tap on the row may follow or have come first, in no promised
    // order. The row's own tap waits 80 ms for it, and is dropped if it arrives within 150 ms after.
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

    function emptyText() {
        return page.view == "unread" ? qsTr("Nothing unread.") : (page.view == "sent" ? qsTr("Nothing sent.") : qsTr("The inbox is empty."));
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
    }

    onCreationCompleted: {
        page.ops = {};
        engine.reply.connect(page.onReply);
        engine.connectedChanged.connect(page.onLink);
    }

    actions: [
        ActionItem {
            title: qsTr("Mark all read")
            imageSource: "asset:///images/ic_inbox.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            enabled: session.state == "in" && session.inboxCount > 0
            onTriggered: {
                page.markAll();
            }
        },
        ActionItem {
            title: qsTr("Refresh")
            imageSource: "asset:///images/ic_refresh.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            shortcuts: Shortcut {
                key: "r"
                enabled: !session.modal
            }
            onTriggered: {
                page.load();
                session.refreshMe();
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
        // The list (or the page's content) fills what is left; the spinner and the empty note lie
        // over it, in the middle.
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
                dataModel: ArrayDataModel {
                    id: rows
                }

                // The rows call these (list items cannot see this page's ids).
                function act(what, indexPath) {
                    page.act(what, indexPath);
                }
                function loadMore() {
                    page.loadMore();
                }
                // A link in a body: not also a tap on the row.
                function link(href) {
                    page.noteInner();
                    router.link(href);
                }

                function itemType(data, indexPath) {
                    return data.t;
                }

                listItemComponents: [
                    ListItemComponent {
                        type: "msg"
                        MsgRow {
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
                running: page.phase == "loading" || page.phase == "wait"
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: ui.du(8)
                preferredHeight: ui.du(8)
            }
            Label {
                visible: page.phase == "empty"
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
            id: tapTimer
            singleShot: true
            interval: 80
            onTimeout: {
                page.tapSettled();
            }
        }
    ]
}
