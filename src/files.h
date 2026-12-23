#pragma once

#include "project.h"
#include <atomic>

struct FileCollection {
    QStringList files;
    QStringList skipped;
    QStringList errors;
};

QStringList codeFileFilters();
bool isSupportedFile(const QString &path);
bool isSafeProjectPath(const QString &root, const QString &path);
bool isExcluded(const Project &project, const QString &path);
QString relativePath(const Project &project, const QString &path);
FileCollection collectFiles(const Project &project, const QStringList &selected,
                            const std::atomic_bool *cancel = nullptr);
