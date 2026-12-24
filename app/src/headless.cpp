// SPDX-License-Identifier: MIT
// The background program: started by the timer that BackgroundTimer registers.
#include "HeadlessRunner.h"
#include "TlsHttp.h"

#include <QTextCodec>
#include <bb/Application>
#include <bb/system/InvokeManager>

Q_DECL_EXPORT int main(int argc, char **argv)
{
    QTextCodec::setCodecForCStrings(QTextCodec::codecForName("UTF-8"));
    QTextCodec::setCodecForTr(QTextCodec::codecForName("UTF-8"));
    bb::Application app(argc, argv);
    // Same names as in main.cpp: both programs share the settings.
    QCoreApplication::setOrganizationName("CloudBerry");
    QCoreApplication::setApplicationName("CloudBerry");
    tlsHttpGlobalInit();
    bb::system::InvokeManager invoke; // takes the timer's invocation
    HeadlessRunner runner;
    return bb::Application::exec();
}
