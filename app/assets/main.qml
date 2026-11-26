import bb.cascades 1.4
import bb.system 1.2

// The root: five tabs in the tab menu (the one that slides in from the left), Home, Subreddits,
// Search, Inbox (only with an account) and Profile, each a NavigationPane; what a row or a link opens is pushed on the tab that is open (activePane).
// Pages far from this file (rows, comments, links in Label HTML) cannot see its ids: they call
// router.go(page, properties) or router.link(url), which arrive here. Each tab is loaded by a
// delegate, so a fault in one costs that tab and not the app's start.
TabbedPane {
    id: root
    // The tabs are in the tab menu, the one that slides in from the left (as HyperBerry's Chats,
    // Calls and Stories), not on the action bar (the user, 2026-11-21): there are five with the
    // Inbox, more than a bar holds without shuffling them, and a page's own actions get the bar.
    showTabsOnActionBar: false
    // route request id -> the url asked about, for the answer
    property variant routes
    // The account's icon, as a cached file, for the active frame.
    property string coverIcon: ""
    // The new-messages notification was tapped and the Inbox is not on screen for it yet.
    property bool inboxAsked: false

    function refreshCoverIcon() {
        root.coverIcon = session.iconUrl != "" ? thumbs.file(session.iconUrl) : "";
    }

    function onCoverThumb(url, file) {
        if (url == session.iconUrl) {
            root.coverIcon = file;
        }
    }

    function retire(page) {
        if (page.cleanup) {
            page.cleanup();
        }
        page.destroy();
    }

    // What an engine error says to the user: Reddit's own words for `reddit` (a dialog when long),
    // a toast with a way to Settings for a signed-out account, a short text of ours for the rest.
    function failText(code, message) {
        if (code == "reddit") {
            return message ? message : qsTr("Reddit refused this.");
        }
        if (code == "rate_limited") {
            return qsTr("Reddit asks for a pause. Try again in a minute.");
        }
        if (code == "forbidden") {
            return qsTr("You are not allowed to do this here.");
        }
        if (code == "network") {
            return qsTr("Reddit could not be reached.");
        }
        if (code == "disconnected") {
            return qsTr("The engine is not connected.");
        }
        if (code == "not_found") {
            return qsTr("This does not exist (any more).");
        }
        if (code == "no_client_id" || code == "refused") {
            return qsTr("Check the API key and the sign-in in Settings.");
        }
        return qsTr("Something went wrong (%1).").arg(code);
    }

    function showFailure(code, message) {
        if (code == "signed_out") {
            // A guest's tap on something an account does (a vote, Save, Reply): asked, each time.
            signDialog.show();
            return;
        }
        var text = root.failText(code, message);
        if (text.length > 90) {
            longNote.body = text;
            longNote.show();
        } else {
            notice.body = text;
            notice.show();
        }
    }

    function say(text) {
        notice.body = text;
        notice.show();
    }

    // The page tagged `tag` goes if it is the one on top (it deleted what it showed).
    function popPage(tag) {
        var nav = root.activePane;
        if (nav && nav.top && nav.top.tag == tag) {
            nav.pop();   // the tab's onPopTransitionEnded retires it
        }
    }

    // The Subreddits tab to the front, for the page that waits to be shown (a changed subscription).
    function tabShown() {
        router.tab(root.activeTab == subsTab ? "subs" : (root.activeTab == inboxTab ? "inbox" : "other"));
    }

    // A tap on the notification: the Inbox tab to the front, loaded afresh. At a cold start the
    // account is not known yet, and the tab waits for it.
    function askInbox() {
        root.inboxAsked = true;
        root.showAskedInbox();
    }

    function showAskedInbox() {
        if (!root.inboxAsked || session.state != "in") {
            return;
        }
        root.inboxAsked = false;
        if (root.activeTab == inboxTab) {
            root.tabShown();
        } else {
            root.activeTab = inboxTab;   // onActiveTabChanged tells it
        }
    }

    function delegateFailed(message) {
        if (message != "") {
            notice.body = message;
            notice.show();
        }
    }

    // `signin`: with the sign-in already started (its address on the sheet), for a guest who said yes.
    function openSettings(signin) {
        var sheet = settingsDef.createObject();
        if (sheet) {
            sheet.show();
            if (signin && session.state == "anon") {
                sheet.startSignin();
            }
        }
    }

    // Makes the page, sets its properties, pushes it on the open tab and starts it (after the push:
    // the video page needs that).
    function goPage(name, props) {
        if (name == "settings") {
            root.openSettings();
            return;
        }
        if (name == "home") {
            root.activeTab = homeTab;
            return;
        }
        var sdef = name == "compose" ? composeDef : (name == "submit" ? submitDef : (name == "pm" ? pmDef : null));
        if (sdef) {
            // A sheet: made, given its properties and shown; it destroys itself when closed.
            var sheet = sdef.createObject();
            if (sheet) {
                for (var sk in props) {
                    sheet[sk] = props[sk];
                }
                sheet.show();
            }
            return;
        }
        var def = name == "post" ? postDef : (name == "list" ? listDef : (name == "image" ? imageDef : (name == "video" ? videoDef : (name == "about" ? aboutDef : (name == "inbox" ? inboxDef : (name == "message" ? messageDef : (name == "userabout" ? userAboutDef : (name == "appabout" ? appAboutDef : null))))))));
        var nav = root.activePane;
        if (!def || !nav || !nav.push) {
            return;
        }
        var page = def.createObject();
        if (!page) {
            notice.body = qsTr("This page could not be opened.");
            notice.show();
            return;
        }
        for (var key in props) {
            page[key] = props[key];
        }
        nav.push(page);
        if (page.start) {
            page.start();
        }
    }

    // Where a link leads is the engine's to say (`route`, no network); the answer comes to onReply.
    function openLink(url) {
        if (!url) {
            return;
        }
        var id = engine.request("route", {
            "url": url
        });
        if (id == "") {
            root.fallback(url);
            return;
        }
        // A variant property hands out copies: change one and put it back.
        var m = root.routes;
        m[id] = url;
        root.routes = m;
    }

    // The engine could not say: an absolute address goes to the system.
    function fallback(url) {
        if (url.indexOf("http") == 0) {
            opener.openUrl(url);
        } else {
            notice.body = qsTr("The engine is not connected.");
            notice.show();
        }
    }

    function onReply(id, ok, result, code, message) {
        if (id == "" || root.routes[id] === undefined) {
            return;
        }
        var url = root.routes[id];
        var m = root.routes;
        delete m[id];
        root.routes = m;
        if (!ok) {
            root.fallback(url);
            return;
        }
        var kind = result.kind;
        if (kind == "post") {
            root.goPage("post", {
                "postId": result.id,
                "comment": result.comment ? result.comment : "",
                "context": result.context ? result.context : 0
            });
        } else if (kind == "sub") {
            root.goPage("list", {
                "path": "/r/" + result.name + "/hot",
                "title": "r/" + result.name,
                "sub": result.name
            });
        } else if (kind == "user") {
            root.goPage("list", {
                "path": "/user/" + result.name + "/submitted",
                "title": "u/" + result.name,
                "user": result.name
            });
        } else if (kind == "image") {
            root.goPage("image", {
                "items": [{
                    "preview": {
                        "url": result.url
                    },
                    "full": {
                        "url": result.url
                    },
                    "caption": "",
                    "link": result.url,
                    "media": ""
                }],
                "index": 0,
                "title": ""
            });
        } else if (kind == "video") {
            root.goPage("video", {
                "media": result.media,
                "gif": false,
                "title": "",
                "preview": ""
            });
        } else {
            opener.openUrl(result.url ? result.url : url);
        }
    }

    Menu.definition: MenuDefinition {
        actions: [
            ActionItem {
                title: qsTr("About")
                imageSource: "asset:///images/ic_info.png"
                onTriggered: {
                    root.goPage("appabout", {});
                }
            }
        ]
        settingsAction: SettingsActionItem {
            onTriggered: {
                root.openSettings();
            }
        }
    }

    Tab {
        id: homeTab
        title: qsTr("Home")
        imageSource: "asset:///images/ic_home.png"
        delegateActivationPolicy: TabDelegateActivationPolicy.ActivateWhenSelected
        delegate: Delegate {
            source: "HomeTab.qml"
            onErrorMessageChanged: {
                root.delegateFailed(errorMessage);
            }
        }
    }

    Tab {
        id: subsTab
        title: qsTr("Subreddits")
        imageSource: "asset:///images/ic_subs.png"
        delegateActivationPolicy: TabDelegateActivationPolicy.ActivateWhenSelected
        delegate: Delegate {
            source: "SubsTab.qml"
            onErrorMessageChanged: {
                root.delegateFailed(errorMessage);
            }
        }
    }

    Tab {
        title: qsTr("Search")
        imageSource: "asset:///images/ic_search.png"
        delegateActivationPolicy: TabDelegateActivationPolicy.ActivateWhenSelected
        delegate: Delegate {
            source: "SearchTab.qml"
            onErrorMessageChanged: {
                root.delegateFailed(errorMessage);
            }
        }
    }

    // Only with an account: replies, mentions and messages, with the unread count beside it.
    Tab {
        id: inboxTab
        title: qsTr("Inbox")
        imageSource: "asset:///images/ic_inbox.png"
        enabled: session.state == "in"
        unreadContentCount: session.state == "in" ? session.inboxCount : 0
        newContentAvailable: session.state == "in" && session.inboxCount > 0
        delegateActivationPolicy: TabDelegateActivationPolicy.ActivateWhenSelected
        delegate: Delegate {
            source: "InboxTab.qml"
            onErrorMessageChanged: {
                root.delegateFailed(errorMessage);
            }
        }
    }

    Tab {
        title: qsTr("Profile")
        imageSource: "asset:///images/ic_user.png"
        delegateActivationPolicy: TabDelegateActivationPolicy.ActivateWhenSelected
        delegate: Delegate {
            source: "AccountTab.qml"
            onErrorMessageChanged: {
                root.delegateFailed(errorMessage);
            }
        }
    }

    onCreationCompleted: {
        root.routes = {};
        engine.reply.connect(root.onReply);
        router.linkRequested.connect(root.openLink);
        router.pageRequested.connect(root.goPage);
        router.failure.connect(root.showFailure);
        router.notice.connect(root.say);
        router.popRequested.connect(root.popPage);
        thumbs.ready.connect(root.onCoverThumb);
        session.changed.connect(root.refreshCoverIcon);
        session.changed.connect(root.showAskedInbox);
        checker.openInbox.connect(root.askInbox);
        root.refreshCoverIcon();
        Application.setCover(activeFrame);
    }

    onActiveTabChanged: {
        root.tabShown();
    }

    attachedObjects: [
        // The active frame (the user, 2026-11-21): the account's icon, u/name and, when there are
        // any, the unread count in orange; all in the middle. Without an account, the app's name.
        SceneCover {
            id: activeFrame
            content: Container {
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Fill
                background: Color.Black
                layout: DockLayout {
                }
                Container {
                    horizontalAlignment: HorizontalAlignment.Center
                    verticalAlignment: VerticalAlignment.Center
                    ImageView {
                        visible: session.state == "in" && root.coverIcon != ""
                        horizontalAlignment: HorizontalAlignment.Center
                        preferredWidth: ui.du(7)
                        preferredHeight: ui.du(7)
                        imageSource: root.coverIcon
                        scalingMethod: ScalingMethod.AspectFill
                        loadEffect: ImageViewLoadEffect.None
                    }
                    Label {
                        horizontalAlignment: HorizontalAlignment.Center
                        topMargin: ui.du(0.5)
                        bottomMargin: 0
                        text: session.state == "in" ? "u/" + session.name : "Phoenix"
                        textFormat: TextFormat.Plain
                        textStyle.color: Color.White
                    }
                    Label {
                        visible: session.state == "in" && session.inboxCount > 0
                        horizontalAlignment: HorizontalAlignment.Center
                        topMargin: 0
                        text: session.inboxCount
                        textFormat: TextFormat.Plain
                        textStyle.color: ui.palette.primary
                        textStyle.fontWeight: FontWeight.Bold
                        textStyle.fontSize: FontSize.XLarge
                    }
                }
            }
        },
        SystemToast {
            id: notice
            autoUpdateEnabled: true
        },
        // For a write that needs an account: the question, and the way to the sign-in.
        SystemDialog {
            id: signDialog
            title: qsTr("Sign in to Reddit")
            body: qsTr("Voting, saving, commenting and the inbox need a Reddit account. Sign in now?")
            confirmButton.label: qsTr("Sign in")
            cancelButton.label: qsTr("Not now")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection) {
                    root.openSettings(true);
                }
            }
        },
        SystemDialog {
            id: longNote
            title: qsTr("Reddit says")
            confirmButton.label: qsTr("OK")
            cancelButton.label: qsTr("Close")
        },
        ComponentDefinition {
            id: appAboutDef
            source: "AboutPage.qml"
        },
        ComponentDefinition {
            id: composeDef
            source: "ComposeSheet.qml"
        },
        ComponentDefinition {
            id: submitDef
            source: "SubmitSheet.qml"
        },
        ComponentDefinition {
            id: pmDef
            source: "MessageSheet.qml"
        },
        ComponentDefinition {
            id: inboxDef
            source: "InboxPage.qml"
        },
        ComponentDefinition {
            id: messageDef
            source: "MessagePage.qml"
        },
        ComponentDefinition {
            id: userAboutDef
            source: "UserAboutPage.qml"
        },
        ComponentDefinition {
            id: settingsDef
            source: "SettingsSheet.qml"
        },
        ComponentDefinition {
            id: postDef
            source: "PostPage.qml"
        },
        ComponentDefinition {
            id: listDef
            source: "PostListPage.qml"
        },
        ComponentDefinition {
            id: imageDef
            source: "ImagePage.qml"
        },
        ComponentDefinition {
            id: videoDef
            source: "VideoPage.qml"
        },
        ComponentDefinition {
            id: aboutDef
            source: "SubAboutPage.qml"
        }
    ]
}
