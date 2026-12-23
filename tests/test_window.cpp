#include "mainwindow.h"
#include "project.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTreeView>
#include <QTimer>
#include <QtTest>

static bool put(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

class WindowTests : public QObject {
    Q_OBJECT
private slots:
    void emptyState();
    void restoresIndependentProjects();
    void selectedBatchAndPersistence();
    void onlyCodeFilesShownAndProcessed();
    void savesAndImportsProjectConfig();
    void saveSuffixRespectsOverwriteCancellation();
    void missingImportedRootCanBeRestored();
    void projectEditingAndExclusionActions();
    void cancelBatchFromButton();
    void recordPersistenceKeepsWindowResponsive();
};

void WindowTests::emptyState()
{
    QTemporaryDir temp;
    MainWindow window(temp.path());
    window.show();
    auto *projects = window.findChild<QListWidget *>("projects");
    QVERIFY(projects);
    QCOMPARE(projects->count(), 0);
    auto *format = window.findChild<QPushButton *>("formatButton");
    QVERIFY(format);
    QVERIFY(!format->isEnabled());
    QVERIFY(window.findChild<QPushButton *>("newProjectButton")->isEnabled());
    QVERIFY(window.findChild<QPushButton *>("importProjectConfigButton")->isEnabled());
    QVERIFY(!window.findChild<QPushButton *>("saveProjectConfigButton")->isEnabled());
}

void WindowTests::restoresIndependentProjects()
{
    QTemporaryDir temp;
    Project a; a.id = "a"; a.name = "Project A"; a.root = temp.path(); a.config = "config-a";
    Project b = a; b.id = "b"; b.name = "Project B"; b.config = "config-b";
    ProjectStore store(temp.path() + "/projects");
    QVERIFY(store.save(a)); QVERIFY(store.save(b));
    QSettings settings(temp.path() + "/settings.ini", QSettings::IniFormat);
    settings.setValue("lastProject", "b"); settings.sync();
    MainWindow window(temp.path());
    auto *projects = window.findChild<QListWidget *>("projects");
    QVERIFY(projects);
    QCOMPARE(projects->count(), 2);
    QCOMPARE(projects->currentItem()->text(), b.name);
    QCOMPARE(window.findChild<QLineEdit *>("configPath")->text(), b.config);
    projects->setCurrentRow(0);
    QCOMPARE(window.findChild<QLineEdit *>("configPath")->text(), a.config);
    projects->setCurrentRow(1);
    QCOMPARE(window.findChild<QLineEdit *>("configPath")->text(), b.config);
}

void WindowTests::selectedBatchAndPersistence()
{
    QTemporaryDir temp;
    Project p; p.id = "workspace"; p.name = QString::fromUtf8("示例 C++ 项目");
    p.root = temp.path() + "/source";
    p.tool = QString::fromUtf8(TEST_FORMATTER);
    p.config = p.root + "/.clang-format";
    const QString file = p.root + "/main.cpp";
    const QByteArray original("int main(){return 0;}\n");
    QVERIFY(put(file, original));
    QVERIFY(put(p.config, "BasedOnStyle: LLVM\nIndentWidth: 4\n"));
    p.excluded = QStringList{"vendor"};
    QVERIFY(put(p.root + "/vendor/ignore.cpp", original));
    ProjectStore store(temp.path() + "/data/projects");
    QVERIFY(store.save(p));
    MainWindow window(temp.path() + "/data");
    window.show();
    auto *tree = window.findChild<QTreeView *>("fileTree");
    QVERIFY(tree);
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 15000);
    auto *model = qobject_cast<QFileSystemModel *>(tree->model());
    QVERIFY(model);
    QTRY_VERIFY(model->index(file).isValid());
    tree->selectionModel()->select(model->index(file), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QTest::mouseClick(window.findChild<QPushButton *>("checkButton"), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 15000);
    auto *results = window.findChild<QTableWidget *>("results");
    QVERIFY(results);
    QCOMPARE(results->rowCount(), 1);
    QCOMPARE(results->item(0, 1)->text(), QString::fromUtf8("需要格式化"));
    QVERIFY(store.load()[0].records.isEmpty());
    QTest::mouseClick(window.findChild<QPushButton *>("formatButton"), Qt::LeftButton);
    QVERIFY(window.isBusy());
    QVERIFY(!window.findChild<QListWidget *>("projects")->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 15000);
    QCOMPARE(results->item(0, 1)->text(), QString::fromUtf8("已格式化"));
    QVERIFY(store.load()[0].records.contains("main.cpp"));
    QVERIFY(!store.load()[0].records.contains("vendor/ignore.cpp"));
    QTest::mouseClick(window.findChild<QPushButton *>("checkButton"), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 15000);
    QCOMPARE(results->item(0, 1)->text(), QString::fromUtf8("符合格式"));
    QCOMPARE(results->item(0, 2)->text(), QString::fromUtf8("记录有效"));
    const QString screenshot = qEnvironmentVariable("TEST_SCREENSHOT");
    if (!screenshot.isEmpty()) QVERIFY(window.grab().save(screenshot));
}

void WindowTests::onlyCodeFilesShownAndProcessed()
{
    QTemporaryDir temp;
    Project p; p.id = "filter"; p.name = "Code files only"; p.root = temp.path() + "/source";
    p.tool = QString::fromUtf8(TEST_FORMATTER); p.config = p.root + "/.clang-format";
    QVERIFY(put(p.config, "BasedOnStyle: LLVM\n"));
    QVERIFY(put(p.root + "/main.CPP", "int main(){return 0;}\n"));
    QVERIFY(put(p.root + "/include/types.H", "struct X{int n;};\n"));
    const QByteArray png = QByteArray::fromHex("89504e470d0a1a0a000000ff");
    QVERIFY(put(p.root + "/image.png", png));
    QVERIFY(put(p.root + "/readme.txt", "Do not format\n"));
    QVERIFY(ProjectStore(temp.path() + "/data/projects").save(p));
    MainWindow window(temp.path() + "/data"); window.show();
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 15000);
    auto *tree = window.findChild<QTreeView *>("fileTree");
    auto *model = qobject_cast<QFileSystemModel *>(tree->model());
    QVERIFY(model);
    const auto root = tree->rootIndex();
    auto visibleNames = [&] {
        QStringList names;
        for (int row = 0; row < model->rowCount(root); ++row)
            names.append(model->fileName(model->index(row, 0, root)));
        names.sort(); return names;
    };
    QTRY_COMPARE(visibleNames(), (QStringList{"include", "main.CPP"}));
    window.findChild<QPushButton *>("selectAllButton")->click();
    window.findChild<QPushButton *>("formatButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 15000);
    auto *results = window.findChild<QTableWidget *>("results");
    QCOMPARE(results->rowCount(), 2);
    for (int i = 0; i < 2; ++i) QCOMPARE(results->item(i, 1)->text(), QString::fromUtf8("已格式化"));
    QFile image(p.root + "/image.png"); QVERIFY(image.open(QIODevice::ReadOnly));
    QCOMPARE(image.readAll(), png);
    const auto saved = ProjectStore(temp.path() + "/data/projects").load()[0];
    QCOMPARE(saved.records.size(), 2);
    QVERIFY(!saved.records.contains("image.png"));
}

void WindowTests::savesAndImportsProjectConfig()
{
    QTemporaryDir temp;
    Project p; p.id = "original"; p.name = QString::fromUtf8("中文项目"); p.root = temp.path();
    p.config = temp.path() + "/chosen.clang-format"; p.excluded = QStringList{"vendor", "skip.cpp"};
    ProjectStore store(temp.path() + "/data/projects"); QVERIFY(store.save(p));
    MainWindow window(temp.path() + "/data"); window.show();
    auto *save = window.findChild<QPushButton *>("saveProjectConfigButton");
    auto *import = window.findChild<QPushButton *>("importProjectConfigButton");
    QVERIFY(save); QVERIFY(import);
    QVERIFY(save->isEnabled()); QVERIFY(import->isEnabled());
    const QString path = temp.path() + QString::fromUtf8("/保存的配置.json");
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    auto chooseFile = [&] {
        QTimer::singleShot(80, &window, [&] {
            auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            dialog->setDirectory(temp.path());
            auto *fileName = dialog->findChild<QLineEdit *>("fileNameEdit");
            if (fileName) fileName->setText(QFileInfo(path).fileName());
            QMetaObject::invokeMethod(dialog, "accept");
        });
    };
    chooseFile(); save->click();
    QVERIFY(QFile::exists(path));
    MainWindow destination(temp.path() + "/imported-data"); destination.show();
    import = destination.findChild<QPushButton *>("importProjectConfigButton");
    QVERIFY(import->isEnabled());
    for (int i = 0; i < 2; ++i) {
        chooseFile(); import->click();
        QTRY_VERIFY_WITH_TIMEOUT(!destination.isBusy(), 15000);
        QCOMPARE(destination.findChild<QListWidget *>("projects")->count(), i + 1);
    }
    QCOMPARE(store.load().size(), 1);
    const auto loaded = ProjectStore(temp.path() + "/imported-data/projects").load();
    QCOMPARE(loaded.size(), 2);
    QSet<QString> ids;
    for (const auto &item : loaded) {
        ids.insert(item.id); QVERIFY(item.id != p.id); QCOMPARE(item.root, p.root); QCOMPARE(item.config, p.config);
        QCOMPARE(item.excluded, p.excluded); QVERIFY(item.records.isEmpty());
    }
    QCOMPARE(ids.size(), 2);
    QVERIFY(put(path, "{invalid"));
    chooseFile(); import->click();
    QCOMPARE(destination.findChild<QListWidget *>("projects")->count(), 2);
    QCOMPARE(ProjectStore(temp.path() + "/imported-data/projects").load().size(), 2);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, false);
}

