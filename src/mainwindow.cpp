#include "mainwindow.h"
#include "files.h"
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTreeView>
#include <QUuid>
#include <QVBoxLayout>
#include <QtConcurrent>

static QPushButton *button(const QString &text, const char *name, QBoxLayout *layout)
{
    auto *widget = new QPushButton(text);
    widget->setObjectName(QString::fromLatin1(name));
    layout->addWidget(widget);
    return widget;
}

MainWindow::MainWindow(const QString &dataDirectory, QWidget *parent)
    : QMainWindow(parent), m_store(dataDirectory + "/projects"),
      m_settings(dataDirectory + "/settings.ini", QSettings::IniFormat)
{
    QDir().mkpath(dataDirectory);
    m_tools = m_settings.value("tools").toStringList();
    for (const QString &directory : {QCoreApplication::applicationDirPath(), QDir::currentPath(),
                                    QCoreApplication::applicationDirPath() + "/tools"}) {
        for (const auto &name : QDir(directory).entryList({"clang-format*.exe"}, QDir::Files))
            m_tools.append(QDir(directory).absoluteFilePath(name));
    }
    const QString systemTool = QStandardPaths::findExecutable("clang-format");
    if (!systemTool.isEmpty()) m_tools.append(systemTool);
    m_tools.removeDuplicates();
    QStringList errors;
    m_projects = m_store.load(&errors);
    for (const auto &project : m_projects)
        if (!project.tool.isEmpty() && !m_tools.contains(project.tool)) m_tools.append(project.tool);
    buildUi();
    connect(&m_watcher, &QFutureWatcher<void>::finished, this, &MainWindow::finishOperation);
    for (const auto &project : m_projects) m_projectList->addItem(project.name);
    const QString last = m_settings.value("lastProject").toString();
    int row = m_projects.isEmpty() ? -1 : 0;
    for (int i = 0; i < m_projects.size(); ++i) if (m_projects[i].id == last) row = i;
    m_projectList->setCurrentRow(row);
    if (row == -1) selectProject();
    if (!errors.isEmpty()) showMessage(errors.join('\n'), true);
    if (!restoreGeometry(m_settings.value("geometry").toByteArray())) resize(1240, 850);
}

MainWindow::~MainWindow()
{
    if (m_cancel) m_cancel->store(true);
    m_watcher.waitForFinished();
    saveSettings();
}

bool MainWindow::isBusy() const { return m_busy; }

Project *MainWindow::currentProject()
{
    const int row = m_projectList->currentRow();
    return row >= 0 && row < m_projects.size() ? &m_projects[row] : nullptr;
}

