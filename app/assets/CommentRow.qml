import bb.cascades 1.4

// One comment in a post's page. `item` is PostPage.commentRow's: {t, c, depth, authorColor, op,
// points, info, flair, folded, hiddenCount, canVote, canReply, canEdit, canDelete}. The thread is drawn as one thin bar per level (8 at most)
// and an indent that stops growing at depth 8. A tap folds or unfolds the thread (the list's
// onTriggered); the long-press menu and a tap on a link call the page through ListItem.view. The
// score has its own label: the primary colour for the account's upvote, blue for a downvote.
CustomListItem {
    id: row
    property variant item
    highlightAppearance: HighlightAppearance.Frame
    navigation.defaultHighlightEnabled: false
    dividerVisible: false

    contextActions: [
        ActionSet {
            title: row.item ? row.item.c.author : ""
            // The account's: off while signed out or where the post or the comment does not allow
            // it (an action cannot be hidden); Edit and Delete only for the account's own comment.
            ActionItem {
                title: qsTr("Reply")
                imageSource: "asset:///images/ic_reply.png"
                enabled: session.state == "in" && !!row.item && row.item.canReply
                onTriggered: {
                    row.ListItem.view.act("reply", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: row.item && row.item.c.likes == 1 ? qsTr("Clear upvote") : qsTr("Upvote")
                // Filled when given, empty when not, as the post's.
                imageSource: row.item && row.item.c.likes == 1 ? "asset:///images/ic_up.png" : "asset:///images/ic_up_outline.png"
                enabled: session.state == "in" && !!row.item && row.item.canVote
                onTriggered: {
                    row.ListItem.view.act("up", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: row.item && row.item.c.likes == -1 ? qsTr("Clear downvote") : qsTr("Downvote")
                imageSource: row.item && row.item.c.likes == -1 ? "asset:///images/ic_down.png" : "asset:///images/ic_down_outline.png"
                enabled: session.state == "in" && !!row.item && row.item.canVote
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
                title: qsTr("Edit")
                imageSource: "asset:///images/ic_edit.png"
                enabled: session.state == "in" && !!row.item && row.item.canEdit
                onTriggered: {
                    row.ListItem.view.act("edit", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: qsTr("Delete")
                imageSource: "asset:///images/ic_delete.png"
                enabled: session.state == "in" && !!row.item && row.item.canDelete
                onTriggered: {
                    row.ListItem.view.act("delete", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: qsTr("Copy text")
                imageSource: "asset:///images/ic_copy.png"
                onTriggered: {
                    row.ListItem.view.act("copy", row.ListItem.indexPath);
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
                // Only a comment with a veiled spoiler can use it (an action cannot be hidden).
                title: qsTr("Reveal spoilers")
                imageSource: "asset:///images/ic_info.png"
                enabled: row.item ? row.item.spoiler : false
                onTriggered: {
                    row.ListItem.view.act("reveal", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: qsTr("Open author")
                imageSource: "asset:///images/ic_user.png"
                onTriggered: {
                    row.ListItem.view.act("author", row.ListItem.indexPath);
                }
            }
        }
    ]

    Container {
        // The trackpad's focus (Q20): a dark tint of the accent, not Cascades' full-colour fill.
        background: row.navigation.wantsHighlight ? Color.create("#3A2014") : Color.Transparent
        horizontalAlignment: HorizontalAlignment.Fill
        // Where one comment ends and the next begins (the user, 2026-11-21): a band above each
        // top-level comment parts the threads, a line under every comment parts the replies, and
        // the text has room above and below.
        Container {
            visible: row.item.depth == 0
            horizontalAlignment: HorizontalAlignment.Fill
            preferredHeight: ui.du(1.5)
            background: Color.create("#1E1E1E")
        }
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            leftPadding: ui.du(1.5)
            rightPadding: ui.du(1.5)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            Bar {
                level: 0
                depth: row.item.depth
            }
            Bar {
                level: 1
                depth: row.item.depth
            }
            Bar {
                level: 2
                depth: row.item.depth
            }
            Bar {
                level: 3
                depth: row.item.depth
            }
            Bar {
                level: 4
                depth: row.item.depth
            }
            Bar {
                level: 5
                depth: row.item.depth
            }
            Bar {
                level: 6
                depth: row.item.depth
            }
            Bar {
                level: 7
                depth: row.item.depth
            }
            Container {
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                topPadding: ui.du(1.8)
                bottomPadding: ui.du(1.8)
                Container {
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Label {
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                        text: row.item.c.author
                        textFormat: TextFormat.Plain
                        topMargin: 0
                        bottomMargin: 0
                        rightMargin: ui.du(0.8)
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                        textStyle.fontWeight: FontWeight.W500
                        textStyle.color: Color.create(row.item.authorColor)
                    }
                    Label {
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                        visible: row.item.op
                        text: qsTr("OP")
                        textFormat: TextFormat.Plain
                        topMargin: 0
                        bottomMargin: 0
                        rightMargin: ui.du(0.8)
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                        textStyle.fontWeight: FontWeight.W500
                        textStyle.color: ui.palette.primary
                    }
                    // The score is in the primary colour for an upvote, in blue for a downvote.
                    Label {
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                        text: row.item.points
                        textFormat: TextFormat.Plain
                        topMargin: 0
                        bottomMargin: 0
                        rightMargin: 0
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                        textStyle.color: row.item.c.likes == 1 ? ui.palette.primary : (row.item.c.likes == -1 ? Color.create("#7193FF") : Color.create("#969696"))
                    }
                    Label {
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                        text: row.item.info
                        textFormat: TextFormat.Plain
                        topMargin: 0
                        bottomMargin: 0
                        leftMargin: 0
                        rightMargin: ui.du(0.8)
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                        textStyle.color: Color.create("#969696")
                    }
                    Tag {
                        visible: row.item.flair != ""
                        verticalAlignment: VerticalAlignment.Center
                        text: row.item.flair
                    }
                }
                HtmlLabel {
                    visible: !row.item.folded
                    text: row.item.c.body
                    topMargin: ui.du(0.4)
                    bottomMargin: 0
                    onLinkTapped: {
                        row.ListItem.view.link(href);
                    }
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    visible: row.item.folded
                    text: qsTr("%1 · %2 replies hidden").arg(row.item.c.author).arg(row.item.hiddenCount)
                    textFormat: TextFormat.Plain
                    topMargin: ui.du(0.4)
                    bottomMargin: 0
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create("#808080")
                }
            }
        }
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            preferredHeight: ui.px(2)
            background: Color.create("#3A3A3A")
        }
    }
}