void WindowTests::saveSuffixRespectsOverwriteCancellation()
{
    QTemporaryDir temp;
    Project p; p.id = "original"; p.name = "Project"; p.root = temp.path();
    QVERIFY(ProjectStore(temp.path() + "/data/projects").save(p));
    const QString path = temp.path() + "/existing.json";
    const QByteArray original("Do not replace this file\n");
    QVERIFY(put(path, original));
    MainWindow window(temp.path() + "/data"); window.show();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    bool confirmed = false;
    QTimer::singleShot(80, &window, [&] {
        auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        dialog->setDirectory(temp.path());
        dialog->findChild<QLineEdit *>("fileNameEdit")->setText("existing");
        QTimer::singleShot(80, &window, [&] {
            auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (message) { confirmed = true; message->button(QMessageBox::No)->click(); }
        });
        QMetaObject::invokeMethod(dialog, "accept");
        dialog->reject();
    });
    window.findChild<QPushButton *>("saveProjectConfigButton")->click();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, false);
    QFile file(path); QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), original);
    QVERIFY(confirmed);
}

void WindowTests::missingImportedRootCanBeRestored()
{
    QTemporaryDir temp;
    Project p; p.id = "missing"; p.name = "Moved project"; p.root = temp.path() + "/moved-source";
    p.tool = QString::fromUtf8(TEST_FORMATTER); p.config = temp.path() + "/.clang-format";
    QVERIFY(put(p.config, "BasedOnStyle: LLVM\n"));
    ProjectStore store(temp.path() + "/data/projects");
    const QString path = temp.path() + "/config.json";
    QVERIFY(store.exportConfig(p, path));
    Project imported; QVERIFY(store.importConfig(path, imported));
    MainWindow window(temp.path() + "/data"); window.show();
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 15000);
    auto *tree = window.findChild<QTreeView *>("fileTree");
    QVERIFY(!tree->model());
    QVERIFY(!window.findChild<QPushButton *>("formatButton")->isEnabled());
    QVERIFY(window.findChild<QPushButton *>("editProjectButton")->isEnabled());
    window.findChild<QPushButton *>("refreshButton")->click();
    QVERIFY(!tree->model());
    QVERIFY(put(p.root + "/main.cpp", "int x;\n"));
    window.findChild<QPushButton *>("refreshButton")->click();
    QVERIFY(tree->model());
    QVERIFY(window.findChild<QPushButton *>("formatButton")->isEnabled());
}

