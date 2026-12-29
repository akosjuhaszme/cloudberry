// SPDX-License-Identifier: MIT
#ifndef CLOUDJSON_H
#define CLOUDJSON_H

#include <QByteArray>
#include <QVariant>

// JSON text of a value; an invalid one gives "null". Written by hand (from SyncBerry's
// TickTickParse) because the phone's own writer reformats large numbers. Only ASCII
// comes out, so it may also go into an HTTP header.
QByteArray cloudJson(const QVariant &v);

#endif
