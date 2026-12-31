// SPDX-License-Identifier: MIT
#include "SparkyClient.h"
#include "Feedback.h"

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
    QCoreApplication::setOrganizationName("FitBerry");
    QCoreApplication::setApplicationName("FitBerry");
    SparkyClient sparky;
    QObject::connect(&app, SIGNAL(fullscreen()), &sparky, SLOT(onAppShown()));
    Feedback feedback("akosjuhaszme+bb@gmail.com", "https://github.com/akosjuhaszme/fitberry/issues/new/choose");
    QmlDocument *qml = QmlDocument::create("asset:///main.qml").parent(&app);
    qml->setContextProperty("_sparky", &sparky);
    qml->setContextProperty("_feedback", &feedback);
    AbstractPane *root = qml->createRootObject<AbstractPane>();
    Application::instance()->setScene(root);
    // Active Frame on the home screen.
    QmlDocument *coverQml = QmlDocument::create("asset:///cover.qml").parent(&app);
    coverQml->setContextProperty("_sparky", &sparky);
    AbstractCover *cover = coverQml->hasErrors() ? 0 : coverQml->createRootObject<AbstractCover>();
    if (cover)
        Application::instance()->setCover(cover);
    else // the system then shows a small picture of the app itself
        sparky.log("home screen frame: could not be created");
    return Application::exec();
}
