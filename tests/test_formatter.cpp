#include "formatter.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <thread>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

static bool put(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}
static QByteArray read(const QString &path)
{
    QFile f(path); f.open(QIODevice::ReadOnly); return f.readAll();
}

struct Fixture {
    QTemporaryDir temp;
    Project project;
    QString file;
    QByteArray original = "int main(){int a=1;return a;}\n";
    Fixture() {
        project.id = "test"; project.name = "Test";
        project.root = temp.path() + QString::fromUtf8("/中文 space");
        project.tool = QString::fromUtf8(TEST_FORMATTER);
        project.config = project.root + "/chosen.clang-format";
        file = project.root + "/sample.cpp";
        put(file, original);
        put(project.config, "BasedOnStyle: LLVM\nIndentWidth: 4\n");
    }
    void fake(const QByteArray &mode) {
        project.tool = QCoreApplication::applicationDirPath() + "/fake_formatter.exe";
        put(project.config, mode);
    }
};

class FormatterTests : public QObject {
    Q_OBJECT
private slots:
    void actualVersionAndConfig();
    void checkDoesNotWriteOrCreateHistory();
    void formatAndVerifyHistory();
    void changedInputsInvalidateHistory();
    void invalidConfigPreservesFile();
    void explicitConfigOverridesLocalStyle();
    void parentConfigChangesInvalidateHistory();
    void invalidTargetsSkipped();
    void binaryFilesNeverReachFormatter();
    void failedProcessDoesNotWrite_data();
    void failedProcessDoesNotWrite();
    void cancellationDoesNotWrite();
    void concurrentEditIsPreserved();
    void readOnlyDoesNotCreateRecord();
};

void FormatterTests::binaryFilesNeverReachFormatter()
{
    Fixture f;
    const QString png = f.project.root + "/image.png";
    const QByteArray bytes = QByteArray::fromHex("89504e470d0a1a0a000000ff");
    QVERIFY(put(png, bytes));
    f.project.tool = f.project.root + "/missing-tool.exe";
    f.project.config = f.project.root + "/missing-config";
    for (const auto mode : {RunMode::Check, RunMode::Format}) {
        const auto result = Formatter().process(f.project, png, mode);
        QCOMPARE(result.state, FormatState::Skipped);
        QVERIFY(!result.record.has_value());
        QCOMPARE(read(png), bytes);
    }
}

void FormatterTests::actualVersionAndConfig()
{
    Fixture f;
    const auto tool = Formatter().inspectTool(f.project.tool);
    QVERIFY2(tool.ok, qPrintable(tool.error));
    QVERIFY(tool.version.contains("23.1.8"));
    QVERIFY(Formatter().validateConfig(f.project).isEmpty());
    QVERIFY(!Formatter().inspectTool(f.project.root + "/missing.exe").ok);
}

void FormatterTests::checkDoesNotWriteOrCreateHistory()
{
    Fixture f;
    const auto result = Formatter().process(f.project, f.file, RunMode::Check);
    QCOMPARE(result.state, FormatState::NeedsFormat);
    QCOMPARE(result.history, RecordState::None);
    QVERIFY(!result.record.has_value());
    QCOMPARE(read(f.file), f.original);
}

void FormatterTests::formatAndVerifyHistory()
{
    Fixture f;
    const auto result = Formatter().process(f.project, f.file, RunMode::Format);
    QCOMPARE(result.state, FormatState::Formatted);
    QVERIFY(result.record.has_value());
    QVERIFY(read(f.file) != f.original);
    f.project.records.insert("sample.cpp", *result.record);
    const auto checked = Formatter().process(f.project, f.file, RunMode::Check);
    QCOMPARE(checked.state, FormatState::Compliant);
    QCOMPARE(checked.history, RecordState::Valid);
    QVERIFY(!checked.record.has_value());
    const auto again = Formatter().process(f.project, f.file, RunMode::Format);
    QCOMPARE(again.state, FormatState::Compliant);
    QVERIFY(again.record.has_value());
}

void FormatterTests::changedInputsInvalidateHistory()
{
    Fixture f;
    auto result = Formatter().process(f.project, f.file, RunMode::Format);
    QVERIFY(result.record.has_value());
    f.project.records.insert("sample.cpp", *result.record);
    const auto formatted = read(f.file);
    QVERIFY(put(f.file, formatted + "// edited\n"));
    QCOMPARE(Formatter().process(f.project, f.file, RunMode::Check).history, RecordState::Stale);
    QVERIFY(put(f.file, formatted));
    QVERIFY(put(f.project.config, "BasedOnStyle: LLVM\nIndentWidth: 8\n"));
    QCOMPARE(Formatter().process(f.project, f.file, RunMode::Check).history, RecordState::Stale);
    QVERIFY(put(f.project.config, "BasedOnStyle: LLVM\nIndentWidth: 4\n"));
    QCOMPARE(Formatter().process(f.project, f.file, RunMode::Check).history, RecordState::Valid);
    f.project.records["sample.cpp"].toolHash = "different-binary";
    QCOMPARE(Formatter().process(f.project, f.file, RunMode::Check).history, RecordState::Stale);
}

