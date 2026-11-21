#include "Session.h"

#include <bb/cascades/Application>

#include "EngineLink.h"

Session::Session(EngineLink *engine, QObject *parent)
    : QObject(parent)
    , m_engine(engine)
    , m_state("unknown")
    , m_inboxCount(0)
    , m_linkKarma(0)
    , m_commentKarma(0)
    , m_modal(0)
{
    connect(engine, SIGNAL(reply(QString,bool,QVariant,QString,QString)),
            this, SLOT(onReply(QString,bool,QVariant,QString,QString)));
    connect(engine, SIGNAL(event(QString,QVariantMap)), this, SLOT(onEvent(QString,QVariantMap)));
    connect(engine, SIGNAL(connectedChanged()), this, SLOT(onConnectedChanged()));
    if (bb::cascades::Application::instance())
        connect(bb::cascades::Application::instance(), SIGNAL(fullscreen()), this, SLOT(refreshMeAtForeground()));
}

void Session::setModal(bool on)
{
    const bool was = modal();
    m_modal = on ? m_modal + 1 : (m_modal > 0 ? m_modal - 1 : 0);
    if (was != modal())
        emit modalChanged();
}

void Session::refreshMe()
{
    if (m_state != "in" || !m_engine->connected())
        return;
    m_meId = m_engine->request("me", QVariantMap());
}

void Session::refreshMeAtForeground()
{
    refreshMe();
}

void Session::apply(const QVariantMap &account)
{
    m_state = account.value("state").toString();
    m_name = account.value("name").toString();
    m_clientId = account.value("client_id").toString();
    m_error = account.value("error").toString();
    m_iconUrl = account.value("icon").toMap().value("url").toString();
    emit changed();
    if (m_state == "in")
        refreshMe();
    else if (m_state != "in" && (m_inboxCount != 0 || m_linkKarma != 0 || m_commentKarma != 0)) {
        m_inboxCount = m_linkKarma = m_commentKarma = 0;
        emit meChanged();
    }
}

void Session::onConnectedChanged()
{
    if (m_engine->connected())
        m_askId = m_engine->request("account", QVariantMap());
}

void Session::onReply(QString id, bool ok, QVariant result, QString, QString)
{
    if (!id.isEmpty() && id == m_meId) {
        m_meId.clear();
        if (ok) {
            const QVariantMap me = result.toMap();
            const QVariantMap user = me.value("user").toMap();
            m_inboxCount = me.value("inbox_count").toInt();
            m_linkKarma = user.value("link_karma").toInt();
            m_commentKarma = user.value("comment_karma").toInt();
            emit meChanged();
        }
        return;
    }
    if (id.isEmpty() || id != m_askId)
        return;
    m_askId.clear();
    if (ok)
        apply(result.toMap());
}

void Session::onEvent(QString name, QVariantMap fields)
{
    if (name == "account") {
        apply(fields);
    } else if (name == "status") {
        m_version = fields.value("version").toString();
        emit changed();
    }
}
