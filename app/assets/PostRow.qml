import bb.cascades 1.4

// One post in a list (PostListPage's "post" rows). `item` is the row PostListPage.makeRow made:
// {t, post, meta, score, stats, flair, veil, thumbUrl, thumbFile}. The row reaches the page through
// ListItem.view (act), as list items cannot see the page's ids. At the left, Reddit's vote column:
// up, the score, down (the user, 2026-11-21); an arrow and the score take the vote's colour.
CustomListItem {
    id: row
    property variant item
    highlightAppearance: HighlightAppearance.Frame
    navigation.defaultHighlightEnabled: false
    dividerVisible: false

    contextActions: [
        ActionSet {
            title: row.item ? row.item.post.title : ""
            // The account's: off while signed out (an action cannot be hidden); no votes on an archived post.
            ActionItem {
                title: row.item && row.item.post.likes == 1 ? qsTr("Clear upvote") : qsTr("Upvote")
                imageSource: "asset:///images/ic_up.png"
                enabled: session.state == "in" && !(row.item && row.item.post.archived)
                onTriggered: {
                    row.ListItem.view.act("up", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: row.item && row.item.post.likes == -1 ? qsTr("Clear downvote") : qsTr("Downvote")
                imageSource: "asset:///images/ic_down.png"
                enabled: session.state == "in" && !(row.item && row.item.post.archived)
                onTriggered: {
                    row.ListItem.view.act("down", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: row.item && row.item.post.saved ? qsTr("Unsave") : qsTr("Save")
                imageSource: "asset:///images/ic_bookmark.png"
                enabled: session.state == "in"
                onTriggered: {
                    row.ListItem.view.act("save", row.ListItem.indexPath);
                }
            }
            ActionItem {
                title: row.item && row.item.post.hidden ? qsTr("Unhide") : qsTr("Hide")
                imageSource: "asset:///images/ic_hide.png"
                enabled: session.state == "in"
                onTriggered: {
                    row.ListItem.view.act("hide", row.ListItem.indexPath);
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
            // The vote column sits close to the screen's edge, so that the title has the width (the
            // user, 2026-11-21).
            leftPadding: ui.du(0.4)
            rightPadding: ui.du(1.5)
            topPadding: ui.du(1.2)
            bottomPadding: ui.du(1.2)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }

            Container {
                minWidth: ui.du(8)
                preferredWidth: ui.du(8)
                rightMargin: ui.du(0.6)
                verticalAlignment: VerticalAlignment.Center
                // Arrows of a middle size, a count that reads (the user, 2026-11-21: 7 du wide was too
                // big, 3.5 too small, the count between them too small). Each arrow sits in a box much larger than it
                // is, and the tap is the box's: a finger needs the room.
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    preferredHeight: ui.du(5)
                    layout: DockLayout {
                    }
                    ImageView {
                        horizontalAlignment: HorizontalAlignment.Center
                        verticalAlignment: VerticalAlignment.Bottom
                        preferredWidth: ui.du(5)
                        preferredHeight: ui.du(3.2)
                        imageSource: "asset:///images/vote_up.png"
                        scalingMethod: ScalingMethod.AspectFit
                        loadEffect: ImageViewLoadEffect.None
                        filterColor: row.item.post.likes == 1 ? ui.palette.primary : Color.create("#8A8A8A")
                    }
                    gestureHandlers: TapHandler {
                        onTapped: {
                            row.ListItem.view.act("tapup", row.ListItem.indexPath);
                        }
                    }
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    horizontalAlignment: HorizontalAlignment.Center
                    text: row.item.score
                    textFormat: TextFormat.Plain
                    topMargin: ui.du(1.4)
                    bottomMargin: ui.du(1.4)
                    textStyle.fontWeight: FontWeight.Bold
                    textStyle.color: row.item.post.likes == 1 ? ui.palette.primary : (row.item.post.likes == -1 ? Color.create("#7193FF") : Color.create("#C8C8C8"))
                }
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    preferredHeight: ui.du(5)
                    layout: DockLayout {
                    }
                    ImageView {
                        horizontalAlignment: HorizontalAlignment.Center
                        verticalAlignment: VerticalAlignment.Top
                        preferredWidth: ui.du(5)
                        preferredHeight: ui.du(3.2)
                        imageSource: "asset:///images/vote_down.png"
                        scalingMethod: ScalingMethod.AspectFit
                        loadEffect: ImageViewLoadEffect.None
                        filterColor: row.item.post.likes == -1 ? Color.create("#7193FF") : Color.create("#8A8A8A")
                    }
                    gestureHandlers: TapHandler {
                        onTapped: {
                            row.ListItem.view.act("tapdown", row.ListItem.indexPath);
                        }
                    }
                }
            }

            Container {
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    text: row.item.post.title
                    textFormat: TextFormat.Plain
                    multiline: true
                    autoSize.maxLineCount: 3
                    topMargin: 0
                    bottomMargin: ui.du(0.4)
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    text: row.item.meta
                    textFormat: TextFormat.Plain
                    topMargin: 0
                    bottomMargin: ui.du(0.2)
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create("#969696")
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    text: row.item.stats
                    textFormat: TextFormat.Plain
                    topMargin: 0
                    bottomMargin: ui.du(0.4)
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create("#969696")
                }
                Container {
                    visible: row.item.flair != "" || row.item.post.nsfw || row.item.post.spoiler || row.item.post.stickied || row.item.post.locked || row.item.post.saved
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Tag {
                        visible: row.item.flair != ""
                        text: row.item.flair
                    }
                    Tag {
                        visible: row.item.post.nsfw
                        text: qsTr("NSFW")
                        fill: "#C62828"
                    }
                    Tag {
                        visible: row.item.post.spoiler
                        text: qsTr("SPOILER")
                        fill: "#B8860B"
                    }
                    Tag {
                        visible: row.item.post.stickied
                        text: qsTr("PINNED")
                        fill: "#2E7D32"
                    }
                    Tag {
                        visible: row.item.post.locked
                        text: qsTr("LOCKED")
                        fill: "#555555"
                    }
                    Tag {
                        visible: row.item.post.saved
                        text: qsTr("SAVED")
                        fill: "#2B6CB0"
                    }
                }
            }

            // The picture at the right, cropped to fill; a plain dark tile with the word when veiled.
            // A tap on it opens the content itself, a tap on the rest of the row the post.
            Container {
                visible: row.item.thumbUrl != ""
                preferredWidth: ui.du(14)
                preferredHeight: ui.du(14)
                minWidth: ui.du(14)
                leftMargin: ui.du(1.2)
                layout: DockLayout {
                }
                background: Color.create("#262626")
                ImageView {
                    visible: row.item.veil == "" && row.item.thumbFile != ""
                    horizontalAlignment: HorizontalAlignment.Fill
                    verticalAlignment: VerticalAlignment.Fill
                    imageSource: row.item.thumbFile
                    scalingMethod: ScalingMethod.AspectFill
                    loadEffect: ImageViewLoadEffect.None
                }
                // A video or a gif: a small play mark over its picture, so that a tap is known to
                // play and not to open a photo (the user, 2026-11-21). Not over a veiled one.
                ImageView {
                    visible: row.item.veil == "" && (row.item.post.kind == "video" || row.item.post.kind == "gif")
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    preferredWidth: ui.du(6)
                    preferredHeight: ui.du(6)
                    imageSource: "asset:///images/play_badge.png"
                    scalingMethod: ScalingMethod.AspectFit
                    loadEffect: ImageViewLoadEffect.None
                }
                Label {
                    visible: row.item.veil != ""
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    text: row.item.veil == "NSFW" ? qsTr("NSFW") : qsTr("SPOILER")
                    textFormat: TextFormat.Plain
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.XSmall
                    textStyle.fontSizeValue: prefs.textScale * 0.8
                    textStyle.color: Color.create("#C0C0C0")
                }
                gestureHandlers: TapHandler {
                    onTapped: {
                        row.ListItem.view.act("content", row.ListItem.indexPath);
                    }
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
