#include "files.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

static bool put(const QString &path, const QByteArray &bytes = "int x;\n")
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

class CoreTests : public QObject {
    Q_OBJECT
private slots:
    void storesIndependentProjects();
    void exportsAndImportsIndependentConfig();
    void rejectsInvalidImports_data();
    void rejectsInvalidImports();
    void reportsCorruptData();
    void preservesStructurallyCorruptData_data();
    void preservesStructurallyCorruptData();
    void rejectsInvalidId();
    void collectsWithExclusionsAndDeduplication();
    void ignoresNonCodeFiles();
    void respectsRootAndCancellation();
    void skipsJunction();
};

void CoreTests::storesIndependentProjects()
{
    QTemporaryDir temp;
    ProjectStore store(temp.path() + "/data");
    Project a;
    a.id = "a"; a.name = QString::fromUtf8("项目甲"); a.root = temp.path();
    a.tool = "tool-a"; a.config = "style-a"; a.excluded = QStringList{"vendor"};
    FormatRecord record;
    record.fileHash = "content"; record.configHash = "config";
    record.effectiveHash = "effective"; record.toolHash = "binary";
    record.toolPath = a.tool; record.version = "23"; record.time = "now"; record.root = a.root;
    a.records.insert("a.cpp", record);
    Project b = a;
    b.id = "b"; b.tool = "tool-b"; b.excluded.clear(); b.records.clear();
    QString error;
    QVERIFY2(store.save(a, &error), qPrintable(error));
    QVERIFY(store.save(b));
    ProjectStore reopened(store.directory());
    QStringList errors;
    const auto loaded = reopened.load(&errors);
    QVERIFY(errors.isEmpty());
    QCOMPARE(loaded.size(), 2);
    QCOMPARE(loaded[0].name, a.name);
    QCOMPARE(loaded[0].excluded, a.excluded);
    QCOMPARE(loaded[0].records["a.cpp"].toJson(), record.toJson());
    QCOMPARE(loaded[1].tool, b.tool);
    QVERIFY(loaded[1].records.isEmpty());
    QVERIFY(put(temp.path() + "/source.cpp"));
    QVERIFY(reopened.remove(a.id));
    QCOMPARE(reopened.load().size(), 1);
    QVERIFY(QFile::exists(temp.path() + "/source.cpp"));
}

void CoreTests::exportsAndImportsIndependentConfig()
{
    QTemporaryDir temp;
    Project p; p.id = "original"; p.name = QString::fromUtf8("中文 项目"); p.root = temp.path() + "/source";
    p.tool = temp.path() + "/clang-format.exe"; p.config = p.root + "/.clang-format";
    p.excluded = QStringList{"vendor", "src/skip.cpp"};
    p.records.insert("main.cpp", {"file", "config", "effective", "tool", p.tool, "23", "now", p.root});
    ProjectStore store(temp.path() + "/data"); QVERIFY(store.save(p));
    const QString path = temp.path() + QString::fromUtf8("/项目配置.json");
    QString error;
    QVERIFY2(store.exportConfig(p, path, &error), qPrintable(error));
    QFile file(path); QVERIFY(file.open(QIODevice::ReadOnly)); const auto exportedBytes = file.readAll(); file.close();
    const auto json = QJsonDocument::fromJson(exportedBytes).object();
    QVERIFY(json["records"].toObject().isEmpty());
    Project a, b;
    QVERIFY2(store.importConfig(path, a, &error), qPrintable(error));
    QVERIFY(store.importConfig(path, b));
    QVERIFY(a.id != p.id); QVERIFY(b.id != p.id); QVERIFY(a.id != b.id);
    QCOMPARE(a.name, p.name); QCOMPARE(a.root, p.root); QCOMPARE(a.tool, p.tool);
    QCOMPARE(a.config, p.config); QCOMPARE(a.excluded, p.excluded); QVERIFY(a.records.isEmpty());
    QCOMPARE(store.load().size(), 3);
    a.excluded.clear(); QVERIFY(store.save(a));
    const auto all = store.load();
    for (const auto &item : all) {
        if (item.id == p.id) { QCOMPARE(item.excluded, p.excluded); QCOMPARE(item.records.size(), 1); }
        if (item.id == b.id) QCOMPARE(item.excluded, p.excluded);
    }
    QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(), exportedBytes);
    QVERIFY(!store.exportConfig(p, store.directory() + "/original.json", &error));
    QVERIFY(!error.isEmpty());