void MainWindow::buildUi()
{
    setWindowTitle(QString::fromUtf8("Clang Format Tool · 项目格式管理"));
    setMinimumSize(1000, 720);
    setStyleSheet(QString::fromUtf8(R"(
        QMainWindow { background: #f3f5f8; }
        QWidget { font-family: "Microsoft YaHei UI", "Segoe UI"; font-size: 13px; color: #243247; }
        QPushButton { padding: 7px 13px; border: 1px solid #cdd6e1; border-radius: 5px; background: white; }
        QPushButton:hover { background: #edf3ff; border-color: #8ca9dc; }
        QPushButton:disabled { color: #9ba5b2; background: #f1f3f6; }
        QPushButton#formatButton { background: #2563c9; color: white; border-color: #2563c9; }
        QPushButton#formatButton:disabled { background: #a8bbd9; border-color: #a8bbd9; }
        QLineEdit, QComboBox { padding: 6px; border: 1px solid #d4dce6; border-radius: 4px; background: white; }
        QListWidget, QTreeView, QTableWidget { background: white; border: 1px solid #dce2ea; border-radius: 4px; }
        QAbstractItemView::item { padding: 5px; }
        QAbstractItemView::item:selected { background: #e0ebff; color: #163b74; }
        QHeaderView::section { background: #edf1f7; padding: 7px; border: none; border-bottom: 1px solid #dce2ea; }
        QLabel#projectTitle { font-size: 23px; font-weight: bold; }
        QLabel#brand { font-size: 18px; font-weight: bold; color: #17468d; }
        QProgressBar { border: 1px solid #dce2ea; border-radius: 4px; text-align: center; background: white; }
        QProgressBar::chunk { background: #4b82d4; }
    )"));
    auto *central = new QWidget;
    auto *outer = new QHBoxLayout(central);
    outer->setContentsMargins(18, 18, 18, 18);
    outer->setSpacing(20);
    m_sidebar = new QWidget;
    m_sidebar->setFixedWidth(205);
    auto *side = new QVBoxLayout(m_sidebar);
    side->setContentsMargins(0, 0, 0, 0);
    auto *brand = new QLabel("Clang Format Tool"); brand->setObjectName("brand");
    side->addWidget(brand);
    side->addWidget(new QLabel(QString::fromUtf8("项目工作空间")));
    auto *create = button(QString::fromUtf8("＋ 新建项目"), "newProjectButton", side);
    auto *import = button(QString::fromUtf8("导入项目配置…"), "importProjectConfigButton", side);
    m_projectList = new QListWidget; m_projectList->setObjectName("projects");
    side->addWidget(m_projectList, 1);
    auto *projectActions = new QHBoxLayout;
    m_edit = button(QString::fromUtf8("编辑"), "editProjectButton", projectActions);
    m_delete = button(QString::fromUtf8("删除"), "deleteProjectButton", projectActions);
    side->addLayout(projectActions);
    m_saveConfig = button(QString::fromUtf8("保存项目配置…"), "saveProjectConfigButton", side);
    auto *storageHint = new QLabel(QString::fromUtf8("每个项目独立保存工具、\n格式配置、排除项和记录。"));
    storageHint->setStyleSheet("color: #68778b; padding-top: 8px;");
    side->addWidget(storageHint);
    outer->addWidget(m_sidebar);

    auto *content = new QVBoxLayout;
    content->setSpacing(10);
    m_title = new QLabel; m_title->setObjectName("projectTitle");
    content->addWidget(m_title);
    m_configPanel = new QWidget;
    auto *form = new QFormLayout(m_configPanel);
    form->setContentsMargins(0, 0, 0, 0);
    m_root = new QLineEdit; m_root->setReadOnly(true);
    form->addRow(QString::fromUtf8("根目录"), m_root);
    auto *toolRow = new QHBoxLayout;
    m_tool = new QComboBox; m_tool->setObjectName("toolPath");
    m_tool->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_tool->setMinimumContentsLength(28);
    toolRow->addWidget(m_tool, 1);
    auto *chooseToolButton = button(QString::fromUtf8("选择程序…"), "chooseToolButton", toolRow);
    auto *inspectButton = button(QString::fromUtf8("识别版本"), "inspectToolButton", toolRow);
    form->addRow("clang-format", toolRow);
    m_version = new QLabel; m_version->setWordWrap(true);
    m_version->setStyleSheet("color: #536780;");
    form->addRow(QString::fromUtf8("实际版本"), m_version);
    auto *configRow = new QHBoxLayout;
    m_config = new QLineEdit; m_config->setObjectName("configPath"); m_config->setReadOnly(true);
    configRow->addWidget(m_config, 1);
    auto *chooseConfigButton = button(QString::fromUtf8("选择配置…"), "chooseConfigButton", configRow);
    auto *validateButton = button(QString::fromUtf8("验证配置"), "validateConfigButton", configRow);
    form->addRow(QString::fromUtf8("格式配置"), configRow);
    content->addWidget(m_configPanel);
    m_banner = new QLabel; m_banner->setWordWrap(true); m_banner->setTextInteractionFlags(Qt::TextSelectableByMouse);
    content->addWidget(m_banner);

    auto *vertical = new QSplitter(Qt::Vertical);
    m_filesPanel = new QWidget;
    auto *files = new QVBoxLayout(m_filesPanel);
    files->setContentsMargins(0, 0, 0, 0);
    auto *fileActions = new QHBoxLayout;
    fileActions->addWidget(new QLabel(QString::fromUtf8("项目文件  ·  Ctrl / Shift 多选文件或文件夹")), 1);
    auto *selectAll = button(QString::fromUtf8("选中全部"), "selectAllButton", fileActions);
    auto *refresh = button(QString::fromUtf8("刷新"), "refreshButton", fileActions);
    files->addLayout(fileActions);
    auto *fileSplit = new QSplitter;
    m_fileModel = new QFileSystemModel(this);
    m_fileModel->setReadOnly(true);
    m_fileModel->setFilter(QDir::AllEntries | QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    m_fileModel->setNameFilters(codeFileFilters());
    m_fileModel->setNameFilterDisables(false);
    m_tree = new QTreeView; m_tree->setObjectName("fileTree"); m_tree->setModel(m_fileModel);
    m_tree->setHeaderHidden(true);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setSortingEnabled(true); m_tree->sortByColumn(0, Qt::AscendingOrder);
    for (int i = 1; i < 4; ++i) m_tree->hideColumn(i);
    fileSplit->addWidget(m_tree);
    auto *exclusionPanel = new QWidget;
    auto *exclusionLayout = new QVBoxLayout(exclusionPanel);
    exclusionLayout->setContentsMargins(8, 0, 0, 0);
    exclusionLayout->addWidget(new QLabel(QString::fromUtf8("排除项 · 目录包含全部子文件")));
    m_exclusions = new QListWidget; m_exclusions->setObjectName("exclusions");
    m_exclusions->setSelectionMode(QAbstractItemView::ExtendedSelection);
    exclusionLayout->addWidget(m_exclusions, 1);
    auto *excludeActions = new QHBoxLayout;
    auto *exclude = button(QString::fromUtf8("排除所选"), "excludeButton", excludeActions);
    auto *restore = button(QString::fromUtf8("移除排除"), "unexcludeButton", excludeActions);
    exclusionLayout->addLayout(excludeActions);
    fileSplit->addWidget(exclusionPanel);
    fileSplit->setSizes({550, 300});
    files->addWidget(fileSplit, 1);
    auto *extensions = new QLabel(QString::fromUtf8("只显示文件夹及 C/C++ 源码、头文件；自动跳过版本库元数据、符号链接和目录联接。"));
    extensions->setStyleSheet("color: #68778b; font-size: 12px;");
    files->addWidget(extensions);
    vertical->addWidget(m_filesPanel);

    auto *resultPanel = new QWidget;
    auto *resultLayout = new QVBoxLayout(resultPanel);
    resultLayout->setContentsMargins(0, 6, 0, 0);
    resultLayout->addWidget(new QLabel(QString::fromUtf8("处理结果 · 当前格式与历史执行记录分别验证")));
    m_results = new QTableWidget(0, 5); m_results->setObjectName("results");
    m_results->setHorizontalHeaderLabels({QString::fromUtf8("文件"), QString::fromUtf8("当前格式"),
        QString::fromUtf8("执行记录"), QString::fromUtf8("检查时间"), QString::fromUtf8("详情")});
    m_results->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_results->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_results->setAlternatingRowColors(true); m_results->verticalHeader()->hide();
    m_results->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int i = 1; i <= 3; ++i) m_results->horizontalHeader()->setSectionResizeMode(i, QHeaderView::ResizeToContents);
    m_results->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    resultLayout->addWidget(m_results);
    vertical->addWidget(resultPanel);
    vertical->setSizes({300, 220});
    content->addWidget(vertical, 1);
    auto *actions = new QHBoxLayout;
    m_format = button(QString::fromUtf8("格式化所选"), "formatButton", actions);
    m_check = button(QString::fromUtf8("仅检查所选"), "checkButton", actions);
    m_cancelButton = button(QString::fromUtf8("取消"), "cancelButton", actions);
    actions->addStretch();
    m_progress = new QProgressBar; m_progress->setRange(0, 1); m_progress->setValue(0);
    m_progress->setFixedWidth(210); actions->addWidget(m_progress);
    content->addLayout(actions);
    m_summary = new QLabel(QString::fromUtf8("就绪")); content->addWidget(m_summary);
    outer->addLayout(content, 1);
    setCentralWidget(central);

    connect(create, &QPushButton::clicked, this, [this] { editProject(true); });
    connect(import, &QPushButton::clicked, this, &MainWindow::importProjectConfig);
    connect(m_saveConfig, &QPushButton::clicked, this, &MainWindow::exportProjectConfig);
    connect(m_edit, &QPushButton::clicked, this, [this] { editProject(false); });
    connect(m_delete, &QPushButton::clicked, this, &MainWindow::deleteProject);
    connect(m_projectList, &QListWidget::currentRowChanged, this, &MainWindow::selectProject);
    connect(chooseToolButton, &QPushButton::clicked, this, &MainWindow::chooseTool);
    connect(inspectButton, &QPushButton::clicked, this, &MainWindow::inspectTool);
    connect(chooseConfigButton, &QPushButton::clicked, this, &MainWindow::chooseConfig);
    connect(validateButton, &QPushButton::clicked, this, &MainWindow::validateConfig);
    connect(refresh, &QPushButton::clicked, this, &MainWindow::refreshFiles);
    connect(selectAll, &QPushButton::clicked, m_tree, &QTreeView::selectAll);
    connect(exclude, &QPushButton::clicked, this, &MainWindow::addExclusions);
    connect(restore, &QPushButton::clicked, this, &MainWindow::removeExclusions);
    connect(m_format, &QPushButton::clicked, this, [this] { runSelected(RunMode::Format); });
    connect(m_check, &QPushButton::clicked, this, [this] { runSelected(RunMode::Check); });
    connect(m_cancelButton, &QPushButton::clicked, this, [this] {
        if (m_cancel) m_cancel->store(true);
        m_cancelButton->setEnabled(false); m_summary->setText(QString::fromUtf8("正在取消…"));
    });
    connect(m_tool, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        auto *project = currentProject();
        if (!project || m_busy) return;
        Project next = *project; next.tool = m_tool->itemText(index);
        if (saveProject(next)) { *project = next; clearResults(); inspectTool(); }
        else { QSignalBlocker blocker(m_tool); m_tool->setCurrentText(project->tool); }
    });
    connect(m_results, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        const auto *detail = m_results->item(row, 4);
        if (detail) QMessageBox::information(this, QString::fromUtf8("处理详情"), detail->text());
    });
}

void MainWindow::selectProject()
{
    if (m_busy) return;
    clearResults();
    auto *project = currentProject();
    m_title->setText(project ? project->name : tr("创建你的第一个项目"));
    m_root->setText(project ? QDir::toNativeSeparators(project->root) : QString());
    m_config->setText(project ? project->config : QString());
    m_config->setToolTip(m_config->text());
    {
        QSignalBlocker blocker(m_tool);
        m_tool->clear(); m_tool->addItems(m_tools);
        m_tool->setCurrentIndex(project ? m_tools.indexOf(project->tool) : -1);
    }
    m_version->setText(project && !project->tool.isEmpty() ? tr("等待识别…") : tr("尚未选择程序"));
    m_exclusions->clear();
    if (project) {
        m_exclusions->addItems(project->excluded);
        if (QFileInfo(project->root).isDir()) {
            m_tree->setModel(m_fileModel);
            m_tree->setRootIndex(m_fileModel->setRootPath(project->root));
            for (int i = 1; i < 4; ++i) m_tree->hideColumn(i);
        } else {
            m_tree->setModel(nullptr);
        }
        m_settings.setValue("lastProject", project->id);
        showMessage(QFileInfo(project->root).isDir()
            ? tr("选择文件或文件夹后操作。仅检查不会修改文件；格式化会写回源码。")
            : tr("项目根目录不存在，请点击“编辑”重新选择本机目录。"), !QFileInfo(project->root).isDir());
    } else {
        m_tree->setModel(nullptr);
        showMessage(tr("点击左侧“新建项目”，选择源码根目录，再选择 clang-format 程序和格式配置。"));
    }
    updateActions();
    if (project && !project->tool.isEmpty()) inspectTool();
}

bool MainWindow::saveProject(const Project &project)
{
    QString error;
    if (!m_store.save(project, &error)) {
        showMessage(tr("项目保存失败：%1").arg(error), true);
        return false;
    }
    return true;
}

void MainWindow::editProject(bool create)
{
    if (m_busy || (!create && !currentProject())) return;
    Project edited = create ? Project{} : *currentProject();
    QDialog dialog(this);
    dialog.setWindowTitle(create ? tr("新建项目") : tr("编辑项目"));
    dialog.resize(610, 180);
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *name = new QLineEdit(edited.name); name->setObjectName("projectNameInput");
    auto *root = new QLineEdit(edited.root); root->setObjectName("projectRootInput");
    auto *rootRow = new QHBoxLayout; rootRow->addWidget(root);
    auto *browse = button(tr("浏览…"), "browseProjectRoot", rootRow);
    form->addRow(tr("项目名称"), name); form->addRow(tr("根目录"), rootRow);
    layout->addLayout(form);
    auto *error = new QLabel; error->setStyleSheet("color: #b42318;"); layout->addWidget(error);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    layout->addWidget(buttons);
    connect(browse, &QPushButton::clicked, &dialog, [&] {
        const auto selected = QFileDialog::getExistingDirectory(&dialog, tr("选择项目根目录"), root->text());
        if (!selected.isEmpty()) {
            root->setText(selected);
            if (name->text().trimmed().isEmpty()) name->setText(QFileInfo(selected).fileName());
        }
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (name->text().trimmed().isEmpty() || !QFileInfo(root->text()).isDir()
            || !QDir::isAbsolutePath(root->text())) {
            error->setText(tr("请输入项目名称，并选择存在的绝对路径目录。")); return;
        }
        if (!isSafeProjectPath(root->text(), root->text())) {
            error->setText(tr("根目录不能是符号链接或目录联接，请选择实际目录。")); return;
        }
        dialog.accept();
    });
    if (dialog.exec() != QDialog::Accepted) return;
    const QString newRoot = QDir::cleanPath(QDir::fromNativeSeparators(root->text()));
    if (edited.root != newRoot) edited.records.clear();
    edited.name = name->text().trimmed(); edited.root = newRoot;
    if (create) {
        edited.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        edited.tool = m_tools.value(0);
        const QString localConfig = QDir(newRoot).filePath(".clang-format");
        if (QFileInfo(localConfig).isFile()) edited.config = localConfig;
    }
    if (!saveProject(edited)) return;
    if (create) {
        m_projects.append(edited); m_projectList->addItem(edited.name);
        m_projectList->setCurrentRow(m_projects.size() - 1);
    } else {
        *currentProject() = edited;
        m_projectList->currentItem()->setText(edited.name); selectProject();
    }
    saveSettings();
}

void MainWindow::deleteProject()
{
    auto *project = currentProject();
    if (!project || m_busy) return;
    if (QMessageBox::question(this, tr("删除项目"), tr("删除“%1”的项目配置和执行记录？源文件会保留。").arg(project->name),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    QString error;
    if (!m_store.remove(project->id, &error)) { showMessage(error, true); return; }
    const int row = m_projectList->currentRow();
    {
        QSignalBlocker blocker(m_projectList);
        m_projects.removeAt(row); delete m_projectList->takeItem(row);
        m_projectList->setCurrentRow(m_projects.isEmpty() ? -1 : qMin(row, m_projects.size() - 1));
    }
    selectProject(); saveSettings();
}

void MainWindow::exportProjectConfig()
{
    const auto *project = currentProject();
    if (!project || m_busy) return;
    QFileDialog dialog(this, tr("保存项目配置（包含路径和排除项，不包含源码及执行记录）"),
        QDir::homePath() + "/project.clang-format-project.json", tr("项目配置 (*.json)"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix("json");
    if (dialog.exec() != QDialog::Accepted) return;
    const QString path = dialog.selectedFiles().value(0);
    if (path.isEmpty()) return;
    QString error;
    if (!m_store.exportConfig(*project, path, &error)) { showMessage(tr("保存配置失败：%1").arg(error), true); return; }
    showMessage(tr("项目配置已保存：%1。文件中保存的是路径，移动到其他电脑后可重新选择路径。").arg(path));
}

void MainWindow::importProjectConfig()
{
    if (m_busy) return;
    const QString path = QFileDialog::getOpenFileName(this, tr("导入项目配置"), QString(), tr("项目配置 (*.json)"));
    if (path.isEmpty()) return;
    QString error;
    Project imported;
    if (!m_store.importConfig(path, imported, &error)) { showMessage(tr("导入配置失败：%1").arg(error), true); return; }
    if (!imported.tool.isEmpty() && !m_tools.contains(imported.tool)) m_tools.append(imported.tool);
    m_projects.append(imported); m_projectList->addItem(imported.name);
    m_projectList->setCurrentRow(m_projects.size() - 1);
    saveSettings();
    if (QFileInfo(imported.root).isDir()) showMessage(tr("已导入为独立项目，未带入历史执行记录。"));
}

void MainWindow::chooseTool()
{
    auto *project = currentProject();
    if (!project || m_busy) return;
    const QString selected = QFileDialog::getOpenFileName(this, tr("选择 clang-format 程序"), project->tool,
                                                        tr("可执行程序 (*.exe);;所有文件 (*)"));
    if (selected.isEmpty()) return;
    Project next = *project; next.tool = selected;
    if (!saveProject(next)) return;
    *project = next;
    if (!m_tools.contains(selected)) m_tools.append(selected);
    saveSettings(); selectProject();
}

void MainWindow::chooseConfig()
{
    auto *project = currentProject();
    if (!project || m_busy) return;
    const QString selected = QFileDialog::getOpenFileName(this, tr("选择 .clang-format 配置文件"),
        project->config.isEmpty() ? project->root : project->config, tr("所有文件 (*)"));
    if (selected.isEmpty()) return;
    Project next = *project; next.config = selected;
    if (!saveProject(next)) return;
    *project = next; m_config->setText(selected); m_config->setToolTip(selected);
    clearResults(); updateActions(); validateConfig();
}

void MainWindow::inspectTool()
{
    auto *project = currentProject();
    if (!project || m_busy || project->tool.isEmpty()) return;
    const QString path = project->tool;
    m_batch = false;
    m_version->setText(tr("正在识别实际版本…"));
    launch([this, path] {
        const auto info = Formatter().inspectTool(path, m_cancel.get());
        QMetaObject::invokeMethod(this, [this, info] {
            m_version->setText(info.version.isEmpty() ? tr("识别失败") : info.version);
            if (!info.ok) showMessage(info.error, true);
        }, Qt::QueuedConnection);
    });
}

void MainWindow::validateConfig()
{
    auto *project = currentProject();
    if (!project || m_busy) return;
    const Project snapshot = *project;
    m_batch = false;
    showMessage(tr("正在使用所选工具验证配置…"));
    launch([this, snapshot] {
        const auto error = Formatter().validateConfig(snapshot, m_cancel.get());
        QMetaObject::invokeMethod(this, [this, error] {
            showMessage(error.isEmpty() ? tr("配置验证通过（C/C++）。执行时会逐文件再次验证。") : error, !error.isEmpty());
        }, Qt::QueuedConnection);
    });
}

QStringList MainWindow::selectedPaths() const
{
    QStringList paths;
    if (!m_tree->selectionModel()) return paths;
    for (const auto &index : m_tree->selectionModel()->selectedRows(0)) paths.append(m_fileModel->filePath(index));
    return paths;
}

void MainWindow::addExclusions()
{
    auto *project = currentProject();
    if (!project || m_busy) return;
    Project next = *project;
    const auto selected = selectedPaths();
    if (selected.isEmpty()) { showMessage(tr("请先在文件树中选择要排除的文件或文件夹。")); return; }
    for (const auto &path : selected) {
        if (isSafeProjectPath(next.root, path)) next.excluded.append(relativePath(next, path));
    }
    next.excluded.removeDuplicates(); next.excluded.sort();
    if (!saveProject(next)) return;
    *project = next; m_exclusions->clear(); m_exclusions->addItems(project->excluded); clearResults();
    showMessage(tr("排除规则已保存。即使手动选中这些目标，也不会处理。"));
}

void MainWindow::removeExclusions()
{
    auto *project = currentProject();
    if (!project || m_busy) return;
    Project next = *project;
    for (const auto *item : m_exclusions->selectedItems()) next.excluded.removeAll(item->text());
    if (!saveProject(next)) return;
    *project = next; m_exclusions->clear(); m_exclusions->addItems(project->excluded); clearResults();
}

void MainWindow::refreshFiles()
{
    if (m_busy || !currentProject()) return;
    const QString root = currentProject()->root;
    m_fileModel->setRootPath(QString());
    m_tree->setModel(QFileInfo(root).isDir() ? m_fileModel : nullptr);
    if (m_tree->model()) {
        m_tree->setRootIndex(m_fileModel->setRootPath(root));
        for (int i = 1; i < 4; ++i) m_tree->hideColumn(i);
    }
    clearResults();
    showMessage(QFileInfo(root).isDir() ? tr("文件树已刷新，请重新选择目标。") : tr("项目根目录不存在，请编辑项目。"), !QFileInfo(root).isDir());
    updateActions();
}

void MainWindow::runSelected(RunMode mode)
{
    auto *project = currentProject();
    if (!project || m_busy) return;
    const QStringList targets = selectedPaths();
    if (targets.isEmpty()) { showMessage(tr("请先选择要处理的文件或文件夹。")); return; }
    const Project snapshot = *project;
    clearResults(); m_batch = true;
    showMessage(mode == RunMode::Format ? tr("正在格式化。已完成的文件会保存；取消保留尚未写入的文件。")
                                       : tr("正在检查当前格式和历史记录，不修改源文件。"));
    launch([this, snapshot, targets, mode] {
        const auto collected = collectFiles(snapshot, targets, m_cancel.get());
        QMetaObject::invokeMethod(this, [this, collected] {
            m_total = collected.files.size() + collected.skipped.size() + collected.errors.size();
            m_progress->setRange(0, qMax(1, m_total));
            if (!m_total) showMessage(tr("没有可处理的 C/C++ 文件。"));
        }, Qt::QueuedConnection);
        auto deliver = [this, id = snapshot.id](const FileResult &result) {
            QMetaObject::invokeMethod(this, [this, id, result] { receiveResult(id, result); }, Qt::QueuedConnection);
        };
        for (const auto &path : collected.skipped) {
            FileResult result; result.file = path; result.state = FormatState::Skipped;
            result.message = tr("排除项、链接或不支持的类型"); deliver(result);
        }
        for (const auto &error : collected.errors) {
            FileResult result; result.file = snapshot.root; result.message = error; deliver(result);
        }
        Formatter formatter;
        Project working = snapshot;
        for (const auto &file : collected.files) {
            if (m_cancel->load()) break;
            auto result = formatter.process(working, file, mode, m_cancel.get());
            if (result.record) {
                const QString relative = relativePath(working, file);
                const bool existed = working.records.contains(relative);
                const auto previous = working.records.value(relative);
                working.records.insert(relative, *result.record);
                QString error;
                if (!m_store.save(working, &error)) {
                    if (existed) working.records.insert(relative, previous);
                    else working.records.remove(relative);
                    result.record.reset();
                    result.history = RecordState::Unknown;
                    result.state = FormatState::Error;
                    result.message = tr("源文件已处理，但执行记录保存失败：%1").arg(error);
                }
            }
            deliver(result);
        }
    });
}

void MainWindow::receiveResult(const QString &projectId, FileResult result)
{
    Project *project = nullptr;
    for (auto &candidate : m_projects) if (candidate.id == projectId) { project = &candidate; break; }
    if (!project) return;
    if (result.record) project->records.insert(relativePath(*project, result.file), *result.record);
    ++m_done;
    if (result.state == FormatState::Error) ++m_failed;
    else if (result.state == FormatState::Skipped || result.state == FormatState::Cancelled) ++m_skipped;
    else { ++m_success; if (result.state == FormatState::NeedsFormat) ++m_needsFormat; }
    const int row = m_results->rowCount(); m_results->insertRow(row);
    const QStringList values{relativePath(*project, result.file), formatStateText(result.state),
                             recordStateText(result.history), result.checkedAt, result.message};
    for (int i = 0; i < values.size(); ++i) {
        auto *item = new QTableWidgetItem(values[i]); item->setToolTip(values[i]);
        if (result.state == FormatState::Error) item->setForeground(QColor("#b42318"));
        else if (result.state == FormatState::NeedsFormat) item->setForeground(QColor("#a15c00"));
        m_results->setItem(row, i, item);
    }
    m_progress->setValue(m_done);
    m_summary->setText(tr("已处理 %1 / %2 · 成功 %3 · 失败 %4 · 跳过 %5 · 需格式化 %6")
                       .arg(m_done).arg(m_total).arg(m_success).arg(m_failed).arg(m_skipped).arg(m_needsFormat));
}

void MainWindow::launch(std::function<void()> operation)
{
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_busy = true;
    m_summary->setText(tr("处理中…"));
    if (m_batch) { m_progress->setRange(0, 0); }
    updateActions();
    m_watcher.setFuture(QtConcurrent::run(std::move(operation)));
}

void MainWindow::finishOperation()
{
    m_busy = false;
    if (m_batch) {
        m_progress->setRange(0, qMax(1, m_total)); m_progress->setValue(m_done);
        const QString prefix = m_cancel->load() ? tr("已取消") : tr("已完成");
        m_summary->setText(tr("%1 · 已处理 %2 / %3 · 成功 %4 · 失败 %5 · 跳过 %6 · 需格式化 %7")
            .arg(prefix).arg(m_done).arg(m_total).arg(m_success).arg(m_failed).arg(m_skipped).arg(m_needsFormat));
        showMessage(tr("结果是检查时刻的快照。文件、工具或配置变化后，请再次检查。"), m_failed > 0);
    } else {
        m_summary->setText(m_cancel->load() ? tr("已取消") : tr("就绪"));
    }
    m_batch = false;
    updateActions();
    if (m_closePending) close();
}

void MainWindow::updateActions()
{
    const auto *project = currentProject();
    m_sidebar->setEnabled(!m_busy);
    m_projectList->setEnabled(!m_busy);
    m_configPanel->setEnabled(project && !m_busy);
    m_filesPanel->setEnabled(project && !m_busy);
    m_edit->setEnabled(project && !m_busy); m_delete->setEnabled(project && !m_busy);
    m_saveConfig->setEnabled(project && !m_busy);
    const bool ready = project && !m_busy && QFileInfo(project->root).isDir() && !project->tool.isEmpty() && !project->config.isEmpty();
    m_format->setEnabled(ready); m_check->setEnabled(ready);
    m_cancelButton->setEnabled(m_busy);
}

void MainWindow::showMessage(const QString &text, bool error)
{
    m_banner->setText(text);
    m_banner->setStyleSheet(error ? "padding: 9px; background: #fff1f0; color: #9c2b20; border-radius: 5px;"
                                 : "padding: 9px; background: #eaf1fc; color: #35577f; border-radius: 5px;");
}

void MainWindow::clearResults()
{
    m_results->setRowCount(0);
    m_done = m_total = m_success = m_failed = m_skipped = m_needsFormat = 0;
    m_progress->setRange(0, 1); m_progress->setValue(0);
    m_summary->setText(tr("就绪"));
}

void MainWindow::saveSettings()
{
    m_settings.setValue("tools", m_tools);
    m_settings.setValue("geometry", saveGeometry());
    m_settings.setValue("lastProject", currentProject() ? currentProject()->id : QString());
    m_settings.sync();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_busy) {
        m_closePending = true;
        m_cancel->store(true);
        m_summary->setText(tr("正在结束任务并关闭…"));
        event->ignore();
    } else {
        saveSettings(); event->accept();
    }
}
