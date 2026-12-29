// SPDX-License-Identifier: MIT
#ifndef CLOUDSTORE_H
#define CLOUDSTORE_H

#include "CloudService.h"

// The stored sessions of Dropbox and iCloud Drive ("dropbox", "icloud"): one file each
// that only the app's user can read. Shared by the app and its File Manager service.
QString cloudStateFile(const QString &service);
QVariantMap cloudLoadState(const QString &service);
bool cloudSaveState(const QString &service, const QVariantMap &state);

struct RealHttp : public CloudHttp {
    virtual TlsHttpResult request(const char *method, const std::string &host, const std::string &path,
                                  const std::vector<std::string> &headers, const std::string &body,
                                  TlsSink sink, void *sinkCtx);
};

#endif
