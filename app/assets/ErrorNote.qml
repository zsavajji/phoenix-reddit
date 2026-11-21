import bb.cascades 1.4

// What a page says when the engine answered with an error (or not at all): the text by error code,
// Retry, and a way to Settings when the key or the sign-in is what is wrong. `code` and `message`
// are the reply's; `message` is shown only for `reddit`, where it is Reddit's own text.
Container {
    id: note
    property string code: ""
    property string message: ""
    signal retry()
    horizontalAlignment: HorizontalAlignment.Fill
    leftPadding: ui.du(3)
    rightPadding: ui.du(3)
    topPadding: ui.du(4)
    bottomPadding: ui.du(2)

    function describe() {
        if (note.code == "no_client_id") {
            return qsTr("There is no Reddit API key yet. Set one up in Settings.");
        }
        if (note.code == "signed_out") {
            return qsTr("Sign in to Reddit in Settings to see this.");
        }
        if (note.code == "refused") {
            return qsTr("Reddit no longer accepts the API key or the sign-in. Check them in Settings.");
        }
        if (note.code == "network") {
            return qsTr("Reddit could not be reached. Check the connection and try again.");
        }
        if (note.code == "forbidden") {
            return qsTr("This is private, quarantined or banned, and cannot be shown.");
        }
        if (note.code == "not_found") {
            return qsTr("This does not exist (any more).");
        }
        if (note.code == "rate_limited") {
            return qsTr("Reddit asks for a pause. Try again in a minute.");
        }
        if (note.code == "unsupported") {
            return qsTr("This cannot be shown or played on this phone.");
        }
        if (note.code == "disconnected") {
            return qsTr("The engine is not connected.");
        }
        if (note.code == "reddit" && note.message != "") {
            return note.message;
        }
        return qsTr("Something went wrong (%1).").arg(note.code);
    }

    Label {
        textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
        textStyle.fontSizeValue: prefs.textScale
        text: note.describe()
        textFormat: TextFormat.Plain
        multiline: true
        horizontalAlignment: HorizontalAlignment.Center
        textStyle.textAlign: TextAlign.Center
    }
    Button {
        text: qsTr("Retry")
        topMargin: ui.du(2)
        horizontalAlignment: HorizontalAlignment.Fill
        onClicked: {
            note.retry();
        }
    }
    Button {
        visible: note.code == "no_client_id" || note.code == "refused" || note.code == "signed_out"
        text: qsTr("Settings")
        topMargin: ui.du(1)
        horizontalAlignment: HorizontalAlignment.Fill
        onClicked: {
            router.go("settings", {});
        }
    }
}
