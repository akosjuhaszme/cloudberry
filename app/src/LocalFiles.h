// SPDX-License-Identifier: MIT
#ifndef LOCALFILES_H
#define LOCALFILES_H

#include <QString>

// "12.3 MB"
QString sizeText(qint64 bytes);
// A path in the phone's Downloads folder that no file has yet: "name", "name (1)", ...
QString freeDownloadPath(const QString &name);

#endif
