import bb.cascades 1.4
import "format.js" as Fmt

// About a subreddit (`sub_about`): icon, title, members, active now, a Subscribe / Unsubscribe
// button (for a signed-in account: the change shows at once and is put back if Reddit refuses),
// the sidebar as HTML. Pushed by main.qml (router.go) with `name`, then start().
Page {
    id: page
    property string name: ""
    property variant sub
    property string phase: "wait"       // wait, ok, error
    property string reqId: ""
    property string errorCode: ""
    property string errorMessage: ""
    property string iconFile: ""
    property string iconUrl: ""
    property bool subscribed: false
    property string subReq: ""
    property bool subOn: false          // what the request in flight asked for

    function load() {
        page.errorCode = "";
        page.phase = "wait";
        page.reqId = engine.request("sub_about", {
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

    function toggleSub() {
        if (page.subReq != "" || !page.sub) {
            return;
        }
        var on = !page.subscribed;
        var id = engine.request("subscribe", {
            "sub": page.name,
            "on": on
        });
        if (id == "") {
            router.report("disconnected", "");
            return;
        }
        page.subReq = id;
        page.subOn = on;
        page.subscribed = on;
    }

    function onReply(id, ok, result, code, message) {
        if (id != "" && id == page.subReq) {
            page.subReq = "";
            if (ok) {
                router.subsMoved();
            } else {
                page.subscribed = !page.subOn;
                router.report(code, message);
            }
            return;
        }
        if (id == "" || id != page.reqId) {
            return;
        }
        page.reqId = "";
        if (!ok) {
            page.fail(code, message);
            return;
        }
        page.sub = result.sub;
        page.subscribed = result.sub.subscribed ? true : false;
        page.iconUrl = result.sub.icon && result.sub.icon.url ? result.sub.icon.url : "";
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
        title: qsTr("About r/%1").arg(page.name)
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
                                text: page.sub ? "r/" + page.sub.name : ""
                                textFormat: TextFormat.Plain
                                topMargin: 0
                                bottomMargin: 0
                                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Large
                                textStyle.fontSizeValue: prefs.textScale * 1.1
                            }
                            Label {
                                textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                                textStyle.fontSizeValue: prefs.textScale
                                text: page.sub ? page.sub.title : ""
                                textFormat: TextFormat.Plain
                                multiline: true
                                topMargin: 0
                                bottomMargin: 0
                                textStyle.color: Color.create("#B0B0B0")
                            }
                        }
                    }
                    Label {
                        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                        textStyle.fontSizeValue: prefs.textScale
                        text: page.sub ? (page.sub.active >= 0 ? qsTr("%1 members · %2 online").arg(Fmt.count(page.sub.subscribers)).arg(Fmt.count(page.sub.active)) : qsTr("%1 members").arg(Fmt.count(page.sub.subscribers))) : ""
                        textFormat: TextFormat.Plain
                        topMargin: ui.du(1.5)
                        textStyle.color: Color.create("#969696")
                    }
                    Button {
                        visible: session.state == "in"
                        text: page.subscribed ? qsTr("Unsubscribe") : qsTr("Subscribe")
                        enabled: page.subReq == ""
                        topMargin: ui.du(1)
                        horizontalAlignment: HorizontalAlignment.Fill
                        onClicked: {
                            page.toggleSub();
                        }
                    }
                    HtmlLabel {
                        visible: page.sub != undefined && page.sub.about != ""
                        text: page.sub ? page.sub.about : ""
                        topMargin: ui.du(2)
                        onLinkTapped: {
                            router.link(href);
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
