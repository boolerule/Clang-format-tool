#pragma once

#include "project.h"
#include <atomic>
#include <optional>

enum class RunMode { Check, Format };
enum class FormatState { Unchecked, Compliant, NeedsFormat, Formatted, Error, Skipped, Cancelled };
enum class RecordState { None, Valid, Stale, Unknown };

struct ToolInfo {
    bool ok = false;
    QString version, error;
};

struct FileResult {
    QString file, message, checkedAt;
    FormatState state = FormatState::Error;
    RecordState history = RecordState::None;
    std::optional<FormatRecord> record;
};

class Formatter {
public:
    explicit Formatter(int timeoutMs = 30000) : m_timeoutMs(timeoutMs) {}
    ToolInfo inspectTool(const QString &path, const std::atomic_bool *cancel = nullptr) const;
    QString validateConfig(const Project &project, const std::atomic_bool *cancel = nullptr) const;
    FileResult process(const Project &project, const QString &file, RunMode mode,
                       const std::atomic_bool *cancel = nullptr) const;
private:
    int m_timeoutMs;
};

QString formatStateText(FormatState state);
QString recordStateText(RecordState state);
