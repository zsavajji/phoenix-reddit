import bb.cascades 1.4

// A subreddit or a user in a list (PostListPage's "sub" and "user" rows): the icon, `r/name` or
// `u/name`, the count line, one line of description. `item`: {t, name, title, line, desc, iconUrl,
// iconFile}, made by PostListPage.makeRow.
CustomListItem {
    id: row
    property variant item
    highlightAppearance: HighlightAppearance.Frame
    navigation.defaultHighlightEnabled: false
    dividerVisible: false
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
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            Container {
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: ui.du(8)
                preferredHeight: ui.du(8)
                minWidth: ui.du(8)
                layout: DockLayout {
                }
                background: Color.create("#262626")
                ImageView {
                    visible: row.item.iconFile != ""
                    horizontalAlignment: HorizontalAlignment.Fill
                    verticalAlignment: VerticalAlignment.Fill
                    imageSource: row.item.iconFile
                    scalingMethod: ScalingMethod.AspectFill
                    loadEffect: ImageViewLoadEffect.None
                }
                ImageView {
                    visible: row.item.iconFile == ""
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    preferredWidth: ui.du(5)
                    preferredHeight: ui.du(5)
                    imageSource: row.item.t == "user" ? "asset:///images/ic_user.png" : "asset:///images/ic_subs.png"
                    filterColor: Color.create("#808080")
                }
            }
            Container {
                verticalAlignment: VerticalAlignment.Center
                leftMargin: ui.du(1.5)
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    text: row.item.title
                    textFormat: TextFormat.Plain
                    topMargin: 0
                    bottomMargin: 0
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    text: row.item.line
                    textFormat: TextFormat.Plain
                    topMargin: 0
                    bottomMargin: 0
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create("#969696")
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    visible: row.item.desc != ""
                    text: row.item.desc
                    textFormat: TextFormat.Plain
                    multiline: true
                    autoSize.maxLineCount: 1
                    topMargin: 0
                    bottomMargin: 0
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create("#808080")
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
