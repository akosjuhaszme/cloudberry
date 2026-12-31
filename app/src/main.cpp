// SPDX-License-Identifier: MIT
#include "CloudClient.h"
#include "Feedback.h"
#include "MegaApi.h"
#include "MegaClient.h"
#include "OnlineDrive.h"
#include "PhoneBackup.h"
#include "TlsHttp.h"

#include <QDeclarativeError>
#include <QTextCodec>
#include <bb/cascades/AbstractCover>
#include <bb/cascades/AbstractPane>
#include <bb/cascades/Application>
#include <bb/cascades/QmlDocument>

using namespace bb::cascades;

Q_DECL_EXPORT int main(int argc, char **argv)
{
    // Qt 4 reads C string literals as Latin-1 by default; our sources are UTF-8.
    QTextCodec::setCodecForCStrings(QTextCodec::codecForName("UTF-8"));
    QTextCodec::setCodecForTr(QTextCodec::codecForName("UTF-8"));
    Application app(argc, argv);
    QCoreApplication::setOrganizationName("CloudBerry");
    QCoreApplication::setApplicationName("CloudBerry");
    tlsHttpGlobalInit();
    MegaClient mega;
    CloudClient cloud; // Dropbox and iCloud Drive
    OnlineDrive files; // everything in the File Manager
    QObject::connect(&cloud, SIGNAL(changed()), &files, SLOT(refresh()));
    QObject::connect(&mega, SIGNAL(sessionChanged()), &files, SLOT(refresh()));
    PhoneBackup backup;
    Feedback feedback("akosjuhaszme+bb@gmail.com", "https://github.com/akosjuhaszme/cloudberry/issues/new/choose");
    QmlDocument *qml = QmlDocument::create("asset:///main.qml").parent(&app);
    qml->setContextProperty("_mega", &mega);
    qml->setContextProperty("_feedback", &feedback);
    qml->setContextProperty("_cloud", &cloud);
    qml->setContextProperty("_files", &files);
    qml->setContextProperty("_backup", &backup);
    AbstractPane *root = qml->createRootObject<AbstractPane>();
    Application::instance()->setScene(root);
    // Active Frame on the home screen: transfers and the last sync.
    QmlDocument *coverQml = QmlDocument::create("asset:///cover.qml").parent(&app);
    coverQml->setContextProperty("_mega", &mega);
    AbstractCover *cover = coverQml->hasErrors() ? 0 : coverQml->createRootObject<AbstractCover>();
    if (cover)
        Application::instance()->setCover(cover);
    else // the system then shows a small picture of the app itself
        megaLog("home screen frame: could not be created");
    const QList<QDeclarativeError> errors = coverQml->errors();
    for (int i = 0; i < errors.size(); ++i)
        megaLog("home screen frame: " + errors.at(i).toString());
    return Application::exec();
}