#ifdef Q_OS_WIN
    QVERIFY(!store.exportConfig(p, store.directory().toUpper() + "/original.json", &error));
#endif
    for (const auto &item : store.load()) if (item.id == p.id) QCOMPARE(item.records.size(), 1);
}

void CoreTests::rejectsInvalidImports_data()
{
    QTest::addColumn<QString>("mutation");
    for (const char *name : {"syntax", "schema", "root", "exclusion", "missing", "unwritable"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void CoreTests::rejectsInvalidImports()
{
    QFETCH(QString, mutation);
    QTemporaryDir temp;
    Project p; p.id = "original"; p.name = "Keep this"; p.root = temp.path();
    ProjectStore store(temp.path() + "/data"); QVERIFY(store.save(p));
    const QString path = temp.path() + "/input.json";
    QVERIFY(store.exportConfig(p, path));
    QFile file(path); QVERIFY(file.open(QIODevice::ReadOnly));
    auto json = QJsonDocument::fromJson(file.readAll()).object(); file.close();
    if (mutation == "schema") json["schema"] = 99;
    if (mutation == "root") json["root"] = "../relative";
    if (mutation == "exclusion") json["excluded"] = QJsonArray{"../outside"};
    const auto bytes = mutation == "syntax" ? QByteArray("{broken") : QJsonDocument(json).toJson();
    QVERIFY(put(path, bytes));
    QString error;
    Project imported; imported.id = "unchanged";
    if (mutation == "unwritable") {
        QVERIFY(put(temp.path() + "/not-a-directory", "x"));
        QVERIFY(!ProjectStore(temp.path() + "/not-a-directory").importConfig(path, imported, &error));
    } else {
        QVERIFY(!store.importConfig(mutation == "missing" ? path + ".missing" : path, imported, &error));
    }
    QVERIFY(!error.isEmpty()); QCOMPARE(imported.id, QString("unchanged"));
    QCOMPARE(store.load().size(), 1); QCOMPARE(store.load()[0].id, p.id);
    QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(), bytes);
}

void CoreTests::reportsCorruptData()
{
    QTemporaryDir temp;
    QVERIFY(put(temp.path() + "/broken.json", "{broken"));
    QStringList errors;
    QVERIFY(ProjectStore(temp.path()).load(&errors).isEmpty());
    QCOMPARE(errors.size(), 1);
    QVERIFY(put(temp.path() + "/broken.json", "{\"schema\":999}"));
    errors.clear();
    ProjectStore(temp.path()).load(&errors);
    QCOMPARE(errors.size(), 1);
}

void CoreTests::preservesStructurallyCorruptData_data()
{
    QTest::addColumn<QString>("field");
    for (const char *field : {"excludedElement", "recordValue", "recordField", "toolField", "relativeEscape"})
        QTest::newRow(field) << QString::fromLatin1(field);
}

void CoreTests::preservesStructurallyCorruptData()
{
    QFETCH(QString, field);
    QTemporaryDir temp;
    Project p; p.id = "project"; p.name = "Project"; p.root = temp.path();
    ProjectStore store(temp.path() + "/data");
    QVERIFY(store.save(p));
    const QString path = store.directory() + "/project.json";
    QFile file(path); QVERIFY(file.open(QIODevice::ReadOnly));
    auto json = QJsonDocument::fromJson(file.readAll()).object(); file.close();
    if (field == "excludedElement") json["excluded"] = QJsonArray{123};
    if (field == "recordValue") json["records"] = QJsonObject{{"a.cpp", 42}};
    if (field == "recordField") json["records"] = QJsonObject{{"a.cpp", QJsonObject{{"fileHash", 42}}}};
    if (field == "toolField") json["tool"] = QJsonArray{};
    if (field == "relativeEscape") json["excluded"] = QJsonArray{"../outside"};
    const auto corrupted = QJsonDocument(json).toJson();
    QVERIFY(put(path, corrupted));
    QStringList errors;
    QVERIFY(store.load(&errors).isEmpty());
    QCOMPARE(errors.size(), 1);
    QString error;
    QVERIFY(!store.save(p, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), corrupted);
}

void CoreTests::rejectsInvalidId()
{
    QTemporaryDir temp;
    Project a; a.id = "../outside"; a.name = "a"; a.root = temp.path();
    QString error;
    QVERIFY(!ProjectStore(temp.path()).save(a, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!ProjectStore(temp.path()).remove(a.id));
}

void CoreTests::collectsWithExclusionsAndDeduplication()
{
    QTemporaryDir temp;
    Project p; p.root = temp.path(); p.excluded = QStringList{"src/a", "src/one.cpp"};
    for (const QString &name : {"src/a/no.cpp", "src/abc/yes.cpp", "src/one.cpp", "src/two.hpp", ".git/no.c", "readme.txt"})
        QVERIFY(put(temp.path() + "/" + name));
    const auto result = collectFiles(p, {p.root, p.root + "/src/two.hpp", p.root + "/src/a/no.cpp"});
    QVERIFY(result.errors.isEmpty());
    QCOMPARE(result.files.size(), 2);
    QVERIFY(result.files.contains(p.root + "/src/abc/yes.cpp"));
    QVERIFY(result.files.contains(p.root + "/src/two.hpp"));
    QVERIFY(isExcluded(p, p.root + "/src/a/no.cpp"));
    QVERIFY(!isExcluded(p, p.root + "/src/abc/yes.cpp"));
    QCOMPARE(relativePath(p, p.root + "/src/two.hpp"), QString("src/two.hpp"));
    QVERIFY(isSupportedFile("UPPER.CPP"));
}

void CoreTests::ignoresNonCodeFiles()
{
    QTemporaryDir temp;
    Project p; p.root = temp.path();
    for (const QString &name : {"main.CPP", "include/header.H", "icon.png", "assets/image.PNG",
                               "readme.txt", ".clang-format", "library.dll", "build.json", "notes.cpp.png"})
        QVERIFY(put(p.root + "/" + name));
    const auto result = collectFiles(p, {p.root, p.root + "/icon.png", p.root + "/readme.txt"});
    QCOMPARE(result.files, (QStringList{p.root + "/include/header.H", p.root + "/main.CPP"}));
    QVERIFY(result.skipped.isEmpty());
    QVERIFY(result.errors.isEmpty());
}

void CoreTests::respectsRootAndCancellation()
{
    QTemporaryDir temp;
    Project p; p.root = temp.path() + "/root";
    QVERIFY(put(p.root + "/yes.cpp"));
    QVERIFY(put(temp.path() + "/root-other/no.cpp"));
    QVERIFY(!isSafeProjectPath(p.root, temp.path() + "/root-other/no.cpp"));
    const auto outside = collectFiles(p, {temp.path() + "/root-other/no.cpp"});
    QVERIFY(outside.files.isEmpty());
    QVERIFY(!outside.skipped.isEmpty());
    std::atomic_bool cancel{true};
    QVERIFY(collectFiles(p, {p.root}, &cancel).files.isEmpty());
    p.root += "/missing";
    QVERIFY(!collectFiles(p, {p.root}).errors.isEmpty());
}

void CoreTests::skipsJunction()
{
#ifdef Q_OS_WIN
    QTemporaryDir temp;
    Project p; p.root = temp.path() + "/root";
    QVERIFY(QDir().mkpath(p.root));
    const QString target = temp.path() + "/outside";
    QVERIFY(put(target + "/no.cpp"));
    const QString junction = p.root + "/linked";
    QProcess process;
    process.start("powershell.exe", {"-NoProfile", "-NonInteractive", "-Command",
        "New-Item -ItemType Junction -Path '" + junction + "' -Target '" + target + "' | Out-Null"});
    QVERIFY(process.waitForFinished());
    QCOMPARE(process.exitCode(), 0);
    const auto collected = collectFiles(p, {p.root, junction + "/no.cpp"});
    const bool safe = isSafeProjectPath(p.root, junction + "/no.cpp");
    QVERIFY(RemoveDirectoryW(reinterpret_cast<LPCWSTR>(junction.utf16())));
    QVERIFY(collected.files.isEmpty());
    QVERIFY(!safe);
#else
    QSKIP("Windows junction test");
#endif
}

QTEST_GUILESS_MAIN(CoreTests)
#include "test_core.moc"
