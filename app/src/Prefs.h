#ifndef PREFS_H
#define PREFS_H

#include <QObject>
#include <QSettings>
#include <QString>
#include <QVariant>

// The UI's own settings (settings.ini in the data folder): blurNsfw, videoHeight, textSize, feed,
// sort.<path>, checkMinutes.
class Prefs : public QObject
{
    Q_OBJECT
    // The size of the text in lists, posts and comments, as a percentage of each label's own
    // style: 80 (Small), 100 (Normal) or 120 (Big), from "textSize" (-1, 0, 1). Two of Cascades'
    // size steps either way (FontSize's XSmall is 80, XLarge 120). Labels bind to it, so a change
    // in Settings shows at once.
    Q_PROPERTY(int textScale READ textScale NOTIFY textScaleChanged)
public:
    explicit Prefs(QObject *parent = 0);

    // The stored value, as the fallback's type (a number or a boolean: the file keeps text);
    // the fallback when nothing is stored.
    Q_INVOKABLE QVariant get(const QString &key, const QVariant &fallback);
    Q_INVOKABLE void set(const QString &key, const QVariant &value);

    int textScale();

signals:
    void changed(QString key);
    void textScaleChanged();

private:
    QSettings m_settings;
};

#endif
