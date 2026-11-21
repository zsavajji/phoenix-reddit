import bb.cascades 1.4

// Shown in place of a list while there is no Reddit API key (session.state "none"): not an error,
// a first step.
Container {
    horizontalAlignment: HorizontalAlignment.Fill
    leftPadding: ui.du(3)
    rightPadding: ui.du(3)
    topPadding: ui.du(5)
    Label {
        text: qsTr("Welcome to Phoenix")
        textFormat: TextFormat.Plain
        horizontalAlignment: HorizontalAlignment.Center
        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Large
        textStyle.fontSizeValue: prefs.textScale * 1.1
    }
    Label {
        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
        textStyle.fontSizeValue: prefs.textScale
        text: qsTr("Reddit asks every app's user to bring their own API key. It is free and takes a minute: you make one at reddit.com/prefs/apps and paste it in Settings.")
        textFormat: TextFormat.Plain
        multiline: true
        topMargin: ui.du(2)
        textStyle.color: Color.create("#B0B0B0")
    }
    Button {
        text: qsTr("Set up")
        topMargin: ui.du(3)
        horizontalAlignment: HorizontalAlignment.Fill
        onClicked: {
            router.go("settings", {});
        }
    }
}
