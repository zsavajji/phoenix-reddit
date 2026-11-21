#ifndef OPENER_H
#define OPENER_H

#include <QObject>
#include <QString>

namespace bb { namespace system { class InvokeManager; } }

// What the app asks of the system: open an address with whatever takes it, the share menu, the
// clipboard, and a copy of a cached picture or video into the user's own folders.
class Opener : public QObject
{
    Q_OBJECT
public:
    explicit Opener(QObject *parent = 0);

    // The system's handler of the address: the browser, or the app that takes it.
    Q_INVOKABLE void openUrl(const QString &url);
    // The system's share menu, for text/plain.
    Q_INVOKABLE void share(const QString &text);
    Q_INVOKABLE void copy(const QString &text);
    // Copies a cached picture or video (a path, or a file:// url) to shared/photos or
    // shared/videos; the new path, or "" when it could not be done.
    Q_INVOKABLE QString saveToShared(const QString &filePath, const QString &suggestedName);

private slots:
    void onInvoked();

private:
    bool invoke(const QByteArray &action, const QByteArray &mimeType, const QString &uri, const QByteArray &data,
                const QString &target, const QString &retryUrl);

    bb::system::InvokeManager *m_invoker;
};

#endif
