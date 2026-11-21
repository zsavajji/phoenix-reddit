#include "Prefs.h"

#include <QDir>

Prefs::Prefs(QObject *parent)
    : QObject(parent)
    , m_settings(QDir::homePath() + "/settings.ini", QSettings::IniFormat)
{
}

QVariant Prefs::get(const QString &key, const QVariant &fallback)
{
    const QVariant v = m_settings.value(key);
    if (!v.isValid())
        return fallback;
    switch (fallback.type()) {
    case QVariant::Bool:
        return QVariant(v.toString() == "true" || v.toString() == "1");
    case QVariant::Int:
    case QVariant::UInt:
    case QVariant::LongLong:
    case QVariant::Double: {
        const double d = v.toDouble();
        return d == double(int(d)) ? QVariant(int(d)) : QVariant(d);
    }
    default:
        return v;
    }
}

void Prefs::set(const QString &key, const QVariant &value)
{
    m_settings.setValue(key, value);
    m_settings.sync();
    emit changed(key);
    if (key == "textSize")
        emit textScaleChanged();
}

int Prefs::textScale()
{
    const int size = m_settings.value("textSize", 0).toInt();
    return size < 0 ? 80 : (size > 0 ? 120 : 100);
}
