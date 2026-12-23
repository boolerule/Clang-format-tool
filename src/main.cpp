#include "mainwindow.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QStandardPaths>
#include <QTimer>

int main(int argc, char **argv)
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    QCoreApplication::setOrganizationName("ClangFormatTool");
    QCoreApplication::setApplicationName("ClangFormatTool");
    QCoreApplication::setApplicationVersion("1.0.0");
    QCommandLineParser parser;
    parser.setApplicationDescription(QString::fromUtf8("Clang Format Tool - 多项目格式管理"));
    parser.addHelpOption(); parser.addVersionOption();
    parser.addOption({"data-dir", "Override application data directory", "directory"});
    parser.addOption({"smoke-test", "Open the window and exit after startup verification"});
    parser.addOption({"screenshot", "Save window image during smoke test", "file"});
    parser.process(app);
    const QString data = parser.isSet("data-dir") ? QDir(parser.value("data-dir")).absolutePath()
        : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    MainWindow window(data);
    window.show();
    QTimer timer;
    QElapsedTimer elapsed;
    if (parser.isSet("smoke-test")) {
        elapsed.start();
        QObject::connect(&timer, &QTimer::timeout, &app, [&] {
            if (elapsed.elapsed() > 15000) { app.exit(2); return; }
            if (window.isBusy() || elapsed.elapsed() < 600) return;
            const bool saved = !parser.isSet("screenshot") || window.grab().save(parser.value("screenshot"));
            app.exit(saved ? 0 : 3);
        });
        timer.start(100);
    }
    return app.exec();
}
