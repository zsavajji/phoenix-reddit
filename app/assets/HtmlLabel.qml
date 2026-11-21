import bb.cascades 1.4

// A Label for the engine's "Label HTML" (a post's text, a comment, the sidebar). A link is not
// handed to the system: it is abort()ed and said as linkTapped(href), and the page passes it to
// the router, which asks the engine where it leads (a post, a sub, a picture, a video or the browser).
// Only the engine's Label HTML goes in `text`: raw user text belongs in a Label with TextFormat.Plain.
Label {
    textStyle.fontSize: (prefs.textScale == 80 || prefs.textScale == 120) ? FontSize.PercentageValue : FontSize.Default
    textStyle.fontSizeValue: prefs.textScale
    id: label
    signal linkTapped(string href)
    multiline: true
    textFormat: TextFormat.Html
    content.flags: TextContentFlag.ActiveText
    activeTextHandler: ActiveTextHandler {
        onTriggered: {
            event.abort();
            label.linkTapped("" + event.href);
        }
    }
}
