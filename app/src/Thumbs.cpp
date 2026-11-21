#include "Thumbs.h"

#include "EngineLink.h"

Thumbs::Thumbs(EngineLink *engine, QObject *parent)
    : QObject(parent)
    , m_engine(engine)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(0);
    connect(&m_timer, SIGNAL(timeout()), this, SLOT(flush()));
    connect(engine, SIGNAL(reply(QString,bool,QVariant,QString,QString)),
            this, SLOT(onReply(QString,bool,QVariant,QString,QString)));
    connect(engine, SIGNAL(event(QString,QVariantMap)), this, SLOT(onEvent(QString,QVariantMap)));
    connect(engine, SIGNAL(connectedChanged()), this, SLOT(onConnectedChanged()));
}

// The engine skips empty and non-http(s) urls without a file or an event: never wait for one.
static bool askable(const QString &url)
{
    return url.startsWith("http://") || url.startsWith("https://");
}

QString Thumbs::file(const QString &url)
{
    if (!askable(url))
        return QString();
    const QHash<QString, QString>::const_iterator known = m_files.constFind(url);
    if (known != m_files.constEnd())
        return known.value();
    if (!m_asked.contains(url) && !m_failed.contains(url)) {
        m_asked.insert(url);
        m_pending.append(url);
        m_timer.start();
    }
    return QString();
}

void Thumbs::want(const QString &url, bool front)
{
    if (!askable(url) || m_files.contains(url))
        return;
    m_failed.remove(url);
    if (front) {
        if (!m_front.contains(url))
            m_front.append(url);
        m_pending.removeAll(url);
    } else if (m_asked.contains(url)) {
        return;
    } else {
        m_pending.append(url);
    }
    m_asked.insert(url);
    m_timer.start();
}

QString Thumbs::error(const QString &url) const
{
    return m_failed.value(url);
}

void Thumbs::send(const QStringList &urls, bool front)
{
    // The engine looks at 200 urls of a request at most.
    for (int from = 0; from < urls.size(); from += 200) {
        QVariantMap fields;
        fields.insert("urls", QVariant(QStringList(urls.mid(from, 200))));
        if (front)
            fields.insert("front", true);
        const QString id = m_engine->request("thumbs", fields);
        if (!id.isEmpty())
            m_requests.insert(id, urls.mid(from, 200));
    }
}

void Thumbs::flush()
{
    if (!m_engine->connected())
        return; // onConnectedChanged() comes back here
    if (!m_front.isEmpty()) {
        send(m_front, true);
        m_front.clear();
    }
    if (!m_pending.isEmpty()) {
        send(m_pending, false);
        m_pending.clear();
    }
}

void Thumbs::store(const QString &url, const QString &path)
{
    m_asked.remove(url);
    m_failed.remove(url);
    const QString fileUrl = "file://" + path;
    if (m_files.value(url) == fileUrl)
        return;
    m_files.insert(url, fileUrl);
    emit ready(url, fileUrl);
}

void Thumbs::fail(const QString &url, const QString &error)
{
    m_asked.remove(url);
    m_failed.insert(url, error.isEmpty() ? QString("network") : error);
    emit failed(url, m_failed.value(url));
}

void Thumbs::onReply(QString id, bool ok, QVariant result, QString errorCode, QString)
{
    const QHash<QString, QStringList>::iterator found = m_requests.find(id);
    if (found == m_requests.end())
        return;
    const QStringList urls = found.value();
    m_requests.erase(found);
    if (!ok) {
        // The whole request failed: none of its pictures will come. They are not "asked" any more
        // (want() asks again).
        foreach (const QString &url, urls) {
            if (!m_files.contains(url))
                fail(url, errorCode);
        }
        return;
    }
    const QVariantMap files = result.toMap().value("files").toMap();
    for (QVariantMap::const_iterator i = files.constBegin(); i != files.constEnd(); ++i) {
        if (!i.value().toString().isEmpty())
            store(i.key(), i.value().toString());
    }
}

void Thumbs::onEvent(QString name, QVariantMap fields)
{
    if (name != "thumb")
        return;
    const QString url = fields.value("url").toString();
    const QString path = fields.value("file").toString();
    if (path.isEmpty())
        fail(url, fields.value("error").toString());
    else
        store(url, path);
}

// A new engine has forgotten what it was asked: what is still unanswered is asked again once the
// link is back (the rows that wait for it will not call file() a second time).
void Thumbs::onConnectedChanged()
{
    if (m_engine->connected()) {
        flush();
        return;
    }
    m_requests.clear();
    foreach (const QString &url, m_asked) {
        if (!m_pending.contains(url) && !m_front.contains(url))
            m_pending.append(url);
    }
}
