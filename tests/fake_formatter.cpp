#include <QCoreApplication>
#include <QFile>
#include <QThread>

static void output(const QByteArray &bytes)
{
    QFile out;
    out.open(stdout, QIODevice::WriteOnly);
    out.write(bytes);
    out.flush();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.contains("--version")) { output("clang-format version 99.0.0\n"); return 0; }
    if (args.contains("--help")) {
        output("--style=file:<format_file_path> --fail-on-incomplete-format --Werror\n"); return 0;
    }
    QString config, source;
    for (const QString &arg : args) {
        if (arg.startsWith("--style=file:")) config = arg.mid(QString("--style=file:").size());
        if (arg.startsWith("--assume-filename=")) source = arg.mid(QString("--assume-filename=").size());
    }
    QFile configFile(config);
    if (!configFile.open(QIODevice::ReadOnly)) return 2;
    const auto mode = configFile.readAll().trimmed();
    if (args.contains("--dump-config")) { output(mode); return 0; }
    QFile input;
    input.open(stdin, QIODevice::ReadOnly);
    const auto bytes = input.readAll();
    if (mode == "SLOW") QThread::msleep(2000);
    if (mode == "FAIL") return 3;
    if (mode == "EMPTY") return 0;
    if (mode == "RACE") {
        QFile file(source);
        if (file.open(QIODevice::WriteOnly)) file.write("external edit\n");
    }
    output(bytes + "// formatted\n");
    return 0;
}
