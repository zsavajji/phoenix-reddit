import bb.cascades 1.4

// The first row of a post's page: title, meta, marks, the content by kind, stats, and the
// comments' sort. `item` is PostPage.makeHead's row: {t, post, meta, stats, flair, previewFile,
// ratio, count, duration, html, snippet, loading, polls, single, sortLabel}. It reaches the page
// through ListItem.view (openContent, sortTap, viewAll). The score line is two labels so that the
// score takes the colour of the account's vote (the vote itself is on the page's action bar).
CustomListItem {
    id: row
    property variant item
    property real w: 0
    highlightAppearance: HighlightAppearance.Frame
    navigation.defaultHighlightEnabled: false
    dividerVisible: false
    Container {
        // The trackpad's focus (Q20): a dark tint of the accent, not Cascades' full-colour fill.
        background: row.navigation.wantsHighlight ? Color.create("#3A2014") : Color.Transparent
        horizontalAlignment: HorizontalAlignment.Fill
        leftPadding: ui.du(1.5)
        rightPadding: ui.du(1.5)
        topPadding: ui.du(1.5)
        bottomPadding: ui.du(1)
        attachedObjects: LayoutUpdateHandler {
            onLayoutFrameChanged: {
                row.w = layoutFrame.width;
            }
        }

        Label {
            text: row.item.post.title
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
            text: row.item.meta
            textFormat: TextFormat.Plain
            multiline: true
            topMargin: 0
            bottomMargin: ui.du(0.6)
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create("#969696")
        }
        Container {
            visible: row.item.flair != "" || row.item.post.nsfw || row.item.post.spoiler || row.item.post.stickied || row.item.post.locked || row.item.post.archived || row.item.post.saved
            bottomMargin: ui.du(1)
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
                visible: row.item.post.archived
                text: qsTr("ARCHIVED")
                fill: "#555555"
            }
            Tag {
                visible: row.item.post.saved
                text: qsTr("SAVED")
                fill: "#2B6CB0"
            }
        }

        // The picture of an image, a gallery, a video or a link: at full width, in its own shape.
        Container {
            visible: row.item.hasPicture
            horizontalAlignment: HorizontalAlignment.Fill
            bottomMargin: ui.du(1)
            preferredHeight: row.w > 0 ? Math.min((row.w - ui.du(3)) * row.item.ratio, ui.du(90)) : ui.du(40)
            layout: DockLayout {
            }
            background: Color.create("#1C1C1C")
            ImageView {
                visible: row.item.previewFile != ""
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Fill
                imageSource: row.item.previewFile
                scalingMethod: ScalingMethod.AspectFit
                loadEffect: ImageViewLoadEffect.None
            }
            ActivityIndicator {
                running: row.item.previewFile == "" && row.item.previewUrl != ""
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: ui.du(6)
                preferredHeight: ui.du(6)
            }
            ImageView {
                visible: row.item.playable
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: ui.du(10)
                preferredHeight: ui.du(10)
                imageSource: "asset:///images/ic_play.png"
                filterColor: Color.White
            }
            Container {
                visible: row.item.badge != ""
                horizontalAlignment: HorizontalAlignment.Right
                verticalAlignment: VerticalAlignment.Bottom
                leftPadding: ui.du(1)
                rightPadding: ui.du(1)
                background: Color.create("#99000000")
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    text: row.item.badge
                    textFormat: TextFormat.Plain
                    topMargin: 0
                    bottomMargin: 0
                    textStyle.color: Color.White
                }
            }
            gestureHandlers: TapHandler {
                onTapped: {
                    row.ListItem.view.openContent();
                }
            }
        }
        Label {
            textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
            textStyle.fontSizeValue: prefs.textScale
            visible: row.item.caption != ""
            text: row.item.caption
            textFormat: TextFormat.Plain
            multiline: true
            topMargin: 0
            bottomMargin: ui.du(1)
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create("#B0B0B0")
        }
        // A link: where it points; a tap goes there.
        Container {
            visible: row.item.post.kind == "link"
            horizontalAlignment: HorizontalAlignment.Fill
            bottomMargin: ui.du(1)
            leftPadding: ui.du(1)
            rightPadding: ui.du(1)
            topPadding: ui.du(0.8)
            bottomPadding: ui.du(0.8)
            background: Color.create("#242424")
            Label {
                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                textStyle.fontSizeValue: prefs.textScale
                text: row.item.post.domain
                textFormat: TextFormat.Plain
                topMargin: 0
                bottomMargin: 0
                textStyle.color: ui.palette.primary
            }
            Label {
                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                textStyle.fontSizeValue: prefs.textScale
                text: row.item.post.url
                textFormat: TextFormat.Plain
                multiline: true
                autoSize.maxLineCount: 2
                topMargin: 0
                bottomMargin: 0
                textStyle.base: SystemDefaults.TextStyles.SmallText
                textStyle.color: Color.create("#969696")
            }
            gestureHandlers: TapHandler {
                onTapped: {
                    router.link(row.item.post.url);
                }
            }
        }
        // The text, in the engine's HTML; the snippet (plain) stands in while it is on its way.
        HtmlLabel {
            visible: row.item.html != ""
            text: row.item.html
            topMargin: 0
            bottomMargin: ui.du(1)
            onLinkTapped: {
                router.link(href);
            }
        }
        Label {
            textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
            textStyle.fontSizeValue: prefs.textScale
            visible: row.item.html == "" && row.item.snippet != ""
            text: row.item.snippet
            textFormat: TextFormat.Plain
            multiline: true
            topMargin: 0
            bottomMargin: ui.du(1)
        }
        // A poll, read only: the options with their votes and a bar for their share.
        Container {
            visible: row.item.polls.length > 0
            horizontalAlignment: HorizontalAlignment.Fill
            bottomMargin: ui.du(1)
            PollOption {
                visible: row.item.polls.length > 0
                option: row.item.polls.length > 0 ? row.item.polls[0] : null
            }
            PollOption {
                visible: row.item.polls.length > 1
                option: row.item.polls.length > 1 ? row.item.polls[1] : null
            }
            PollOption {
                visible: row.item.polls.length > 2
                option: row.item.polls.length > 2 ? row.item.polls[2] : null
            }
            PollOption {
                visible: row.item.polls.length > 3
                option: row.item.polls.length > 3 ? row.item.polls[3] : null
            }
            PollOption {
                visible: row.item.polls.length > 4
                option: row.item.polls.length > 4 ? row.item.polls[4] : null
            }
            PollOption {
                visible: row.item.polls.length > 5
                option: row.item.polls.length > 5 ? row.item.polls[5] : null
            }
        }
        Container {
            topMargin: 0
            bottomMargin: ui.du(0.6)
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
                textStyle.color: row.item.post.likes == 1 ? ui.palette.primary : (row.item.post.likes == -1 ? Color.create("#7193FF") : Color.create("#969696"))
            }
            Label {
                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                textStyle.fontSizeValue: prefs.textScale
                text: row.item.stats
                textFormat: TextFormat.Plain
                multiline: true
                topMargin: 0
                bottomMargin: 0
                leftMargin: 0
                rightMargin: 0
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                textStyle.base: SystemDefaults.TextStyles.SmallText
                textStyle.color: Color.create("#969696")
            }
        }
        // One comment's thread, not the post's whole page: a way to the rest.
        Container {
            visible: row.item.single
            horizontalAlignment: HorizontalAlignment.Fill
            topPadding: ui.du(1)
            bottomPadding: ui.du(1)
            Label {
                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                textStyle.fontSizeValue: prefs.textScale
                text: qsTr("Showing one comment thread. Tap to see all comments.")
                textFormat: TextFormat.Plain
                multiline: true
                topMargin: 0
                bottomMargin: 0
                textStyle.color: ui.palette.primary
            }
            gestureHandlers: TapHandler {
                onTapped: {
                    row.ListItem.view.viewAll();
                }
            }
        }
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            topPadding: ui.du(1)
            bottomPadding: ui.du(1)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            Label {
                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                textStyle.fontSizeValue: prefs.textScale
                text: row.item.sortLabel
                textFormat: TextFormat.Plain
                verticalAlignment: VerticalAlignment.Center
                topMargin: 0
                bottomMargin: 0
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                textStyle.fontWeight: FontWeight.W500
            }
            ActivityIndicator {
                running: row.item.loading
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: ui.du(4)
                preferredHeight: ui.du(4)
            }
            gestureHandlers: TapHandler {
                onTapped: {
                    row.ListItem.view.sortTap();
                }
            }
        }
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            preferredHeight: ui.px(1)
            background: Color.create("#3A3A3A")
        }
    }
}
