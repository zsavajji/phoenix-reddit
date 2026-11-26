#ifndef CHECKER_H
#define CHECKER_H

#include <QObject>

class Prefs;

namespace bb { namespace system {
class InvokeManager;
class InvokeReply;
class InvokeRequest;
} }

// The check for new messages with the app closed (docs/protocol.md): the recurrence timer that
// starts the engine as a headless one-shot, and the app's side of its notification. The setting
// is `prefs`' checkMinutes (0: none).
class Checker : public QObject
{
    Q_OBJECT
public:
    explicit Checker(Prefs *prefs, QObject *parent = 0);

    // The user changed the setting.
    Q_INVOKABLE void apply(int minutes);
    // At the app's start: the timer again, in case it was lost, and check-since if that was.
    void resume();
    // The inbox is on screen: the notification goes.
    Q_INVOKABLE void clear();
    // The inbox has shown what there was up to `created` (Reddit's unix seconds): the check does
    // not tell of it.
    Q_INVOKABLE void seen(double created);

signals:
    // apply() could not register the timer.
    void failed();
    // The notification was tapped.
    void openInbox();

private slots:
    void onInvoked(const bb::system::InvokeRequest &request);
    void onRemoved();
    void onRegistered();
    void onStarted();

private:
    void add(bool tell);
    void runNow();

    Prefs *m_prefs;
    bb::system::InvokeManager *m_invoker;
    bb::system::InvokeReply *m_removal; // of the last apply(): its end registers anew
    int m_minutes;                      // what is wanted now
};

#endif
