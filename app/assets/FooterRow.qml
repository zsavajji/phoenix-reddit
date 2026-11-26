import bb.cascades 1.4

// The last row of a list that has more: a spinner while the next page is asked (kind "loading":
// its coming into view is what asks, once ListItem says it is set up), or "Could not load more"
// (kind "retry"; a tap asks again).
CustomListItem {
    id: row
    property string kind: "loading"
    highlightAppearance: HighlightAppearance.Frame
    navigation.defaultHighlightEnabled: false
    dividerVisible: false
    ListItem.onInitializedChanged: {
        if (ListItem.initialized && row.kind == "loading") {
            row.ListItem.view.loadMore();
        }
    }

    Container {
        // The trackpad's focus (Q20): a dark tint of the accent, not Cascades' full-colour fill.
        background: row.navigation.wantsHighlight ? Color.create("#3A2014") : Color.Transparent
        horizontalAlignment: HorizontalAlignment.Fill
        topPadding: ui.du(2)
        bottomPadding: ui.du(2)
        // A list row is only as wide as what is in it (Fill and Center do nothing there): the two
        // spacers take the rest of the width, half each, and so put the middle in the middle.
        layout: StackLayout {
            orientation: LayoutOrientation.LeftToRight
        }
        Container {
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
        }
        ActivityIndicator {
            visible: row.kind == "loading"
            running: row.kind == "loading"
            preferredWidth: ui.du(6)
            preferredHeight: ui.du(6)
        }
        Label {
            textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
            textStyle.fontSizeValue: prefs.textScale
            visible: row.kind == "retry"
            text: qsTr("Could not load more. Tap to try again.")
            textFormat: TextFormat.Plain
            textStyle.color: Color.create("#969696")
        }
        Container {
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
        }
    }
}