void FormatterTests::invalidConfigPreservesFile()
{
    Fixture f;
    QVERIFY(put(f.project.config, "NoSuchFormatOption: true\n"));
    QVERIFY(!Formatter().validateConfig(f.project).isEmpty());
    const auto result = Formatter().process(f.project, f.file, RunMode::Format);
    QCOMPARE(result.state, FormatState::Error);
    QVERIFY(!result.message.isEmpty());
    QVERIFY(!result.record.has_value());
    QCOMPARE(read(f.file), f.original);
}

void FormatterTests::explicitConfigOverridesLocalStyle()
{
    Fixture f;
    QVERIFY(put(f.project.root + "/.clang-format", "NoSuchOption: true"));
    QVERIFY(put(f.project.root + "/.clang-format-ignore", "*\n"));
    const auto result = Formatter().process(f.project, f.file, RunMode::Format);
    QCOMPARE(result.state, FormatState::Formatted);
    QVERIFY(read(f.file) != f.original);
}

void FormatterTests::parentConfigChangesInvalidateHistory()
{
    Fixture f;
    const QString parent = f.project.root + "/.clang-format";
    QVERIFY(put(parent, "BasedOnStyle: LLVM\nIndentWidth: 2\n"));
    f.project.config = f.project.root + "/child/.clang-format";
    QVERIFY(put(f.project.config, "BasedOnStyle: InheritParentConfig\n"));
    const auto result = Formatter().process(f.project, f.file, RunMode::Format);
    QVERIFY2(result.record.has_value(), qPrintable(result.message));
    f.project.records.insert("sample.cpp", *result.record);
    QVERIFY(put(parent, "BasedOnStyle: LLVM\nIndentWidth: 7\n"));
    QCOMPARE(Formatter().process(f.project, f.file, RunMode::Check).history, RecordState::Stale);
}

void FormatterTests::invalidTargetsSkipped()
{
    Fixture f;
    f.project.excluded = QStringList{"sample.cpp"};
    QCOMPARE(Formatter().process(f.project, f.file, RunMode::Format).state, FormatState::Skipped);
    QCOMPARE(read(f.file), f.original);
    QCOMPARE(Formatter().process(f.project, f.temp.path() + "/outside.cpp", RunMode::Format).state, FormatState::Skipped);
}

void FormatterTests::failedProcessDoesNotWrite_data()
{
    QTest::addColumn<QByteArray>("mode");
    QTest::newRow("timeout") << QByteArray("SLOW");
    QTest::newRow("empty-output") << QByteArray("EMPTY");
    QTest::newRow("nonzero-exit") << QByteArray("FAIL");
}
void FormatterTests::failedProcessDoesNotWrite()
{
    QFETCH(QByteArray, mode);
    Fixture f; f.fake(mode);
    const auto result = Formatter(400).process(f.project, f.file, RunMode::Format);
    QCOMPARE(result.state, FormatState::Error);
    QVERIFY(!result.message.isEmpty());
    QVERIFY(!result.record.has_value());
    QCOMPARE(read(f.file), f.original);
}

void FormatterTests::cancellationDoesNotWrite()
{
    Fixture f; f.fake("SLOW");
    std::atomic_bool cancel{false};
    std::thread trigger([&] { QThread::msleep(150); cancel = true; });
    const auto result = Formatter().process(f.project, f.file, RunMode::Format, &cancel);
    trigger.join();
    QCOMPARE(result.state, FormatState::Cancelled);
    QVERIFY(!result.record.has_value());
    QCOMPARE(read(f.file), f.original);
}

void FormatterTests::concurrentEditIsPreserved()
{
    Fixture f; f.fake("RACE");
    const auto result = Formatter().process(f.project, f.file, RunMode::Format);
    QCOMPARE(result.state, FormatState::Error);
    QVERIFY(!result.record.has_value());
    QCOMPARE(read(f.file), QByteArray("external edit\n"));
}

void FormatterTests::readOnlyDoesNotCreateRecord()
{
    Fixture f;
#ifdef Q_OS_WIN
    QVERIFY(SetFileAttributesW(reinterpret_cast<LPCWSTR>(f.file.utf16()), FILE_ATTRIBUTE_READONLY));
    const auto result = Formatter().process(f.project, f.file, RunMode::Format);
    SetFileAttributesW(reinterpret_cast<LPCWSTR>(f.file.utf16()), FILE_ATTRIBUTE_NORMAL);
    QCOMPARE(result.state, FormatState::Error);
    QVERIFY(!result.record.has_value());
    QCOMPARE(read(f.file), f.original);
#else
    QSKIP("Windows read-only attributes");
#endif
}

QTEST_GUILESS_MAIN(FormatterTests)
#include "test_formatter.moc"
