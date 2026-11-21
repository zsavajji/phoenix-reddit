import bb.cascades 1.4

// One option of a poll (read only): its text, the votes and the share as a bar. `option`:
// {text, votes, pct}; votes is -1 while the poll is open and the numbers are hidden.
Container {
    id: opt
    property variant option
    horizontalAlignment: HorizontalAlignment.Fill
    topPadding: ui.du(0.6)
    bottomPadding: ui.du(0.6)
    Label {
        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
        textStyle.fontSizeValue: prefs.textScale
        text: opt.option ? opt.option.text : ""
        textFormat: TextFormat.Plain
        multiline: true
        topMargin: 0
        bottomMargin: ui.du(0.3)
    }
    Container {
        visible: opt.option != null && opt.option.votes >= 0
        horizontalAlignment: HorizontalAlignment.Fill
        layout: StackLayout {
            orientation: LayoutOrientation.LeftToRight
        }
        Container {
            verticalAlignment: VerticalAlignment.Center
            preferredHeight: ui.du(1)
            background: ui.palette.primary
            layoutProperties: StackLayoutProperties {
                spaceQuota: opt.option ? Math.max(opt.option.pct, 0.5) : 1
            }
        }
        Container {
            verticalAlignment: VerticalAlignment.Center
            preferredHeight: ui.du(1)
            background: Color.create("#333333")
            layoutProperties: StackLayoutProperties {
                spaceQuota: opt.option ? Math.max(100 - opt.option.pct, 0.5) : 1
            }
        }
        Label {
            textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
            textStyle.fontSizeValue: prefs.textScale
            text: opt.option ? qsTr("%1  (%2%)").arg(opt.option.votes).arg(opt.option.pct) : ""
            textFormat: TextFormat.Plain
            verticalAlignment: VerticalAlignment.Center
            leftMargin: ui.du(1)
            topMargin: 0
            bottomMargin: 0
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create("#B0B0B0")
        }
    }
}
