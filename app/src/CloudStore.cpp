// SPDX-License-Identifier: MIT
#include "CloudStore.h"
#include "CloudJson.h"

#include <QDir>
#include <QFile>
#include <bb/data/JsonDataAccess>

#include <stdio.h>
#include <sys/stat.h>

// ---- Stored sessions: one file each that only the app's user can read ----

QString cloudStateFile(const QString &service)
{
    return QDir::homePath() + "/cloud-" + service + ".json";
}

QVariantMap cloudLoadState(const QString &service)
{
    QFile file(cloudStateFile(service));
    if (!file.open(QIODevice::ReadOnly))
        return QVariantMap();
    bb::data::JsonDataAccess json;
    const QVariant v = json.loadFromBuffer(file.readAll());
    return json.hasError() ? QVariantMap() : v.toMap();
}

bool cloudSaveState(const QString &service, const QVariantMap &state)
{
    const QByteArray name = QFile::encodeName(cloudStateFile(service)), part = name + ".new";
    ::remove(part.constData());
    const mode_t before = umask(077);
    QFile file(QFile::decodeName(part));
    const QByteArray json = cloudJson(state);
    const bool ok = file.open(QIODevice::WriteOnly) && file.write(json) == json.size() && file.flush();
    file.close();
    umask(before);
    return ok && ::rename(part.constData(), name.constData()) == 0;
}

TlsHttpResult RealHttp::request(const char *method, const std::string &host, const std::string &path,
                                const std::vector<std::string> &headers, const std::string &body,
                                TlsSink sink, void *sinkCtx)
{
    return tlsHttpRequest(method, host, std::string(), path, headers, body, "app/native/assets/cacert.pem",
                          std::string(), std::string(), std::string(), 60000, sink, sinkCtx);
}
