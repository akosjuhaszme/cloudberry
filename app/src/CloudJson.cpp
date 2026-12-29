// SPDX-License-Identifier: MIT
#include "CloudJson.h"

#include <QStringList>
#include <QVariantMap>

static QByteArray jsonString(const QString &s)
{
    QByteArray out = "\"";
    for (int i = 0; i < s.size(); ++i) {
        const ushort c = s.at(i).unicode();
        if (c == '"' || c == '\\')
            (out += '\\') += char(c);
        else if (c < 0x20 || c > 0x7e)
            out += "\\u" + QByteArray::number(c, 16).rightJustified(4, '0');
        else
            out += char(c);
    }
    return out + "\"";
}

QByteArray cloudJson(const QVariant &v)
{
    if (!v.isValid())
        return "null";
    switch (int(v.type())) {
    case QVariant::Bool:
        return v.toBool() ? "true" : "false";
    case QVariant::Int:
    case QVariant::LongLong:
        return QByteArray::number(v.toLongLong());
    case QVariant::UInt:
    case QVariant::ULongLong:
        return QByteArray::number(v.toULongLong());
    case QVariant::Double: {
        const double d = v.toDouble();
        if (d > -9e15 && d < 9e15 && double(qlonglong(d)) == d)
            return QByteArray::number(qlonglong(d));
        return QByteArray::number(d, 'g', 17);
    }
    case QVariant::StringList:
    case QVariant::List: {
        const QVariantList l = v.toList();
        QByteArray out = "[";
        for (int i = 0; i < l.size(); ++i)
            out += (i ? "," : "") + cloudJson(l.at(i));
        return out + "]";
    }
    case QVariant::Map: {
        const QVariantMap m = v.toMap();
        QByteArray out = "{";
        for (QVariantMap::const_iterator it = m.constBegin(); it != m.constEnd(); ++it)
            out += (it == m.constBegin() ? "" : ",") + jsonString(it.key()) + ":" + cloudJson(it.value());
        return out + "}";
    }
    default:
        return jsonString(v.toString());
    }
}
