#include "Checker.h"

#include <bb/platform/Notification>
#include <bb/system/InvokeDateTime>
#include <bb/system/InvokeManager>
#include <bb/system/InvokeRecurrenceRule>
#include <bb/system/InvokeRecurrenceRuleFrequency>
#include <bb/system/InvokeReply>
#include <bb/system/InvokeReplyError>
#include <bb/system/InvokeRequest>
#include <bb/system/InvokeTargetReply>
#include <bb/system/InvokeTimerRequest>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTime>
#include <QUrl>

#include "Prefs.h"
#include "UiLog.h"

using namespace bb::system;

// The timer's id and the headless invoke target it starts (bar-descriptor.xml).
static const char *const CheckTimer = "com.zsavajji.phoenix.check";

// check-since: the unix seconds up to which nothing needs telling (the engine's core/check.cpp).
// Only the UI creates it; without it the engine asks nothing.
static QString sincePath()
{
    return QDir::homePath() + "/check-since";
}

static void writeSince(qlonglong seconds)
{
    QFile file(sincePath());
    if (file.open(QIODevice::WriteOnly))
        file.write(QByteArray::number(seconds));
}

// "now", unless there is one already: old unread messages stay quiet.
static void startSince()
{
    if (!QFile::exists(sincePath()))
        writeSince(QDateTime::currentDateTime().toTime_t());
}

Checker::Checker(Prefs *prefs, QObject *parent)
    : QObject(parent)
    , m_prefs(prefs)
    , m_invoker(new InvokeManager(this))
    , m_removal(0)
    , m_minutes(0)
{
    connect(m_invoker, SIGNAL(invoked(const bb::system::InvokeRequest&)),
            this, SLOT(onInvoked(const bb::system::InvokeRequest&)));
}

void Checker::apply(int minutes)
{
    m_minutes = minutes;
    if (minutes <= 0)
        QFile::remove(sincePath());
    else
        startSince();
    // A timer that stands is not replaced (hyperberry): removed first, then registered.
    m_removal = m_invoker->deregisterTimer(CheckTimer);
    if (m_removal)
        connect(m_removal, SIGNAL(finished()), this, SLOT(onRemoved()));
    else if (minutes > 0)
        add(true);
}

void Checker::onRemoved()
{
    InvokeReply *reply = qobject_cast<InvokeReply *>(sender());
    if (!reply)
        return;
    if (reply->error() != InvokeReplyError::None)
        uiLog(QString("checker: no timer removed, error %1").arg(int(reply->error())));
    // An earlier change's removal, overtaken by a later one, registers nothing.
    if (reply == m_removal) {
        m_removal = 0;
        if (m_minutes > 0)
            add(true);
    }
    reply->deleteLater();
}

void Checker::resume()
{
    m_minutes = m_prefs->get("checkMinutes", 0).toInt();
    if (m_minutes > 0) {
        startSince();
        add(false);
    }
}

// tell: a refusal is the user's business. At start it is not: the timer is already there.
void Checker::add(bool tell)
{
    InvokeRecurrenceRule rule(InvokeRecurrenceRuleFrequency::Minutely,
                              InvokeDateTime(QDate::currentDate(), QTime(0, 0)));
    rule.setInterval(m_minutes);
    InvokeReply *reply = m_invoker->registerTimer(InvokeTimerRequest(CheckTimer, rule, CheckTimer));
    if (!reply) {
        uiLog("checker: the timer request was not sent");
        if (tell)
            emit failed();
        return;
    }
    reply->setProperty("tell", tell);
    connect(reply, SIGNAL(finished()), this, SLOT(onRegistered()));
}

void Checker::onRegistered()
{
    InvokeReply *reply = qobject_cast<InvokeReply *>(sender());
    if (!reply)
        return;
    if (reply->error() == InvokeReplyError::None) {
        uiLog("checker: timer registered");
        // Turned on just now: one check at once, so that the permission prompt shows with the UI.
        if (reply->property("tell").toBool())
            runNow();
    } else {
        uiLog(QString("checker: timer refused, error %1 %2").arg(int(reply->error())).arg(reply->errorCode()));
        if (reply->property("tell").toBool())
            emit failed();
    }
    reply->deleteLater();
}

void Checker::runNow()
{
    InvokeRequest request;
    request.setTarget(CheckTimer);
    request.setAction("com.zsavajji.phoenix.CHECK");
    request.setMimeType("text/plain");
    request.setUri(QUrl("data://local"));
    InvokeReply *reply = m_invoker->invoke(request);
    if (!reply) {
        uiLog("checker: the first check was not sent");
        return;
    }
    connect(reply, SIGNAL(finished()), this, SLOT(onStarted()));
}

void Checker::onStarted()
{
    InvokeReply *reply = qobject_cast<InvokeReply *>(sender());
    if (!reply)
        return;
    if (reply->error() != InvokeReplyError::None)
        uiLog(QString("checker: the first check did not start, error %1 %2").arg(int(reply->error())).arg(reply->errorCode()));
    reply->deleteLater();
}

void Checker::clear()
{
    bb::platform::Notification::deleteAllFromInbox();
}

// Forward only, and never created: a missing file means the check is off.
void Checker::seen(double created)
{
    QFile file(sincePath());
    if (!file.open(QIODevice::ReadOnly))
        return;
    bool ok = false;
    const qlonglong since = file.readAll().trimmed().toLongLong(&ok);
    file.close();
    if (ok && since < qlonglong(created))
        writeSince(qlonglong(created));
}

void Checker::onInvoked(const bb::system::InvokeRequest &request)
{
    if (request.mimeType() == "application/vnd.zsavajji.phoenix.inbox") {
        uiLog("checker: opened from the notification");
        emit openInbox();
    }
}
