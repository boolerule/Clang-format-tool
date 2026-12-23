#include "files.h"
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <functional>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

static QString pathKey(const QString &path)
{
    const auto clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
    return clean.toCaseFolded();
#else
    return clean;
#endif
}

static bool reparsePoint(const QString &path)
{
#ifdef Q_OS_WIN
    const DWORD attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(path.utf16()));
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return true;
#endif
    return QFileInfo(path).isSymLink();
}

QStringList codeFileFilters()
{
    return {"*.c", "*.cc", "*.cpp", "*.cxx", "*.h", "*.hh", "*.hpp", "*.hxx", "*.inl", "*.ipp"};
}

bool isSupportedFile(const QString &path)
{
    return codeFileFilters().contains("*." + QFileInfo(path).suffix(), Qt::CaseInsensitive);
}

bool isSafeProjectPath(const QString &root, const QString &path)
{
    const QString base = QDir::cleanPath(QFileInfo(root).absoluteFilePath());
    QString candidate = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    const QString baseKey = pathKey(base), candidateKey = pathKey(candidate);
    const QString prefix = baseKey.endsWith('/') ? baseKey : baseKey + '/';
    if (candidateKey != baseKey && !candidateKey.startsWith(prefix)) return false;
    while (true) {
        if (reparsePoint(candidate)) return false;
        if (pathKey(candidate) == baseKey) return true;
        const QString parent = QFileInfo(candidate).absolutePath();
        if (parent == candidate) return false;
        candidate = parent;
    }
}

QString relativePath(const Project &project, const QString &path)
{
    return QDir::fromNativeSeparators(QDir(project.root).relativeFilePath(path));
}

bool isExcluded(const Project &project, const QString &path)
{
    const QString relative = pathKey(relativePath(project, path));
    for (const QString &part : relative.split('/'))
        if (part == ".git" || part == ".svn" || part == ".hg") return true;
    for (const QString &item : project.excluded) {
        const QString rule = pathKey(item);
        if (rule == "." || relative == rule || relative.startsWith(rule + '/')) return true;
    }
    return false;
}

FileCollection collectFiles(const Project &project, const QStringList &selected, const std::atomic_bool *cancel)
{
    FileCollection result;
    if (!QFileInfo(project.root).isDir()) {
        result.errors.append(QString::fromUtf8("项目根目录不存在：%1").arg(project.root));
        return result;
    }
    QSet<QString> visited;
    std::function<void(const QString &)> visit = [&](const QString &input) {
        if (cancel && cancel->load()) return;
        const QString path = QDir::cleanPath(QFileInfo(input).absoluteFilePath());
        const QFileInfo info(path);
        if (!info.isDir() && !isSupportedFile(path)) return;
        const QString key = pathKey(path);
        if (visited.contains(key)) return;
        visited.insert(key);
        if (!isSafeProjectPath(project.root, path) || isExcluded(project, path)) {
            result.skipped.append(path);
            return;
        }
        if (!info.exists() || !info.isReadable()) {
            result.errors.append(QString::fromUtf8("目标不存在或不可读：%1").arg(path));
        } else if (info.isDir()) {
            const QDir directory(path);
            for (const auto &entry : directory.entryInfoList(codeFileFilters(), QDir::Files | QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name))
                visit(entry.absoluteFilePath());
        } else if (info.isFile() && isSupportedFile(path)) {
            result.files.append(path);
        } else {
            result.skipped.append(path);
        }
    };
    for (const auto &path : selected) visit(path);
    result.files.sort();
    return result;
}
