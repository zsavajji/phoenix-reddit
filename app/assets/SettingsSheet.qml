import bb.cascades 1.4
import bb.system 1.2

// Settings, from the application menu or a "Set up" button: the Reddit API key, the account
// (sign in on another device's browser, or on this phone's), what the app shows, the cache.
// Created when asked for and gone when closed; each choice is saved as it is made (the key by the
// engine, the rest by `prefs`).
Sheet {
    id: sheet
    property string keyReq: ""
    property string signinReq: ""
    property string signoutReq: ""
    property string cacheReq: ""
    property string keyNote: ""         // the answer to Save: "" or what to tell
    property bool firstKey: false       // this Save sets the first key: "You are set up" follows it
    property bool keyHidden: false      // a key is saved: asterisks stand for it until "Change key"
    property bool keyBad: false
    property bool signinOn: false       // the setup page is up (until signed in, Cancel, or the sheet closes)
    property string signinUrl: ""
    property string signinLocal: ""
    property string signinError: ""
    property string signedNote: ""
    property int capMb: 0
    property bool filling: true         // the controls are being set from stored values (true until show() has set them: the options fire a change as they are made)

    function keyText(code, message) {
        if (code == "refused") {
            return qsTr("Reddit does not know this key.");
        }
        if (code == "network") {
            return qsTr("Reddit could not be reached. Check the connection and try again.");
        }
        if (code == "disconnected") {
            return qsTr("The engine is not connected.");
        }
        return message ? message : code;
    }

    function saveKey() {
        sheet.keyNote = "";
        sheet.keyBad = false;
        var typed = field.text.replace(/^\s+|\s+$/g, "");
        if (typed == "") {
            // An empty field is not "forget the key": it is empty whenever a key is saved.
            sheet.keyBad = true;
            sheet.keyNote = qsTr("Enter a key.");
            return;
        }
        sheet.firstKey = session.state == "none";
        sheet.keyReq = engine.request("account", {
            "client_id": typed
        });
        if (sheet.keyReq == "") {
            sheet.keyBad = true;
            sheet.keyNote = sheet.keyText("disconnected", "");
        }
    }

    function startSignin() {
        sheet.signinError = "";
        sheet.signedNote = "";
        sheet.signinReq = engine.request("signin_start", {});
        if (sheet.signinReq == "") {
            sheet.signinError = sheet.keyText("disconnected", "");
        }
    }

    function stopSignin() {
        if (sheet.signinOn) {
            sheet.signinOn = false;
            engine.request("signin_stop", {});
        }
    }

    function onReply(id, ok, result, code, message) {
        if (id == "") {
            return;
        }
        if (id == sheet.keyReq) {
            sheet.keyReq = "";
            sheet.keyBad = !ok;
            sheet.keyNote = ok ? qsTr("Saved.") : sheet.keyText(code, message);
            if (ok) {
                // Saved: the key is not shown again.
                field.text = "";
                sheet.keyHidden = true;
            }
            // The first key the app gets: say that it is ready, and offer the way out of here.
            if (ok && sheet.firstKey && result.state && result.state != "none") {
                setUpDialog.show();
            }
            sheet.firstKey = false;
        } else if (id == sheet.signinReq) {
            sheet.signinReq = "";
            if (ok) {
                sheet.signinUrl = result.url ? result.url : "";
                sheet.signinLocal = result.local_url ? result.local_url : "";
                sheet.signinOn = true;
            } else {
                sheet.signinError = code == "network" ? qsTr("The sign-in page could not be started.") : sheet.keyText(code, message);
            }
        } else if (id == sheet.signoutReq) {
            sheet.signoutReq = "";
        } else if (id == sheet.cacheReq) {
            sheet.cacheReq = "";
            if (ok) {
                sheet.capMb = result.cap_mb;
                cacheUse.text = qsTr("%1 MB used of %2 MB").arg(Math.round(result.bytes / 1048576)).arg(result.cap_mb);
                sheet.filling = true;
                for (var i = 0; i < cacheSize.count(); i ++) {
                    if (cacheSize.at(i).value == result.cap_mb) {
                        cacheSize.selectedIndex = i;
                    }
                }
                sheet.filling = false;
            }
        }
    }

    // The sign-in ends as an `account` event: signed in (or the engine's `error`).
    function onEvent(name, fields) {
        if (name != "account" || !sheet.signinOn) {
            return;
        }
        if (fields.state == "in") {
            sheet.signedNote = qsTr("Signed in as u/%1").arg(fields.name);
            sheet.stopSignin();
        } else if (fields.error) {
            sheet.signinError = fields.error;
        }
    }

    function onCheckFailed() {
        router.say(qsTr("Could not set the check"));
    }

    function show() {
        session.modal = true;
        engine.reply.connect(sheet.onReply);
        engine.event.connect(sheet.onEvent);
        checker.failed.connect(sheet.onCheckFailed);
        field.text = "";
        sheet.keyHidden = session.clientId != "";
        sheet.filling = true;
        blur.checked = prefs.get("blurNsfw", true);
        var size = prefs.get("textSize", 0);
        textSize.selectedIndex = size < 0 ? 0 : (size > 0 ? 2 : 1);
        var h = prefs.get("videoHeight", 480);
        quality.selectedIndex = h == 360 ? 0 : (h == 720 ? 2 : 1);
        var every = prefs.get("checkMinutes", 0);
        checkEvery.selectedIndex = 0;
        for (var i = 0; i < checkEvery.count(); i ++) {
            if (checkEvery.at(i).value == every) {
                checkEvery.selectedIndex = i;
            }
        }
        sheet.filling = false;
        sheet.cacheReq = engine.request("cache", {});
        sheet.open();
    }

    onClosed: {
        session.modal = false;
        sheet.stopSignin();
        try {
            engine.reply.disconnect(sheet.onReply);
        } catch (e0) {
        }
        try {
            engine.event.disconnect(sheet.onEvent);
        } catch (e1) {
        }
        try {
            checker.failed.disconnect(sheet.onCheckFailed);
        } catch (e2) {
        }
        sheet.destroy();
    }

    Page {
        titleBar: TitleBar {
            title: qsTr("Settings")
            dismissAction: ActionItem {
                title: qsTr("Close")
                onTriggered: {
                    sheet.close();
                }
            }
        }
        ScrollView {
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                Header {
                    title: qsTr("Reddit API key")
                }
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    leftPadding: ui.du(2)
                    rightPadding: ui.du(2)
                    topPadding: ui.du(1)
                    bottomPadding: ui.du(2)
                    Label {
                        text: qsTr("Reddit requires each user to bring their own key. At reddit.com/prefs/apps make an app of the type \"installed app\" with the redirect URI http://127.0.0.1:8970/cb, and paste its client ID here (the short text under the app's name).")
                        textFormat: TextFormat.Plain
                        multiline: true
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                        textStyle.color: Color.create("#969696")
                    }
                    // A saved key: asterisks for it, and the way to put another in its place.
                    Label {
                        visible: sheet.keyHidden
                        text: qsTr("Key: %1").arg("************")
                        textFormat: TextFormat.Plain
                        topMargin: ui.du(1.5)
                    }
                    Button {
                        visible: sheet.keyHidden
                        text: qsTr("Change key")
                        topMargin: ui.du(1.5)
                        horizontalAlignment: HorizontalAlignment.Fill
                        onClicked: {
                            sheet.keyNote = "";
                            sheet.keyHidden = false;
                            field.requestFocus();
                        }
                    }
                    TextField {
                        id: field
                        visible: !sheet.keyHidden
                        hintText: qsTr("Client ID")
                        topMargin: ui.du(1.5)
                        clearButtonVisible: true
                        input.submitKey: SubmitKey.Done
                        input.flags: TextInputFlag.AutoCapitalizationOff | TextInputFlag.AutoCorrectionOff | TextInputFlag.SpellCheckOff | TextInputFlag.PredictionOff
                    }
                    Button {
                        visible: !sheet.keyHidden
                        text: qsTr("Save")
                        topMargin: ui.du(1.5)
                        horizontalAlignment: HorizontalAlignment.Fill
                        enabled: sheet.keyReq == ""
                        onClicked: {
                            sheet.saveKey();
                        }
                    }
                    Label {
                        visible: sheet.keyNote != ""
                        text: sheet.keyNote
                        textFormat: TextFormat.Plain
                        multiline: true
                        topMargin: ui.du(1)
                        textStyle.color: sheet.keyBad ? Color.create("#FF6B6B") : Color.create("#4CC38A")
                    }
                }
                Header {
                    title: qsTr("Account")
                }
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    leftPadding: ui.du(2)
                    rightPadding: ui.du(2)
                    topPadding: ui.du(1)
                    bottomPadding: ui.du(2)
                    Label {
                        text: session.state == "in" ? qsTr("Signed in as u/%1").arg(session.name) : (session.state == "anon" ? qsTr("Not signed in: Reddit is read as a guest.") : qsTr("Set the API key first."))
                        textFormat: TextFormat.Plain
                        multiline: true
                    }
                    Label {
                        visible: sheet.signedNote != "" && session.state != "in"
                        text: sheet.signedNote
                        textFormat: TextFormat.Plain
                        topMargin: ui.du(1)
                    }
                    Label {
                        visible: sheet.signinError != ""
                        text: sheet.signinError
                        textFormat: TextFormat.Plain
                        multiline: true
                        topMargin: ui.du(1)
                        textStyle.color: Color.create("#FF6B6B")
                    }
                    Button {
                        visible: session.state == "anon" && !sheet.signinOn
                        text: qsTr("Sign in")
                        topMargin: ui.du(1.5)
                        horizontalAlignment: HorizontalAlignment.Fill
                        enabled: sheet.signinReq == ""
                        onClicked: {
                            sheet.startSignin();
                        }
                    }
                    Container {
                        visible: sheet.signinOn
                        horizontalAlignment: HorizontalAlignment.Fill
                        topMargin: ui.du(1.5)
                        Label {
                            visible: sheet.signinUrl != ""
                            text: qsTr("Open this address in a browser on a computer or phone on the same Wi-Fi, and follow the page:")
                            textFormat: TextFormat.Plain
                            multiline: true
                        }
                        Label {
                            visible: sheet.signinUrl != ""
                            text: sheet.signinUrl
                            textFormat: TextFormat.Plain
                            multiline: true
                            textStyle.fontSize: FontSize.XLarge
                            textStyle.color: ui.palette.primary
                        }
                        Label {
                            visible: sheet.signinUrl == ""
                            text: qsTr("This phone has no Wi-Fi address, so another device cannot reach it. Join a Wi-Fi network to sign in from another device, or use the button below.")
                            textFormat: TextFormat.Plain
                            multiline: true
                        }
                        Button {
                            text: qsTr("Open on this phone")
                            topMargin: ui.du(1.5)
                            horizontalAlignment: HorizontalAlignment.Fill
                            onClicked: {
                                opener.openUrl(sheet.signinLocal);
                            }
                        }
                        Label {
                            text: qsTr("This page waits here until you are signed in.")
                            textFormat: TextFormat.Plain
                            multiline: true
                            topMargin: ui.du(1)
                            textStyle.base: SystemDefaults.TextStyles.SmallText
                            textStyle.color: Color.create("#969696")
                        }
                        Button {
                            text: qsTr("Cancel")
                            topMargin: ui.du(1)
                            horizontalAlignment: HorizontalAlignment.Fill
                            onClicked: {
                                sheet.stopSignin();
                            }
                        }
                    }
                    Button {
                        visible: session.state == "in"
                        text: qsTr("Sign out")
                        color: Color.create("#CC0000")
                        topMargin: ui.du(1.5)
                        horizontalAlignment: HorizontalAlignment.Fill
                        onClicked: {
                            sheet.signoutReq = engine.request("account", {
                                "sign_out": true
                            });
                        }
                    }
                }
                Header {
                    title: qsTr("Display")
                }
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    leftPadding: ui.du(2)
                    rightPadding: ui.du(2)
                    topPadding: ui.du(1)
                    bottomPadding: ui.du(2)
                    Container {
                        layout: StackLayout {
                            orientation: LayoutOrientation.LeftToRight
                        }
                        Label {
                            text: qsTr("Blur NSFW and spoiler thumbnails")
                            textFormat: TextFormat.Plain
                            multiline: true
                            verticalAlignment: VerticalAlignment.Center
                            layoutProperties: StackLayoutProperties {
                                spaceQuota: 1
                            }
                        }
                        ToggleButton {
                            id: blur
                            verticalAlignment: VerticalAlignment.Center
                            onCheckedChanged: {
                                if (!sheet.filling) {
                                    prefs.set("blurNsfw", checked);
                                }
                            }
                        }
                    }
                    // Lists, posts and comments: smaller text for a denser screen, or bigger.
                    DropDown {
                        id: textSize
                        title: qsTr("Text size")
                        topMargin: ui.du(2)
                        Option {
                            text: qsTr("Small")
                            value: -1
                        }
                        Option {
                            text: qsTr("Normal")
                            value: 0
                        }
                        Option {
                            text: qsTr("Big")
                            value: 1
                        }
                        onSelectedIndexChanged: {
                            if (!sheet.filling && textSize.selectedIndex >= 0) {
                                prefs.set("textSize", textSize.selectedValue);
                            }
                        }
                    }
                    DropDown {
                        id: quality
                        title: qsTr("Video quality")
                        topMargin: ui.du(2)
                        Option {
                            text: qsTr("360p")
                            value: 360
                        }
                        Option {
                            text: qsTr("480p")
                            value: 480
                        }
                        Option {
                            text: qsTr("720p")
                            value: 720
                        }
                        onSelectedIndexChanged: {
                            if (!sheet.filling && quality.selectedIndex >= 0) {
                                prefs.set("videoHeight", quality.selectedValue);
                            }
                        }
                    }
                }
                Header {
                    title: qsTr("Notifications")
                }
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    leftPadding: ui.du(2)
                    rightPadding: ui.du(2)
                    topPadding: ui.du(1)
                    bottomPadding: ui.du(2)
                    DropDown {
                        id: checkEvery
                        title: qsTr("Check for new messages")
                        Option {
                            text: qsTr("No")
                            value: 0
                        }
                        Option {
                            text: qsTr("Every 30 minutes")
                            value: 30
                        }
                        Option {
                            text: qsTr("Every hour")
                            value: 60
                        }
                        Option {
                            text: qsTr("Every 2 hours")
                            value: 120
                        }
                        Option {
                            text: qsTr("Every 4 hours")
                            value: 240
                        }
                        onSelectedIndexChanged: {
                            if (!sheet.filling && checkEvery.selectedIndex >= 0) {
                                prefs.set("checkMinutes", checkEvery.selectedValue);
                                checker.apply(checkEvery.selectedValue);
                            }
                        }
                    }
                    Label {
                        text: qsTr("Replies, mentions and private messages. Reddit Chat is not included.")
                        textFormat: TextFormat.Plain
                        multiline: true
                        topMargin: ui.du(1.5)
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                        textStyle.color: Color.create("#969696")
                    }
                }
                Header {
                    title: qsTr("Storage")
                }
                Container {
                    horizontalAlignment: HorizontalAlignment.Fill
                    leftPadding: ui.du(2)
                    rightPadding: ui.du(2)
                    topPadding: ui.du(1)
                    bottomPadding: ui.du(2)
                    Label {
                        text: qsTr("Pictures and videos are kept on the phone so they show again without the network. The least recently used go first when the space is full.")
                        textFormat: TextFormat.Plain
                        multiline: true
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                        textStyle.color: Color.create("#969696")
                    }
                    Label {
                        id: cacheUse
                        text: ""
                        textFormat: TextFormat.Plain
                        topMargin: ui.du(1.5)
                    }
                    DropDown {
                        id: cacheSize
                        title: qsTr("Space")
                        topMargin: ui.du(1.5)
                        Option {
                            text: qsTr("%1 MB").arg(128)
                            value: 128
                        }
                        Option {
                            text: qsTr("%1 MB").arg(256)
                            value: 256
                        }
                        Option {
                            text: qsTr("%1 MB").arg(512)
                            value: 512
                        }
                        Option {
                            text: qsTr("%1 MB").arg(1024)
                            value: 1024
                        }
                        onSelectedIndexChanged: {
                            if (sheet.filling || sheet.capMb == 0 || cacheSize.selectedIndex < 0 || cacheSize.selectedValue == sheet.capMb) {
                                return;
                            }
                            sheet.cacheReq = engine.request("cache", {
                                "cap_mb": cacheSize.selectedValue
                            });
                        }
                    }
                    Button {
                        text: qsTr("Clear cache")
                        topMargin: ui.du(1.5)
                        horizontalAlignment: HorizontalAlignment.Fill
                        onClicked: {
                            sheet.cacheReq = engine.request("cache", {
                                "clear": true
                            });
                        }
                    }
                }
            }
        }
    }

    attachedObjects: [
        SystemDialog {
            id: setUpDialog
            title: qsTr("You are set up")
            body: qsTr("Phoenix can read Reddit now. To vote, comment and see your own front page, sign in from Settings.")
            confirmButton.label: qsTr("Go to Home")
            cancelButton.label: qsTr("Stay in Settings")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection) {
                    router.go("home", {});
                    sheet.close();
                }
            }
        }
    ]
}
