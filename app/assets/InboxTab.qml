import bb.cascades 1.4

// The Inbox tab's content, loaded by its Tab's delegate when the tab is first opened (the tab is
// only enabled while an account is signed in): a NavigationPane whose first page is the InboxPage;
// what a message or a reply opens is pushed on it by main.qml. Each time the tab is shown again
// the list is asked for afresh: it stays in the tab menu for as long as the app runs.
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

    function onTab(name) {
        if (name == "inbox" && inbox.started && inbox.phase != "loading" && nav.top == inbox) {
            inbox.load();
        }
    }

    InboxPage {
        id: inbox
    }
    onPopTransitionEnded: {
        if (page.cleanup) {
            page.cleanup();
        }
        page.destroy();
    }
    onCreationCompleted: {
        router.tabChanged.connect(nav.onTab);
        inbox.start();
    }
}
