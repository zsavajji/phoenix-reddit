#ifndef THUMBS_H
#define THUMBS_H

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariant>
#include <QVariantMap>

class EngineLink;

// Pictures for QML (thumbnails, previews, full pictures, icons). The UI makes no network request:
// the engine fetches a picture into its cache and this class hands QML the file. file() answers
// at once with what is known; what is not is asked of the engine in one `thumbs` command per turn
// of the event loop, and ready() (or failed()) follows for each as it arrives.
class Thumbs : public QObject
{
    Q_OBJECT
public:
    Thumbs(EngineLink *engine, QObject *parent = 0);

    // "file:///…" when the picture is in the cache, else "" (and it is asked for, once).
    Q_INVOKABLE QString file(const QString &url);
    // Asks for a picture now, ahead of the queue when front (a picture the user is waiting for).
    // Also asks again for one that failed. Call file() first: this does not answer.
    Q_INVOKABLE void want(const QString &url, bool front);
    // The error of a picture that could not be had ("network", "not_found", "unsupported"), else "".
    Q_INVOKABLE QString error(const QString &url) const;

signals:
    void ready(QString url, QString file);
    void failed(QString url, QString error);

private slots:
    void flush();
    void onReply(QString id, bool ok, QVariant result, QString errorCode, QString errorMessage);
    void onEvent(QString name, QVariantMap fields);
    void onConnectedChanged();

private:
    void store(const QString &url, const QString &path);
    void fail(const QString &url, const QString &error);
    void send(const QStringList &urls, bool front);

    EngineLink *m_engine;
    QHash<QString, QString> m_files;   // url -> "file://…"
    QHash<QString, QString> m_failed;  // url -> error
    QSet<QString> m_asked;             // asked, not yet answered
    QStringList m_pending;             // to ask at the next flush
    QStringList m_front;               // to ask ahead of the queue at the next flush
    QHash<QString, QStringList> m_requests; // thumbs requests in flight: id -> the urls it asked
    QTimer m_timer;
};

#endif
