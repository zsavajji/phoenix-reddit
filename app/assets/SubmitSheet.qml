import bb.cascades 1.4
import "format.js" as Fmt

// Submitting a post: the subreddit (filled in when opened from a sub's page), Text or Link, the
// title, the text or the address, NSFW and Spoiler. Post and Cancel are in the title bar; Post
// is off until the sub and the title are there (and the address looks like one). Reddit's own
// refusals ("you are doing that too much", "that sub does not allow links") are shown here, the
// text stays. On success the sheet closes and the new post opens. Opened through
// router.go("submit", {sub: "pics"}); made when asked for and gone when closed.
Sheet {
    id: sheet
    property string sub: ""             // given; the field starts from it
    property string subTyped: ""
    property string kind: "self"        // self or link
    property string titleTyped: ""
    property string textTyped: ""
    property string urlTyped: ""
    property string reqId: ""
    property string redditText: ""
    property bool sending: sheet.reqId != ""
    property bool urlBad: sheet.kind == "link" && sheet.urlTyped != "" && !Fmt.isWebUrl(sheet.urlTyped)
    property bool valid: Fmt.subName(sheet.subTyped) != "" && sheet.trimmed(sheet.titleTyped) != ""
                         && (sheet.kind == "self" || Fmt.isWebUrl(sheet.urlTyped))

    function trimmed(text) {
        return text.replace(/^\s+|\s+$/g, "");
    }

    function post() {
        if (!sheet.valid || sheet.sending) {
            return;
        }
        sheet.redditText = "";
        var fields = {
            "sub": Fmt.subName(sheet.subTyped),
            "kind": sheet.kind,
            "title": sheet.trimmed(sheet.titleTyped),
            "nsfw": nsfw.checked,
            "spoiler": spoiler.checked
        };
        if (sheet.kind == "link") {
            fields.url = sheet.trimmed(sheet.urlTyped);
        } else {
            fields.text = bodyField.text;
        }
        sheet.reqId = engine.request("submit", fields);
        if (sheet.reqId == "") {
            router.report("disconnected", "");
        }
    }

    function onReply(id, ok, result, code, message) {
        if (id == "" || id != sheet.reqId) {
            return;
        }
        sheet.reqId = "";
        if (!ok) {
            if (code == "reddit" && message) {
                sheet.redditText = message;
            } else {
                router.report(code, message);
            }
            return;
        }
        var made = result.id ? result.id : "";
        sheet.close();
        if (made != "") {
            router.go("post", {
                "postId": made
            });
        }
    }

    function show() {
        session.modal = true;
        engine.reply.connect(sheet.onReply);
        subField.text = sheet.sub;
        sheet.subTyped = sheet.sub;
        sheet.open();
    }

    onOpened: {
        // The sub when it is not given, else the title.
        if (sheet.sub == "") {
            subField.requestFocus();
        } else {
            titleField.requestFocus();
        }
    }

    onClosed: {
        session.modal = false;
        try {
            engine.reply.disconnect(sheet.onReply);
        } catch (e0) {
        }
        sheet.destroy();
    }

    Page {
        titleBar: TitleBar {
            title: qsTr("New post")
            dismissAction: ActionItem {
                title: qsTr("Cancel")
                enabled: !sheet.sending
                onTriggered: {
                    sheet.close();
                }
            }
            acceptAction: ActionItem {
                title: qsTr("Post")
                enabled: sheet.valid && !sheet.sending
                onTriggered: {
                    sheet.post();
                }
            }
        }
        ScrollView {
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                leftPadding: ui.du(2)
                rightPadding: ui.du(2)
                topPadding: ui.du(1.5)
                bottomPadding: ui.du(2)
                TextField {
                    id: subField
                    hintText: qsTr("Subreddit, such as r/pics")
                    clearButtonVisible: true
                    input.submitKey: SubmitKey.Next
                    input.flags: TextInputFlag.AutoCapitalizationOff | TextInputFlag.AutoCorrectionOff | TextInputFlag.SpellCheckOff | TextInputFlag.PredictionOff
                    onTextChanging: {
                        sheet.subTyped = text;
                    }
                    onTextChanged: {
                        sheet.subTyped = text;
                    }
                }
                SegmentedControl {
                    topMargin: ui.du(1.5)
                    Option {
                        text: qsTr("Text")
                        value: "self"
                        selected: true
                    }
                    Option {
                        text: qsTr("Link")
                        value: "link"
                    }
                    onSelectedValueChanged: {
                        sheet.kind = selectedValue;
                    }
                }
                TextField {
                    id: titleField
                    hintText: qsTr("Title")
                    topMargin: ui.du(1.5)
                    clearButtonVisible: true
                    maximumLength: 300
                    input.submitKey: SubmitKey.Next
                    onTextChanging: {
                        sheet.titleTyped = text;
                    }
                    onTextChanged: {
                        sheet.titleTyped = text;
                    }
                }
                TextArea {
                    id: bodyField
                    visible: sheet.kind == "self"
                    hintText: qsTr("Text (optional)")
                    topMargin: ui.du(1.5)
                    minHeight: ui.du(22)
                    onTextChanging: {
                        sheet.textTyped = text;
                    }
                    onTextChanged: {
                        sheet.textTyped = text;
                    }
                }
                TextField {
                    id: urlField
                    visible: sheet.kind == "link"
                    hintText: qsTr("https://")
                    topMargin: ui.du(1.5)
                    clearButtonVisible: true
                    inputMode: TextFieldInputMode.Url
                    input.flags: TextInputFlag.AutoCapitalizationOff | TextInputFlag.AutoCorrectionOff | TextInputFlag.SpellCheckOff | TextInputFlag.PredictionOff
                    onTextChanging: {
                        sheet.urlTyped = text;
                    }
                    onTextChanged: {
                        sheet.urlTyped = text;
                    }
                }
                Label {
                    visible: sheet.urlBad
                    text: qsTr("The address must begin with http:// or https://")
                    textFormat: TextFormat.Plain
                    multiline: true
                    topMargin: ui.du(0.5)
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create("#FF6B6B")
                }
                Container {
                    topMargin: ui.du(2)
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Label {
                        text: qsTr("NSFW")
                        textFormat: TextFormat.Plain
                        verticalAlignment: VerticalAlignment.Center
                        layoutProperties: StackLayoutProperties {
                            spaceQuota: 1
                        }
                    }
                    ToggleButton {
                        id: nsfw
                        verticalAlignment: VerticalAlignment.Center
                    }
                }
                Container {
                    topMargin: ui.du(1)
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Label {
                        text: qsTr("Spoiler")
                        textFormat: TextFormat.Plain
                        verticalAlignment: VerticalAlignment.Center
                        layoutProperties: StackLayoutProperties {
                            spaceQuota: 1
                        }
                    }
                    ToggleButton {
                        id: spoiler
                        verticalAlignment: VerticalAlignment.Center
                    }
                }
                Label {
                    visible: sheet.redditText != ""
                    text: sheet.redditText
                    textFormat: TextFormat.Plain
                    multiline: true
                    topMargin: ui.du(2)
                    textStyle.color: Color.create("#FF6B6B")
                }
                ActivityIndicator {
                    running: sheet.sending
                    horizontalAlignment: HorizontalAlignment.Center
                    topMargin: ui.du(2)
                    preferredWidth: ui.du(5)
                    preferredHeight: ui.du(5)
                }
            }
        }
    }
}
