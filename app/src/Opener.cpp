#include "Opener.h"

#include <bb/system/Clipboard>
#include <bb/system/InvokeManager>
#include <bb/system/InvokeRequest>
#include <bb/system/InvokeTargetReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegExp>
#include <QStringList>

#include "UiLog.h"

using namespace bb::system;

Opener::Opener(QObject *parent)
    : QObject(parent)
    , m_invoker(0)
{
}

// target "" leaves the choice to the system. retryUrl, when set, is the address to try again bound
// to the browser if this invocation fails (see openUrl). Returns false when there was no reply.
bool Opener::invoke(const QByteArray &action, const QByteArray &mimeType, const QString &uri, const QByteArray &data,
                    const QString &target, const QString &retryUrl)
{
    if (!m_invoker)
        m_invoker = new InvokeManager(this);
    InvokeRequest request;
    if (!target.isEmpty())
        request.setTarget(target);
    request.setAction(QString::fromLatin1(action));
    if (!mimeType.isEmpty())
        request.setMimeType(QString::fromLatin1(mimeType));
    if (!uri.isEmpty())
        request.setUri(uri);
    if (!data.isEmpty())
        request.setData(data);
    InvokeTargetReply *reply = m_invoker->invoke(request);
    if (!reply) {
        uiLog("opener: no reply from the system to " + QString::fromLatin1(action));
        return false;
    }
    reply->setProperty("retryUrl", retryUrl);
    connect(reply, SIGNAL(finished()), this, SLOT(onInvoked()));
    return true;
}

void Opener::onInvoked()
{
    InvokeTargetReply *reply = qobject_cast<InvokeTargetReply *>(sender());
    if (!reply)
        return;
    const QString retry = reply->property("retryUrl").toString();
    if (reply->error() != InvokeReplyError::None) {
        uiLog(QString("opener: the invocation failed, error %1").arg(int(reply->error())));
        if (!retry.isEmpty())
            invoke("bb.action.OPEN", QByteArray(), retry, QByteArray(), "sys.browser", QString());
    }
    reply->deleteLater();
}

// No target first: the system picks whatever takes the address (a browser the user installed, or
// the stock one). If that fails, once more bound to the stock browser (tengram's proven form).
void Opener::openUrl(const QString &url)
{
    if (url.isEmpty())
        return;
    const QString full = url.contains(':') ? url : "https://" + url;
    if (!invoke("bb.action.OPEN", QByteArray(), full, QByteArray(), QString(), full))
        invoke("bb.action.OPEN", QByteArray(), full, QByteArray(), "sys.browser", QString());
}

void Opener::share(const QString &text)
{
    invoke("bb.action.SHARE", "text/plain", QString(), text.toUtf8(), QString(), QString());
}

void Opener::copy(const QString &text)
{
    Clipboard clipboard;
    clipboard.clear();
    clipboard.insert("text/plain", text.toUtf8());
}

QString Opener::saveToShared(const QString &filePath, const QString &suggestedName)
{
    QString from = filePath;
    if (from.startsWith("file://"))
        from = from.mid(7);
    const QFileInfo source(from);
    if (!source.isFile())
        return QString();
    const QString suffix = source.suffix().toLower();
    const bool video = suffix == "mp4" || suffix == "mov" || suffix == "m4v" || suffix == "webm";
    // The sandbox's shared/ sits beside app/ and data/; the absolute path when the working
    // directory is somewhere else.
    QString root = QDir::currentPath() + "/shared";
    if (!QFileInfo(root).isDir())
        root = "/accounts/1000/shared";
    QDir dir(root + (video ? "/videos" : "/photos"));
    if (!dir.exists() && !QDir().mkpath(dir.absolutePath()))
        return QString();
    QString name = suggestedName;
    name.replace(QRegExp("[^A-Za-z0-9._-]+"), "_");
    if (name.isEmpty())
        name = "reddit";
    if (QFileInfo(name).suffix().isEmpty() && !suffix.isEmpty())
        name += "." + suffix;
    const QString base = QFileInfo(name).completeBaseName();
    const QString ext = QFileInfo(name).suffix();
    QString target = dir.absoluteFilePath(name);
    for (int n = 1; QFile::exists(target) && n < 1000; ++n)
        target = dir.absoluteFilePath(base + "-" + QString::number(n) + (ext.isEmpty() ? "" : "." + ext));
    if (!QFile::copy(source.absoluteFilePath(), target)) {
        uiLog("opener: could not copy to " + target);
        return QString();
    }
    return target;
}
