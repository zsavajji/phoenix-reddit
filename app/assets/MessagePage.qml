import bb.cascades 1.4
import "format.js" as Fmt

// One private message in full: the subject, who wrote it to whom, the body. Reply opens the
// comment sheet with the message as its parent (`comment` with a message's fullname answers a
// `msg`). The InboxPage has marked it read when it opens this page. Pushed by main.qml (router.go)
// with `msg` (the engine's Msg), then start() if there is one.
Page {
    id: page
    property variant msg
    property string tag: ""
    property int now: 0

    function who() {
        if (!page.msg) {
            return "";
        }
        return qsTr("u/%1 to u/%2").arg(page.msg.author).arg(page.msg.dest) + " · " + Fmt.age(page.msg.created, page.now);
    }

    function reply() {
        var m = page.msg;
        if (!m) {
            return;
        }
        router.go("compose", {
            "tag": page.tag,
            "kind": "reply",
            "target": m.name,
            "quoteAuthor": "u/" + m.author,
            "quoteText": Fmt.firstLines(Fmt.stripHtml(m.body), 3, 240)
        });
    }

    function onSheetDone(tag, result) {
        if (tag == page.tag) {
            router.say(qsTr("Reply sent"));
        }
    }

    function openAuthor() {
        if (page.msg && page.msg.author && page.msg.author != "[deleted]") {
            router.go("list", {
                "path": "/user/" + page.msg.author + "/submitted",
                "title": "u/" + page.msg.author,
                "user": page.msg.author
            });
        }
    }

    function start() {
        page.now = Math.floor(new Date().getTime() / 1000);
    }

    function cleanup() {
        try {
            router.sheetDone.disconnect(page.onSheetDone);
        } catch (e0) {
        }
    }

    onCreationCompleted: {
        page.tag = "msg" + new Date().getTime() + "." + Math.floor(Math.random() * 1000000);
        router.sheetDone.connect(page.onSheetDone);
    }

    titleBar: TitleBar {
        title: qsTr("Message")
    }

    actions: [
        ActionItem {
            title: qsTr("Reply")
            imageSource: "asset:///images/ic_reply.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            enabled: session.state == "in" && page.msg != undefined
            shortcuts: Shortcut {
                key: "r"
                enabled: !session.modal
            }
            onTriggered: {
                page.reply();
            }
        },
        ActionItem {
            title: qsTr("Open author")
            imageSource: "asset:///images/ic_user.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            enabled: page.msg != undefined
            onTriggered: {
                page.openAuthor();
            }
        }
    ]

    Container {
        layout: StackLayout {
        }
        ConnectionBar {
        }
        ScrollView {
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                leftPadding: ui.du(2)
                rightPadding: ui.du(2)
                topPadding: ui.du(2)
                bottomPadding: ui.du(2)
                Label {
                    text: page.msg ? (page.msg.subject ? page.msg.subject : qsTr("(no subject)")) : ""
                    textFormat: TextFormat.Plain
                    multiline: true
                    topMargin: 0
                    bottomMargin: ui.du(0.6)
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Large
                    textStyle.fontSizeValue: prefs.textScale * 1.1
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    text: page.who()
                    textFormat: TextFormat.Plain
                    multiline: true
                    topMargin: 0
                    bottomMargin: ui.du(1.5)
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create("#969696")
                }
                HtmlLabel {
                    text: page.msg ? page.msg.body : ""
                    topMargin: 0
                    onLinkTapped: {
                        router.link(href);
                    }
                }
            }
        }
    }
}
