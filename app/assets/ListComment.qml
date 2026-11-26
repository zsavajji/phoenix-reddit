import bb.cascades 1.4

// A comment in a listing (a profile's comments, saved, search): the post it is on, the
// subreddit, the body in HTML up to four lines. A tap opens the post at that comment (a link in the
// body goes to the list's link(), so that it is not also a tap on the row). `item`: {t, c, points, meta}.
CustomListItem {
    id: row
    property variant item
    highlightAppearance: HighlightAppearance.Frame
    navigation.defaultHighlightEnabled: false
    dividerVisible: false

    contextActions: [
        ActionSet {
            title: row.item ? row.item.c.link_title : ""
            // The account's: off while signed out; Delete only for the account's own comment.
            ActionItem {
                title: qsTr("Reply")
                imageSource: "asset:///images/ic_reply.png"
                enabled: session.state == "in" && !(row.item && row.item.c.locked)
                onTriggered: {
                    row.ListItem.view.act("reply", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: row.item && row.item.c.likes == 1 ? qsTr("Clear upvote") : qsTr("Upvote")
                imageSource: "asset:///images/ic_up.png"
                enabled: session.state == "in"
                onTriggered: {
                    row.ListItem.view.act("up", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: row.item && row.item.c.likes == -1 ? qsTr("Clear downvote") : qsTr("Downvote")
                imageSource: "asset:///images/ic_down.png"
                enabled: session.state == "in"
                onTriggered: {
                    row.ListItem.view.act("down", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: row.item && row.item.c.saved ? qsTr("Unsave") : qsTr("Save")
                imageSource: "asset:///images/ic_bookmark.png"
                enabled: session.state == "in"
                onTriggered: {
                    row.ListItem.view.act("save", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: qsTr("Delete")
                imageSource: "asset:///images/ic_delete.png"
                enabled: session.state == "in" && !!row.item && !!row.item.c.mine
                onTriggered: {
                    row.ListItem.view.act("delete", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: qsTr("Open subreddit")
                imageSource: "asset:///images/ic_subs.png"
                onTriggered: {
                    row.ListItem.view.act("sub", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: qsTr("Open author's posts")
                imageSource: "asset:///images/ic_user.png"
                onTriggered: {
                    row.ListItem.view.act("author", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: qsTr("Share link")
                imageSource: "asset:///images/ic_share.png"
                onTriggered: {
                    row.ListItem.view.act("share", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: qsTr("Copy link")
                imageSource: "asset:///images/ic_copy.png"
                onTriggered: {
                    row.ListItem.view.act("copy", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: qsTr("Open in browser")
                imageSource: "asset:///images/ic_open.png"
                onTriggered: {
                    row.ListItem.view.act("browser", row.ListItem.indexPath);
                }
            }
        }
    ]

    Container {
        // The trackpad's focus (Q20): a dark tint of the accent, not Cascades' full-colour fill.
        background: row.navigation.wantsHighlight ? Color.create("#3A2014") : Color.Transparent
        horizontalAlignment: HorizontalAlignment.Fill
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            leftPadding: ui.du(1.5)
            rightPadding: ui.du(1.5)
            topPadding: ui.du(1.2)
            bottomPadding: ui.du(1.2)
            Label {
                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                textStyle.fontSizeValue: prefs.textScale
                text: row.item.c.link_title
                textFormat: TextFormat.Plain
                multiline: true
                autoSize.maxLineCount: 2
                topMargin: 0
                bottomMargin: ui.du(0.2)
                textStyle.fontWeight: FontWeight.W500
            }
            // The score is in the primary colour for an upvote, in blue for a downvote.
            Container {
                topMargin: 0
                bottomMargin: ui.du(0.4)
                layout: StackLayout {
                    orientation: LayoutOrientation.LeftToRight
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    text: row.item.points
                    textFormat: TextFormat.Plain
                    topMargin: 0
                    bottomMargin: 0
                    leftMargin: 0
                    rightMargin: 0
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: row.item.c.likes == 1 ? ui.palette.primary : (row.item.c.likes == -1 ? Color.create("#7193FF") : Color.create("#969696"))
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    text: row.item.meta
                    textFormat: TextFormat.Plain
                    topMargin: 0
                    bottomMargin: 0
                    leftMargin: 0
                    rightMargin: 0
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create("#969696")
                }
            }
            HtmlLabel {
                text: row.item.c.body
                autoSize.maxLineCount: 4
                topMargin: 0
                bottomMargin: 0
                onLinkTapped: {
                    row.ListItem.view.link(href);
                }
            }
        }
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            preferredHeight: ui.px(1)
            background: Color.create("#2A2A2A")
        }
    }
}
