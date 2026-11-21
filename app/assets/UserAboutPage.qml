import bb.cascades 1.4
import "format.js" as Fmt

// About a user (`user_about`): icon, name, karma, cake day, the profile text. Send message (for a
// signed-in account) opens the message sheet. Pushed by main.qml (router.go) with `name`, then
// start().
Page {
    id: page
    property string name: ""
    property variant user
    property string phase: "wait"       // wait, ok, error
    property string reqId: ""
    property string errorCode: ""
    property string errorMessage: ""
    property string iconFile: ""
    property string iconUrl: ""

    function load() {
        page.errorCode = "";
        page.phase = "wait";
        page.reqId = engine.request("user_about", {
            "name": page.name
        });
        if (page.reqId == "") {
            page.fail("disconnected", "");
        }
    }

    function start() {
        page.load();
    }

    function fail(code, message) {
        page.phase = "error";
        page.errorCode = code;
        page.errorMessage = message ? message : "";
    }

    function onReply(id, ok, result, code, message) {
        if (id == "" || id != page.reqId) {
            return;
        }
        page.reqId = "";
        if (!ok) {
            page.fail(code, message);
            return;
        }
        page.user = result.user;
        page.iconUrl = result.user.icon && result.user.icon.url ? result.user.icon.url : "";
        page.iconFile = page.iconUrl != "" ? thumbs.file(page.iconUrl) : "";
        page.phase = "ok";
    }

    function onThumb(url, file) {
        if (url == page.iconUrl) {
            page.iconFile = file;
        }
    }

    function onLink() {
        if (engine.connected && page.phase == "error" && page.errorCode == "disconnected") {
            page.load();
        }
    }

    function cleanup() {
        try {
            engine.reply.disconnect(page.onReply);
        } catch (e0) {
        }
        try {
            engine.connectedChanged.disconnect(page.onLink);
        } catch (e1) {
        }
        try {
            thumbs.ready.disconnect(page.onThumb);
        } catch (e2) {
        }
    }

    onCreationCompleted: {
        engine.reply.connect(page.onReply);
        engine.connectedChanged.connect(page.onLink);
        thumbs.ready.connect(page.onThumb);
    }

    titleBar: TitleBar {
        title: qsTr("About u/%1").arg(page.name)
    }

    Container {
        layout: StackLayout {
        }
        ConnectionBar {
        }
        ErrorNote {
            visible: page.phase == "error"
            code: page.errorCode
            message: page.errorMessage
            onRetry: {
                page.load();
            }
        }
        // The list (or the page's content) fills what is left; the spinner lies over it, in the middle.
        Container {
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            horizontalAlignment: HorizontalAlignment.Fill
            layout: DockLayout {
            }
            ScrollView {
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Fill
                visible: page.phase == "ok"
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    leftPadding: ui.du(2)
                    rightPadding: ui.du(2)
                    topPadding: ui.du(2)
                    bottomPadding: ui.du(2)
                    Container {
                        layout: StackLayout {
                            orientation: LayoutOrientation.LeftToRight
                        }
                        Container {
                            preferredWidth: ui.du(10)
                            preferredHeight: ui.du(10)
                            minWidth: ui.du(10)
                            background: Color.create("#262626")
                            ImageView {
                                visible: page.iconFile != ""
                                horizontalAlignment: HorizontalAlignment.Fill
                                verticalAlignment: VerticalAlignment.Fill
                                imageSource: page.iconFile
                                scalingMethod: ScalingMethod.AspectFill
                                loadEffect: ImageViewLoadEffect.None
                            }
                        }
                        Container {
                            verticalAlignment: VerticalAlignment.Center
                            leftMargin: ui.du(1.5)
                            layoutProperties: StackLayoutProperties {
                                spaceQuota: 1
                            }
                            Label {
                                text: page.user ? "u/" + page.user.name : ""
                                textFormat: TextFormat.Plain
                                topMargin: 0
                                bottomMargin: 0
                                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Large
                                textStyle.fontSizeValue: prefs.textScale * 1.1
                            }
                            Label {
                                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                                textStyle.fontSizeValue: prefs.textScale
                                visible: page.user != undefined && page.user.suspended
                                text: qsTr("Suspended")
                                textFormat: TextFormat.Plain
                                topMargin: 0
                                bottomMargin: 0
                                textStyle.color: Color.create("#FF6B6B")
                            }
                        }
                    }
                    Label {
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                        text: page.user ? qsTr("%1 post karma · %2 comment karma").arg(Fmt.count(page.user.link_karma)).arg(Fmt.count(page.user.comment_karma)) : ""
                        textFormat: TextFormat.Plain
                        multiline: true
                        topMargin: ui.du(1.5)
                        textStyle.color: Color.create("#B0B0B0")
                    }
                    Label {
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                        text: page.user && page.user.created ? qsTr("Cake day: %1").arg(Fmt.dateText(page.user.created)) : ""
                        textFormat: TextFormat.Plain
                        topMargin: ui.du(0.5)
                        textStyle.color: Color.create("#969696")
                    }
                    Label {
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                        visible: page.user != undefined && page.user.desc != ""
                        text: page.user ? page.user.desc : ""
                        textFormat: TextFormat.Plain
                        multiline: true
                        topMargin: ui.du(1.5)
                    }
                    Button {
                        visible: session.state == "in"
                        text: qsTr("Send message")
                        topMargin: ui.du(2)
                        horizontalAlignment: HorizontalAlignment.Fill
                        onClicked: {
                            router.go("pm", {
                                "to": page.name
                            });
                        }
                    }
                }
            }
            ActivityIndicator {
                running: page.phase == "wait"
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: ui.du(8)
                preferredHeight: ui.du(8)
            }
        }
    }
}
