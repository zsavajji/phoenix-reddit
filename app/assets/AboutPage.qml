import bb.cascades 1.4

// About, from the swipe-down menu beside Settings (main.qml): the logo, the app's name and version,
// what it is, the author's GitHub (opened in the browser) and the icon's credit.
Page {
    id: page
    titleBar: TitleBar {
        title: qsTr("About")
    }
    Container {
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        ScrollView {
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    topPadding: ui.du(3)
                    leftPadding: ui.du(1.5)
                    rightPadding: ui.du(1.5)
                    // 16 du is the icon's own 144 px on the Q10.
                    ImageView {
                        horizontalAlignment: HorizontalAlignment.Center
                        preferredWidth: ui.du(16)
                        preferredHeight: ui.du(16)
                        scalingMethod: ScalingMethod.AspectFit
                        imageSource: "asset:///images/icon-144.png"
                    }
                    Label {
                        horizontalAlignment: HorizontalAlignment.Center
                        bottomMargin: 0
                        text: qsTr("Phoenix for Reddit")
                        textFormat: TextFormat.Plain
                        textStyle.fontSize: FontSize.PercentageValue
                        textStyle.fontSizeValue: prefs.textScale * 1.3
                    }
                    Label {
                        horizontalAlignment: HorizontalAlignment.Center
                        topMargin: 0
                        text: appVersion
                        textFormat: TextFormat.Plain
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                        textStyle.color: Color.create("#969696")
                    }
                }
                Header {
                    title: qsTr("About")
                }
                // Padding, not margins: margins only space siblings, never from the container's edge.
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    topPadding: ui.du(1.5)
                    leftPadding: ui.du(1.5)
                    rightPadding: ui.du(1.5)
                    bottomPadding: ui.du(1.5)
                    Label {
                        horizontalAlignment: HorizontalAlignment.Fill
                        multiline: true
                        text: qsTr("A Reddit client for BlackBerry 10.")
                        textFormat: TextFormat.Plain
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                    }
                    Label {
                        topMargin: ui.du(1)
                        horizontalAlignment: HorizontalAlignment.Fill
                        multiline: true
                        text: qsTr("Unofficial; not affiliated with Reddit.")
                        textFormat: TextFormat.Plain
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                        textStyle.color: Color.create("#969696")
                    }
                }
                Header {
                    title: qsTr("Developer")
                }
                // A row that opens a web address in the browser: primary colour, lit while pressed.
                Container {
                    id: link
                    property bool pressed: false
                    horizontalAlignment: HorizontalAlignment.Fill
                    background: pressed ? Color.create("#33FFFFFF") : Color.Transparent
                    topPadding: ui.du(1.5)
                    leftPadding: ui.du(1.5)
                    rightPadding: ui.du(1.5)
                    bottomPadding: ui.du(1.5)
                    Label {
                        multiline: true
                        text: "github.com/zsavajji"
                        textFormat: TextFormat.Plain
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                        textStyle.color: ui.palette.primary
                    }
                    gestureHandlers: TapHandler {
                        onTapped: opener.openUrl("https://github.com/zsavajji")
                    }
                    onTouch: link.pressed = event.isDown() || event.isMove()
                    onTouchExit: link.pressed = false
                }
                Header {
                    title: qsTr("Thanks")
                }
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    topPadding: ui.du(1.5)
                    leftPadding: ui.du(1.5)
                    rightPadding: ui.du(1.5)
                    bottomPadding: ui.du(1.5)
                    Label {
                        multiline: true
                        text: qsTr("App icon: %1").arg("Fire, created by Michael Appleford from Noun Project")
                        textFormat: TextFormat.Plain
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                    }
                }
            }
        }
    }
}
