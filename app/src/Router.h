#ifndef ROUTER_H
#define ROUTER_H

#include <QObject>
#include <QString>
#include <QVariantMap>

// How a page far from main.qml (a row in a list, a link in a comment) asks the root to open
// something: list item components and pages cannot see main.qml's ids, so they call these and
// main.qml listens (it pushes on the tab that is open). Also the other way round for the things
// that cross pages: a sheet's result back to the page that asked, a failure to show, a page to pop.
class Router : public QObject
{
    Q_OBJECT
public:
    explicit Router(QObject *parent = 0) : QObject(parent) {}

    // Any link: main.qml asks the engine (`route`) where it leads.
    Q_INVOKABLE void link(const QString &url) { emit linkRequested(url); }
    // A page or a sheet of the app: "post", "list", "image", "video", "about", "inbox", "message",
    // "userabout", or the sheets "settings", "compose", "submit", "pm", with their properties.
    Q_INVOKABLE void go(const QString &page, const QVariantMap &props) { emit pageRequested(page, props); }
    // An engine error that the user is told of (main.qml: a toast, a dialog when it is long).
    Q_INVOKABLE void report(const QString &code, const QString &message) { emit failure(code, message); }
    // A short confirmation for a toast ("Message sent").
    Q_INVOKABLE void say(const QString &text) { emit notice(text); }
    // A sheet has sent what it was opened for: `tag` is the one the page passed in the sheet's
    // properties, `result` what the engine answered (plus "kind").
    Q_INVOKABLE void done(const QString &tag, const QVariantMap &result) { emit sheetDone(tag, result); }
    // The page tagged `tag` asks to be popped if it is the one on top (a post it deleted).
    Q_INVOKABLE void pop(const QString &tag) { emit popRequested(tag); }
    // A post or comment (fullname) is gone (deleted or hidden): lists drop its row.
    Q_INVOKABLE void gone(const QString &name) { emit removed(name); }
    // The account's subscriptions changed: the Subreddits tab asks again when it is shown next.
    Q_INVOKABLE void subsMoved() { emit subsChanged(); }
    // main.qml says which tab came to the front ("subs" or "other").
    Q_INVOKABLE void tab(const QString &name) { emit tabChanged(name); }

signals:
    void linkRequested(QString url);
    void pageRequested(QString page, QVariantMap props);
    void failure(QString code, QString message);
    void notice(QString text);
    void sheetDone(QString tag, QVariantMap result);
    void popRequested(QString tag);
    void removed(QString name);
    void subsChanged();
    void tabChanged(QString tab);
};

#endif
