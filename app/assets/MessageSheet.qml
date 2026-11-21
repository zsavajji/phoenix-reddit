import bb.cascades 1.4

// A private message to a user (`compose`): to (filled in when opened from a user's page), subject,
// text. Send and Cancel are in the title bar; Send is off until all three are there. Reddit's own
// refusals are shown here and the text stays. Opened through router.go("pm", {to: "name"}); made
// when asked for and gone when closed.
Sheet {
    id: sheet
    property string to: ""
    property string toTyped: ""
    property string subjectTyped: ""
    property string textTyped: ""
    property string reqId: ""
    property string redditText: ""
    property bool sending: sheet.reqId != ""
    property bool valid: sheet.trimmed(sheet.toTyped) != "" && sheet.trimmed(sheet.subjectTyped) != ""
                         && sheet.trimmed(sheet.textTyped) != ""

    function trimmed(text) {
        return text.replace(/^\s+|\s+$/g, "");
    }

    function send() {
        if (!sheet.valid || sheet.sending) {
            return;
        }
        sheet.redditText = "";
        sheet.reqId = engine.request("compose", {
            "to": sheet.trimmed(sheet.toTyped).replace(/^\/?u\//, ""),
            "subject": sheet.trimmed(sheet.subjectTyped),
            "text": bodyField.text
        });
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
        router.say(qsTr("Message sent"));
        sheet.close();
    }

    function show() {
        session.modal = true;
        engine.reply.connect(sheet.onReply);
        toField.text = sheet.to;
        sheet.toTyped = sheet.to;
        sheet.open();
    }

    onOpened: {
        if (sheet.to == "") {
            toField.requestFocus();
        } else {
            subjectField.requestFocus();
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
            title: qsTr("New message")
            dismissAction: ActionItem {
                title: qsTr("Cancel")
                enabled: !sheet.sending
                onTriggered: {
                    sheet.close();
                }
            }
            acceptAction: ActionItem {
                title: qsTr("Send")
                enabled: sheet.valid && !sheet.sending
                onTriggered: {
                    sheet.send();
                }
            }
        }
        Container {
            layout: StackLayout {
            }
            horizontalAlignment: HorizontalAlignment.Fill
            leftPadding: ui.du(2)
            rightPadding: ui.du(2)
            topPadding: ui.du(1.5)
            bottomPadding: ui.du(1)
            TextField {
                id: toField
                hintText: qsTr("To (user name)")
                clearButtonVisible: true
                input.submitKey: SubmitKey.Next
                input.flags: TextInputFlag.AutoCapitalizationOff | TextInputFlag.AutoCorrectionOff | TextInputFlag.SpellCheckOff | TextInputFlag.PredictionOff
                onTextChanging: {
                    sheet.toTyped = text;
                }
                onTextChanged: {
                    sheet.toTyped = text;
                }
            }
            TextField {
                id: subjectField
                hintText: qsTr("Subject")
                topMargin: ui.du(1.5)
                clearButtonVisible: true
                maximumLength: 100
                input.submitKey: SubmitKey.Next
                onTextChanging: {
                    sheet.subjectTyped = text;
                }
                onTextChanged: {
                    sheet.subjectTyped = text;
                }
            }
            TextArea {
                id: bodyField
                hintText: qsTr("Message")
                topMargin: ui.du(1.5)
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                onTextChanging: {
                    sheet.textTyped = text;
                }
                onTextChanged: {
                    sheet.textTyped = text;
                }
            }
            Label {
                visible: sheet.redditText != ""
                text: sheet.redditText
                textFormat: TextFormat.Plain
                multiline: true
                textStyle.color: Color.create("#FF6B6B")
            }
            ActivityIndicator {
                running: sheet.sending
                horizontalAlignment: HorizontalAlignment.Center
                preferredWidth: ui.du(5)
                preferredHeight: ui.du(5)
            }
        }
    }
}
