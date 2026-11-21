#ifndef SESSION_H
#define SESSION_H

#include <QObject>
#include <QString>
#include <QVariant>
#include <QVariantMap>

class EngineLink;

// The account as the engine last said it, for every page to bind to: asked at each connection and
// followed through the `account` event. state: "unknown" until the engine has answered, then
// "none" (no API key), "anon" (a key, a guest) or "in".
class Session : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString iconUrl READ iconUrl NOTIFY changed)
    Q_PROPERTY(QString clientId READ clientId NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString version READ version NOTIFY changed)
    // Unread messages and karma, as `me` last said (0 until it has); asked when the account is
    // signed in, when the app comes back to the foreground and when refreshMe() is called.
    Q_PROPERTY(int inboxCount READ inboxCount NOTIFY meChanged)
    Q_PROPERTY(int linkKarma READ linkKarma NOTIFY meChanged)
    Q_PROPERTY(int commentKarma READ commentKarma NOTIFY meChanged)
    // True while a sheet is open: the pages' letter shortcuts then stand down. Written by the
    // sheets, true on open and false on close; the writes are counted, so a sheet opened over
    // another does not free the keys when it closes.
    Q_PROPERTY(bool modal READ modal WRITE setModal NOTIFY modalChanged)
public:
    explicit Session(EngineLink *engine, QObject *parent = 0);

    QString state() const { return m_state; }
    QString name() const { return m_name; }
    QString iconUrl() const { return m_iconUrl; }
    QString clientId() const { return m_clientId; }
    QString error() const { return m_error; }
    QString version() const { return m_version; }
    int inboxCount() const { return m_inboxCount; }
    int linkKarma() const { return m_linkKarma; }
    int commentKarma() const { return m_commentKarma; }
    bool modal() const { return m_modal > 0; }
    void setModal(bool on);

    // Asks `me` again (the Inbox page, after it marks things read). Does nothing unless signed in.
    Q_INVOKABLE void refreshMe();

signals:
    void changed();
    void meChanged();
    void modalChanged();

private slots:
    void onReply(QString id, bool ok, QVariant result, QString errorCode, QString errorMessage);
    void onEvent(QString name, QVariantMap fields);
    void onConnectedChanged();
    void refreshMeAtForeground();

private:
    void apply(const QVariantMap &account);

    EngineLink *m_engine;
    QString m_askId, m_meId;
    QString m_state, m_name, m_iconUrl, m_clientId, m_error, m_version;
    int m_inboxCount, m_linkKarma, m_commentKarma, m_modal;
};

#endif
