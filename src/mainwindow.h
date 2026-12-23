#pragma once

#include "formatter.h"
#include <QFutureWatcher>
#include <QMainWindow>
#include <QSettings>
#include <functional>
#include <memory>

class QComboBox;
class QFileSystemModel;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTableWidget;
class QTreeView;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const QString &dataDirectory, QWidget *parent = nullptr);
    ~MainWindow() override;
    bool isBusy() const;
protected:
    void closeEvent(QCloseEvent *event) override;
private:
    Project *currentProject();
    void buildUi();
    void selectProject();
    void editProject(bool create);
    void deleteProject();
    void exportProjectConfig();
    void importProjectConfig();
    void chooseTool();
    void chooseConfig();
    void inspectTool();
    void validateConfig();
    void addExclusions();
    void removeExclusions();
    void refreshFiles();
    void runSelected(RunMode mode);
    void receiveResult(const QString &projectId, FileResult result);
    void launch(std::function<void()> operation);
    void finishOperation();
    void updateActions();
    bool saveProject(const Project &project);
    void showMessage(const QString &text, bool error = false);
    void clearResults();
    void saveSettings();
    QStringList selectedPaths() const;

    ProjectStore m_store;
    QSettings m_settings;
    QVector<Project> m_projects;
    QStringList m_tools;
    QFutureWatcher<void> m_watcher;
    std::shared_ptr<std::atomic_bool> m_cancel;
    bool m_busy = false, m_batch = false, m_closePending = false;
    int m_done = 0, m_total = 0, m_success = 0, m_failed = 0, m_skipped = 0, m_needsFormat = 0;
    QWidget *m_sidebar = nullptr, *m_configPanel = nullptr, *m_filesPanel = nullptr;
    QListWidget *m_projectList = nullptr, *m_exclusions = nullptr;
    QLabel *m_title = nullptr, *m_version = nullptr, *m_banner = nullptr, *m_summary = nullptr;
    QLineEdit *m_root = nullptr, *m_config = nullptr;
    QComboBox *m_tool = nullptr;
    QFileSystemModel *m_fileModel = nullptr;
    QTreeView *m_tree = nullptr;
    QTableWidget *m_results = nullptr;
    QProgressBar *m_progress = nullptr;
    QPushButton *m_format = nullptr, *m_check = nullptr, *m_cancelButton = nullptr;
    QPushButton *m_edit = nullptr, *m_delete = nullptr, *m_saveConfig = nullptr;
};
