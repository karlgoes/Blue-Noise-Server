#include "mainwindow.h"
#include <QApplication>
#include <QIcon>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("BlueNoiseDetector");
    app.setApplicationVersion(QStringLiteral(BN_VERSION));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/detector.png")));
    MainWindow window;
    window.show();
    return app.exec();
}
