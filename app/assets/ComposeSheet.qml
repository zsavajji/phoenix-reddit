import bb.cascades 1.4

// Writing a comment, a reply or an edit (and a reply to a message): a sheet with the quoted parent
// above a multi-line field. Send and Cancel are in the title bar; Send is off while the text is empty
// or a request is out. On a failure the text stays. Opened through router.go("compose", props) by a
// page, which gets the answer through router.sheetDone(tag, result): the sheet's `kind`, its
// `target`, and what the engine answered (comment, post or msg). Made when asked for and gone
// when closed (it sets session.modal while it is up: the pages' letter keys stand down).
// props: tag; kind: "comment" (on a post), "reply" (to a comment or a message), "edit" (a
// comment), "editpost" (a self post); target: the fullname of the parent, or of what is edited;
// quoteAuthor, quoteText: the parent, plain; initial: the text to start from (an edit's source).
Sheet {
    id: sheet
    property string tag: ""
    property string kind: "comment"
    property string target: ""
    property string quoteAuthor: ""
    property string quoteText: ""
    property string initial: ""
    property string typed: ""           // what is in the field
    property string reqId: ""
    property string redditText: ""      // Reddit's own refusal, shown here
    property bool sending: sheet.reqId != ""
    property bool canSend: !sheet.sending && sheet.typed.replace(/^\s+|\s+$/g, "") != ""

    function heading() {
        if (sheet.kind == "reply") {
            return qsTr("Reply");
        }
        if (sheet.kind == "edit") {
            return qsTr("Edit comment");
        }
        if (sheet.kind == "editpost") {
            return qsTr("Edit post");
        }
        return qsTr("Comment");
    }

    function send() {
        if (!sheet.canSend) {
            return;
        }
        sheet.redditText = "";
        var editing = sheet.kind == "edit" || sheet.kind == "editpost";
        var fields = {
            "text": field.text
        };
        fields[editing ? "name" : "parent"] = sheet.target;
        sheet.reqId = engine.request(editing ? "edit" : "comment", fields);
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
        var answer = {
            "kind": sheet.kind,
            "target": sheet.target
        };
        if (result.comment) {
            answer.comment = result.comment;
        }
        if (result.post) {
            answer.post = result.post;
        }
        if (result.msg) {
            answer.msg = result.msg;
        }
        router.done(sheet.tag, answer);
        sheet.close();
    }

    function show() {
        session.modal = true;
        engine.reply.connect(sheet.onReply);
        field.text = sheet.initial;
        sheet.typed = sheet.initial;
        sheet.open();
    }

    onOpened: {
        field.requestFocus();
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
            title: sheet.heading()
            dismissAction: ActionItem {
                title: qsTr("Cancel")
                enabled: !sheet.sending
                onTriggered: {
                    sheet.close();
                }
            }
            acceptAction: ActionItem {
                title: qsTr("Send")
                enabled: sheet.canSend
                onTriggered: {
                    sheet.send();
                }
            }
        }
        Container {
            layout: StackLayout {
            }
            horizontalAlignment: HorizontalAlignment.Fill
            // The parent, quoted: who wrote it and its first lines.
            Container {
                visible: sheet.quoteText != "" || sheet.quoteAuthor != ""
                horizontalAlignment: HorizontalAlignment.Fill
                leftPadding: ui.du(2)
                rightPadding: ui.du(2)
                topPadding: ui.du(1)
                bottomPadding: ui.du(1)
                background: Color.create("#1E1E1E")
                Label {
                    visible: sheet.quoteAuthor != ""
                    text: sheet.quoteAuthor
                    textFormat: TextFormat.Plain
                    topMargin: 0
                    bottomMargin: 0
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.fontWeight: FontWeight.W500
                    textStyle.color: Color.create("#B0B0B0")
                }
                Label {
                    visible: sheet.quoteText != ""
                    text: sheet.quoteText
                    textFormat: TextFormat.Plain
                    multiline: true
                    autoSize.maxLineCount: 3
                    topMargin: 0
                    bottomMargin: 0
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create("#969696")
                }
            }
            TextArea {
                id: field
                horizontalAlignment: HorizontalAlignment.Fill
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                hintText: sheet.kind == "reply" ? qsTr("Your reply") : qsTr("Your comment")
                onTextChanging: {
                    sheet.typed = text;
                }
                onTextChanged: {
                    sheet.typed = text;
                }
            }
            Label {
                visible: sheet.redditText != ""
                text: sheet.redditText
                textFormat: TextFormat.Plain
                multiline: true
                leftMargin: ui.du(2)
                rightMargin: ui.du(2)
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
