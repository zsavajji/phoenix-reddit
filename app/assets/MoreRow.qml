import bb.cascades 1.4

// Comments not sent: "Load N more replies", or "Continue this thread" when the engine gave no
// count. `item`: {t, m, depth, busy, text}. A tap is the list's onTriggered.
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
        leftPadding: ui.du(1.5) + ui.du(Math.min(row.item.depth, 8) * 1.2)
        rightPadding: ui.du(1.5)
        topPadding: ui.du(1.2)
        bottomPadding: ui.du(1.2)
        // While it loads, the spinner stands in the middle in place of the text, between two spacers
        // (a list row is only as wide as what is in it: see FooterRow).
        layout: StackLayout {
            orientation: LayoutOrientation.LeftToRight
        }
        Label {
            visible: !row.item.busy
            // Between a comment's text and the small text (the user, 2026-11-21): 90% of the chosen size.
            textStyle.fontSize: FontSize.PercentageValue
            textStyle.fontSizeValue: prefs.textScale * 0.9
            text: row.item.text
            textFormat: TextFormat.Plain
            verticalAlignment: VerticalAlignment.Center
            topMargin: 0
            bottomMargin: 0
            textStyle.color: ui.palette.primary
        }
        Container {
            visible: row.item.busy
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
        }
        ActivityIndicator {
            visible: row.item.busy
            running: row.item.busy
            verticalAlignment: VerticalAlignment.Center
            preferredWidth: ui.du(4)
            preferredHeight: ui.du(4)
        }
        Container {
            visible: row.item.busy
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
        }
    }
}
