import bb.cascades 1.4
import "format.js" as Fmt

// The Account tab: the account as the engine has it (no key, a guest, or u/name with the icon
// and karma) and, under it, a list: for a signed-in account Inbox (with the unread count), My
// posts, My comments, Saved, Upvoted, New post and Settings; otherwise just Settings.
NavigationPane {
    id: nav
    // A page that needs every horizontal drag (the video's timeline, a zoomed picture: its noPeek)
    // turns peeking off while it is on top, so that the drag does not slide the page away; what
    // the pane had is put back when it goes (tengram's pair).
    property bool noPeek: false
    property bool peekWas: true
    onTopChanged: {
        nav.noPeek = !!nav.top && !!nav.top.noPeek;
    }
    onNoPeekChanged: {
        if (nav.noPeek) {
            nav.peekWas = nav.peekEnabled;
        }
        nav.peekEnabled = nav.noPeek ? false : nav.peekWas;
    }
    Page {
        id: acct
        property string iconFile: ""

        function refreshIcon() {
            acct.iconFile = session.iconUrl != "" ? thumbs.file(session.iconUrl) : "";
        }

        function onThumb(url, file) {
            if (url == session.iconUrl) {
                acct.iconFile = file;
            }
        }

        function entry(key, title, image, status) {
            return {
                "key": key,
                "title": title,
                "image": "asset:///images/" + image + ".png",
                "status": status
            };
        }

        // The list, from the account's state; again when the unread count moves.
        function refreshEntries() {
            entries.clear();
            if (session.state == "in") {
                entries.append(acct.entry("submitted", qsTr("My posts"), "ic_subs", ""));
                entries.append(acct.entry("comments", qsTr("My comments"), "ic_reply", ""));
                entries.append(acct.entry("saved", qsTr("Saved"), "ic_bookmark", ""));
                entries.append(acct.entry("upvoted", qsTr("Upvoted"), "ic_up", ""));
                entries.append(acct.entry("newpost", qsTr("New post"), "ic_newpost", ""));
            }
            entries.append(acct.entry("settings", qsTr("Settings"), "ic_info", ""));
        }

        function onSession() {
            acct.refreshIcon();
            acct.refreshEntries();
        }

        function mine(what, title) {
            router.go("list", {
                "path": "/user/" + session.name + "/" + what,
                "title": title
            });
        }

        function openEntry(key) {
            if (key == "inbox") {
                router.go("inbox", {});
            } else if (key == "newpost") {
                router.go("submit", {});
            } else if (key == "settings") {
                router.go("settings", {});
            } else if (key == "submitted") {
                acct.mine("submitted", qsTr("My posts"));
            } else if (key == "comments") {
                acct.mine("comments", qsTr("My comments"));
            } else if (key == "saved") {
                acct.mine("saved", qsTr("Saved"));
            } else if (key == "upvoted") {
                acct.mine("upvoted", qsTr("Upvoted"));
            }
        }

        // Called by nothing today (the tab's first page is never popped); here so that every connect has its disconnect.
        function cleanup() {
            try {
                thumbs.ready.disconnect(acct.onThumb);
            } catch (e0) {
            }
            try {
                session.changed.disconnect(acct.onSession);
            } catch (e1) {
            }
            try {
                session.meChanged.disconnect(acct.refreshEntries);
            } catch (e2) {
            }
        }

        onCreationCompleted: {
            thumbs.ready.connect(acct.onThumb);
            session.changed.connect(acct.onSession);
            session.meChanged.connect(acct.refreshEntries);
            acct.onSession();
        }

        titleBar: TitleBar {
            title: qsTr("Profile")
        }

        Container {
            layout: StackLayout {
            }
            ConnectionBar {
            }
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                leftPadding: ui.du(2)
                rightPadding: ui.du(2)
                topPadding: ui.du(2)
                bottomPadding: ui.du(1)
                Container {
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Container {
                        visible: session.state == "in"
                        preferredWidth: ui.du(10)
                        preferredHeight: ui.du(10)
                        minWidth: ui.du(10)
                        rightMargin: ui.du(1.5)
                        background: Color.create("#262626")
                        ImageView {
                            visible: acct.iconFile != ""
                            horizontalAlignment: HorizontalAlignment.Fill
                            verticalAlignment: VerticalAlignment.Fill
                            imageSource: acct.iconFile
                            scalingMethod: ScalingMethod.AspectFill
                            loadEffect: ImageViewLoadEffect.None
                        }
                    }
                    Container {
                        verticalAlignment: VerticalAlignment.Center
                        layoutProperties: StackLayoutProperties {
                            spaceQuota: 1
                        }
                        Label {
                            multiline: true
                            textFormat: TextFormat.Plain
                            topMargin: 0
                            bottomMargin: 0
                            textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Large
                            textStyle.fontSizeValue: prefs.textScale * 1.1
                            text: session.state == "in" ? "u/" + session.name : (session.state == "anon" ? qsTr("Not signed in") : (session.state == "none" ? qsTr("No API key yet") : qsTr("Waiting for the engine")))
                        }
                        Label {
                            textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                            textStyle.fontSizeValue: prefs.textScale
                            visible: session.state == "in"
                            text: qsTr("%1 post karma · %2 comment karma").arg(Fmt.count(session.linkKarma)).arg(Fmt.count(session.commentKarma))
                            textFormat: TextFormat.Plain
                            multiline: true
                            topMargin: 0
                            bottomMargin: 0
                            textStyle.base: SystemDefaults.TextStyles.SmallText
                            textStyle.color: Color.create("#969696")
                        }
                    }
                }
                Label {
                    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
                    textStyle.fontSizeValue: prefs.textScale
                    text: session.state == "anon" ? qsTr("Reddit is read as a guest. Sign in, in Settings, to see your own feed and subscriptions.") : (session.state == "none" ? qsTr("Reddit asks every user to bring their own API key. Set one up in Settings.") : "")
                    visible: text != ""
                    textFormat: TextFormat.Plain
                    multiline: true
                    topMargin: ui.du(1)
                    textStyle.color: Color.create("#969696")
                }
            }
            ListView {
                id: entryList
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                dataModel: ArrayDataModel {
                    id: entries
                }

                function itemType(data, indexPath) {
                    return "entry";
                }

                listItemComponents: [
                    ListItemComponent {
                        type: "entry"
                        // Not a StandardListItem: it draws the 81 px icons at full size.
                        CustomListItem {
                            id: entryRow
                            highlightAppearance: HighlightAppearance.Frame
                            navigation.defaultHighlightEnabled: false
                            dividerVisible: false
                            Container {
                                // The trackpad's focus (Q20): a dark tint of the accent, not Cascades' full-colour fill.
                                background: entryRow.navigation.wantsHighlight ? Color.create("#3A2014") : Color.Transparent
                                horizontalAlignment: HorizontalAlignment.Fill
                                Container {
                                    horizontalAlignment: HorizontalAlignment.Fill
                                    leftPadding: ui.du(2)
                                    rightPadding: ui.du(2)
                                    topPadding: ui.du(2)
                                    bottomPadding: ui.du(2)
                                    layout: StackLayout {
                                        orientation: LayoutOrientation.LeftToRight
                                    }
                                    ImageView {
                                        verticalAlignment: VerticalAlignment.Center
                                        preferredWidth: ui.du(6)
                                        preferredHeight: ui.du(6)
                                        imageSource: ListItemData.image
                                        loadEffect: ImageViewLoadEffect.None
                                    }
                                    Label {
                                        verticalAlignment: VerticalAlignment.Center
                                        leftMargin: ui.du(2)
                                        // The whole width (a list row is only as wide as what is in
                                        // it), so the divider under it is too.
                                        layoutProperties: StackLayoutProperties {
                                            spaceQuota: 1
                                        }
                                        text: ListItemData.title
                                        textFormat: TextFormat.Plain
                                        textStyle.base: SystemDefaults.TextStyles.TitleText
                                    }
                                }
                                Divider {
                                    topMargin: 0
                                    bottomMargin: 0
                                }
                            }
                        }
                    }
                ]

                onTriggered: {
                    acct.openEntry(dataModel.data(indexPath).key);
                }
            }
        }
    }
    onPopTransitionEnded: {
        if (page.cleanup) {
            page.cleanup();
        }
        page.destroy();
    }
}
