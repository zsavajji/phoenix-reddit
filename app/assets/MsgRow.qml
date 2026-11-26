import bb.cascades 1.4

// One message of the Inbox (InboxPage's "msg" rows). `item`: {t, m, title, meta, unread}: m is the
// engine's Msg, title and meta are made by the page. A comment reply, a post reply or a mention
// shows "u/author replied in r/sub — link title"; a message shows its subject, then who. The body is
// Label HTML, four lines. An unread one has a coloured bar at the left and a bold title. The row
// reaches the page through ListItem.view (act, link), as list items cannot see the page's ids.
CustomListItem {
    id: row
    property variant item
    highlightAppearance: HighlightAppearance.Frame
    navigation.defaultHighlightEnabled: false
    dividerVisible: false

    contextActions: [
        ActionSet {
            title: row.item ? row.item.title : ""
            ActionItem {
                title: row.item && row.item.unread ? qsTr("Mark read") : qsTr("Mark unread")
                imageSource: "asset:///images/ic_inbox.png"
                enabled: session.state == "in"
                onTriggered: {
                    row.ListItem.view.act("read", row.ListItem.indexPath);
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
        layout: StackLayout {
            orientation: LayoutOrientation.LeftToRight
        }
        // The unread mark: the bar is there (in the page's colour) or only keeps the place.
        Container {
            verticalAlignment: VerticalAlignment.Fill
            preferredWidth: ui.du(0.7)
            minWidth: ui.du(0.7)
            background: row.item && row.item.unread ? ui.palette.primary : Color.Transparent
        }
        Container {
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            leftPadding: ui.du(1.3)
            rightPadding: ui.du(1.5)
            topPadding: ui.du(1.2)
            bottomPadding: ui.du(1.2)
            Label {
                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                textStyle.fontSizeValue: prefs.textScale
                text: row.item.title
                textFormat: TextFormat.Plain
                multiline: true
                autoSize.maxLineCount: 2
                topMargin: 0
                bottomMargin: ui.du(0.2)
                textStyle.fontWeight: row.item.unread ? FontWeight.Bold : FontWeight.W500
            }
            Label {
                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                textStyle.fontSizeValue: prefs.textScale
                text: row.item.meta
                textFormat: TextFormat.Plain
                topMargin: 0
                bottomMargin: ui.du(0.4)
                textStyle.base: SystemDefaults.TextStyles.SmallText
                textStyle.color: Color.create("#969696")
            }
            HtmlLabel {
                text: row.item.m.body
                autoSize.maxLineCount: 4
                topMargin: 0
                bottomMargin: 0
                onLinkTapped: {
                    row.ListItem.view.link(href);
                }
            }
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                topMargin: ui.du(1.2)
                preferredHeight: ui.px(1)
                background: Color.create("#2A2A2A")
            }
        }
    }
}
