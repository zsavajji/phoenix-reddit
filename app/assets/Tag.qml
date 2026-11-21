import bb.cascades 1.4

// A small coloured mark in a row: a flair, NSFW, SPOILER, pinned, locked. Its text is plain.
Container {
    id: tag
    property string text: ""
    property string fill: "#3A3A3A"
    property string ink: "#FFFFFF"
    leftPadding: ui.du(0.7)
    rightPadding: ui.du(0.7)
    topPadding: ui.du(0.1)
    bottomPadding: ui.du(0.1)
    rightMargin: ui.du(0.8)
    background: Color.create(tag.fill)
    Label {
        text: tag.text
        textFormat: TextFormat.Plain
        topMargin: 0
        bottomMargin: 0
        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.XXSmall
        textStyle.fontSizeValue: prefs.textScale * 0.7
        textStyle.color: Color.create(tag.ink)
    }
}