void WindowTests::projectEditingAndExclusionActions()
{
    QTemporaryDir temp;
    const QString source = temp.path() + "/source";
    QVERIFY(put(source + "/sample.cpp", "int x;\n"));
    MainWindow window(temp.path() + "/data");
    window.show();
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        dialog->findChild<QLineEdit *>("projectNameInput")->setText("New project");
        dialog->findChild<QLineEdit *>("projectRootInput")->setText(source);
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    window.findChild<QPushButton *>("newProjectButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 10000);
    ProjectStore store(temp.path() + "/data/projects");
    QCOMPARE(store.load().size(), 1);
    QCOMPARE(store.load()[0].name, QString("New project"));
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        dialog->findChild<QLineEdit *>("projectNameInput")->setText("Renamed project");
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    window.findChild<QPushButton *>("editProjectButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 10000);
    QCOMPARE(store.load()[0].name, QString("Renamed project"));
    auto *tree = window.findChild<QTreeView *>("fileTree");
    auto *model = qobject_cast<QFileSystemModel *>(tree->model());
    QTRY_VERIFY(model->index(source + "/sample.cpp").isValid());
    tree->selectionModel()->select(model->index(source + "/sample.cpp"), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    window.findChild<QPushButton *>("excludeButton")->click();
    QCOMPARE(store.load()[0].excluded, QStringList{"sample.cpp"});
    auto *exclusions = window.findChild<QListWidget *>("exclusions");
    exclusions->setCurrentRow(0);
    window.findChild<QPushButton *>("unexcludeButton")->click();
    QVERIFY(store.load()[0].excluded.isEmpty());
    QTimer::singleShot(80, &window, [&] {
        auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (dialog) dialog->button(QMessageBox::Yes)->click();
    });
    window.findChild<QPushButton *>("deleteProjectButton")->click();
    QVERIFY(store.load().isEmpty());
    QVERIFY(QFile::exists(source + "/sample.cpp"));
}

void WindowTests::cancelBatchFromButton()
{
    QTemporaryDir temp;
    Project p; p.id = "slow"; p.name = "Cancel test"; p.root = temp.path() + "/source";
    p.tool = QCoreApplication::applicationDirPath() + "/fake_formatter.exe";
    p.config = p.root + "/.clang-format";
    QVERIFY(put(p.config, "SLOW"));
    const QString file = p.root + "/sample.cpp";
    QVERIFY(put(file, "int x;\n"));
    ProjectStore store(temp.path() + "/data/projects"); QVERIFY(store.save(p));
    MainWindow window(temp.path() + "/data"); window.show();
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 10000);
    auto *tree = window.findChild<QTreeView *>("fileTree");
    auto *model = qobject_cast<QFileSystemModel *>(tree->model());
    QTRY_VERIFY(model->index(file).isValid());
    tree->selectionModel()->select(model->index(file), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    window.findChild<QPushButton *>("formatButton")->click();
    QVERIFY(window.isBusy());
    QTest::qWait(120);
    window.findChild<QPushButton *>("cancelButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 10000);
    QFile source(file); QVERIFY(source.open(QIODevice::ReadOnly));
    QCOMPARE(source.readAll(), QByteArray("int x;\n"));
    QVERIFY(store.load()[0].records.isEmpty());
}

void WindowTests::recordPersistenceKeepsWindowResponsive()
{
    QTemporaryDir temp;
    Project p; p.id = "large"; p.name = "Large history"; p.root = temp.path() + "/source";
    p.tool = QString::fromUtf8(TEST_FORMATTER); p.config = p.root + "/.clang-format";
    QVERIFY(put(p.config, "BasedOnStyle: LLVM\n"));
    const QString file = p.root + "/main.cpp";
    QVERIFY(put(file, "int main(){return 0;}\n"));
    const QString hash(64, 'a');
    const FormatRecord record{hash, hash, hash, hash, p.tool, "23.1.8", "2026-12-23T00:00:00Z", p.root};
    for (int i = 0; i < 40000; ++i) p.records.insert(QString("history/%1.cpp").arg(i), record);
    ProjectStore store(temp.path() + "/data/projects"); QVERIFY(store.save(p));
    MainWindow window(temp.path() + "/data"); window.show();
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 15000);
    auto *tree = window.findChild<QTreeView *>("fileTree");
    auto *model = qobject_cast<QFileSystemModel *>(tree->model());
    QTRY_VERIFY(model->index(file).isValid());
    tree->selectionModel()->select(model->index(file), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QElapsedTimer interval; interval.start();
    qint64 largestGap = 0;
    QTimer heartbeat;
    connect(&heartbeat, &QTimer::timeout, &window, [&] {
        largestGap = qMax(largestGap, interval.restart());
    });
    heartbeat.start(10);
    window.findChild<QPushButton *>("formatButton")->click();
    QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 60000);
    QTest::qWait(40);
    heartbeat.stop();
    qInfo() << "Largest GUI event gap with 40,000 records (ms):" << largestGap;
    QVERIFY2(largestGap < 200, qPrintable(QString("GUI blocked for %1 ms").arg(largestGap)));
    QVERIFY(store.load()[0].records.contains("main.cpp"));
}

QTEST_MAIN(WindowTests)
#include "test_window.moc"
