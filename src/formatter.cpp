#include "formatter.h"
#include "files.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
void checkCancelled(const std::atomic_bool *cancel)
{
    if (cancel && cancel->load()) throw QString::fromUtf8("已取消，未写回当前文件");
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw QString::fromUtf8("无法读取 %1：%2").arg(path, file.errorString());
    const QByteArray bytes = file.readAll();
    if (file.error() != QFile::NoError) throw file.errorString();
    return bytes;
}

QString digest(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

QString fileDigest(const QString &path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file))
        throw QString::fromUtf8("无法读取文件指纹：%1").arg(path);
    return QString::fromLatin1(hash.result().toHex());
}

QByteArray run(const QString &tool, const QStringList &args, const QByteArray &input,
               int timeout, const std::atomic_bool *cancel)
{
    checkCancelled(cancel);
    if (!QFileInfo(tool).isAbsolute() || !QFileInfo(tool).isFile())
        throw QString::fromUtf8("请选择有效的 clang-format 可执行文件绝对路径");
#ifdef Q_OS_WIN
    if (QFileInfo(tool).suffix().compare("exe", Qt::CaseInsensitive) != 0)
        throw QString::fromUtf8("请选择 .exe 程序，不支持 shell 脚本");
#endif
    QProcess process;
    process.setProgram(tool);
    process.setArguments(args);
    process.setWorkingDirectory(QFileInfo(tool).absolutePath());
    QElapsedTimer elapsed;
    elapsed.start();
    process.start();
    if (!input.isEmpty()) process.write(input);
    process.closeWriteChannel();
    while (process.state() != QProcess::NotRunning) {
        if ((cancel && cancel->load()) || elapsed.elapsed() >= timeout) {
            process.kill();
            process.waitForFinished(3000);
            checkCancelled(cancel);
            throw QString::fromUtf8("clang-format 执行超时（%1 ms）").arg(timeout);
        }
        process.waitForFinished(25);
    }
    checkCancelled(cancel);
    const QString diagnostic = QString::fromUtf8(process.readAllStandardError()).trimmed();
    if (process.error() == QProcess::FailedToStart)
        throw QString::fromUtf8("无法启动 clang-format：%1").arg(process.errorString());
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        throw QString::fromUtf8("clang-format 失败（%1）：%2").arg(process.exitCode()).arg(diagnostic);
    return process.readAllStandardOutput();
}

QStringList arguments(const Project &project, const QString &file)
{
    if (!QFileInfo(project.config).isAbsolute() || !QFileInfo(project.config).isFile())
        throw QString::fromUtf8("请选择存在的 .clang-format 配置文件");
    return {"--style=file:" + QDir::fromNativeSeparators(project.config),
            "--assume-filename=" + QDir::fromNativeSeparators(file), "--Werror"};
}

QByteArray effectiveConfig(const Project &project, const QString &file, int timeout, const std::atomic_bool *cancel)
{
    auto args = arguments(project, file);
    args.append("--dump-config");
    const auto config = run(project.tool, args, {}, timeout, cancel);
    if (config.trimmed().isEmpty()) throw QString::fromUtf8("clang-format 未返回有效配置");
    return config;
}
}

ToolInfo Formatter::inspectTool(const QString &path, const std::atomic_bool *cancel) const
{
    ToolInfo result;
    try {
        result.version = QString::fromUtf8(run(path, {"--version"}, {}, m_timeoutMs, cancel)).trimmed();
        if (!result.version.contains("clang-format", Qt::CaseInsensitive))
            throw QString::fromUtf8("所选程序未报告 clang-format 版本");
        const auto help = run(path, {"--help"}, {}, m_timeoutMs, cancel);
        if (!help.contains("file:") || !help.contains("--fail-on-incomplete-format"))
            throw QString::fromUtf8("此 clang-format 不支持显式配置或完整格式化检查，请选择支持这些参数的版本");
        result.ok = true;
    } catch (const QString &error) {
        result.error = error;
    }
    return result;
}

QString Formatter::validateConfig(const Project &project, const std::atomic_bool *cancel) const
{
    const auto info = inspectTool(project.tool, cancel);
    if (!info.ok) return info.error;
    try {
        effectiveConfig(project, QDir(project.root).filePath("config-validation.cpp"), m_timeoutMs, cancel);
    } catch (const QString &error) {
        return error;
    }
    return {};
}

FileResult Formatter::process(const Project &project, const QString &file, RunMode mode,
                              const std::atomic_bool *cancel) const
{
    FileResult result;
    result.file = file;
    result.checkedAt = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");
    const QString relative = relativePath(project, file);
    const auto previous = project.records.constFind(relative);
    result.history = previous == project.records.cend() ? RecordState::None : RecordState::Unknown;
    try {
        checkCancelled(cancel);
        if (!isSafeProjectPath(project.root, file) || isExcluded(project, file) || !isSupportedFile(file)) {
            result.state = FormatState::Skipped;
            result.message = QString::fromUtf8("已排除、不支持的文件类型或项目边界外目标");
            return result;
        }
        const auto tool = inspectTool(project.tool, cancel);
        if (!tool.ok) throw tool.error;
        const QByteArray original = readFile(file);
        const QString configHash = fileDigest(project.config), toolHash = fileDigest(project.tool);
        const QByteArray effective = effectiveConfig(project, file, m_timeoutMs, cancel);
        const QString effectiveHash = digest(effective);
        if (previous != project.records.cend()) {
            const auto &record = previous.value();
            const bool valid = record.fileHash == digest(original) && record.configHash == configHash
                && record.effectiveHash == effectiveHash && record.toolHash == toolHash
                && record.toolPath == project.tool && record.version == tool.version && record.root == project.root;
            result.history = valid ? RecordState::Valid : RecordState::Stale;
            result.message = QString::fromUtf8("上次成功：%1").arg(record.time);
        }
        auto args = arguments(project, file);
        args.append("--fail-on-incomplete-format");
        const QByteArray formatted = run(project.tool, args, original, m_timeoutMs, cancel);
        if (!original.isEmpty() && formatted.isEmpty())
            throw QString::fromUtf8("clang-format 返回空输出，原文件未改动");
        // Re-read every input before committing; no success is recorded for a stale snapshot.
        if (configHash != fileDigest(project.config) || toolHash != fileDigest(project.tool)
            || effective != effectiveConfig(project, file, m_timeoutMs, cancel))
            throw QString::fromUtf8("运行期间工具或格式配置发生变化，请重试");
        checkCancelled(cancel);
        if (!isSafeProjectPath(project.root, file) || readFile(file) != original)
            throw QString::fromUtf8("运行期间文件被外部修改，已保留外部修改，请重试");
        const bool changed = formatted != original;
        if (mode == RunMode::Check) {
            result.state = changed ? FormatState::NeedsFormat : FormatState::Compliant;
            return result;
        }
        if (changed) {
#ifdef Q_OS_WIN
            const DWORD attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(file.utf16()));
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY))
                throw QString::fromUtf8("文件为只读，未写入");
#endif
            QSaveFile output(file);
            if (!output.open(QIODevice::WriteOnly) || output.write(formatted) != formatted.size())
                throw QString::fromUtf8("写入失败：%1").arg(output.errorString());
            checkCancelled(cancel);
            if (!isSafeProjectPath(project.root, file) || readFile(file) != original)
                throw QString::fromUtf8("写入前文件被外部修改，已取消保存");
            if (!output.commit()) throw QString::fromUtf8("保存失败：%1").arg(output.errorString());
        }
        FormatRecord record{digest(formatted), configHash, effectiveHash, toolHash,
                            project.tool, tool.version,
                            QDateTime::currentDateTimeUtc().toString(Qt::ISODate), project.root};
        result.record = record;
        result.history = RecordState::Valid;
        result.state = changed ? FormatState::Formatted : FormatState::Compliant;
        result.message = changed ? QString::fromUtf8("已格式化并生成执行记录") : QString::fromUtf8("无需修改，已生成执行记录");
    } catch (const QString &error) {
        result.state = cancel && cancel->load() ? FormatState::Cancelled : FormatState::Error;
        result.history = previous == project.records.cend() ? RecordState::None : RecordState::Unknown;
        result.message = error;
        result.record.reset();
    }
    return result;
}

QString formatStateText(FormatState state)
{
    switch (state) {
    case FormatState::Unchecked: return QString::fromUtf8("未检查");
    case FormatState::Compliant: return QString::fromUtf8("符合格式");
    case FormatState::NeedsFormat: return QString::fromUtf8("需要格式化");
    case FormatState::Formatted: return QString::fromUtf8("已格式化");
    case FormatState::Error: return QString::fromUtf8("失败");
    case FormatState::Skipped: return QString::fromUtf8("已跳过");
    case FormatState::Cancelled: return QString::fromUtf8("已取消");
    }
    return {};
}

QString recordStateText(RecordState state)
{
    switch (state) {
    case RecordState::None: return QString::fromUtf8("无记录");
    case RecordState::Valid: return QString::fromUtf8("记录有效");
    case RecordState::Stale: return QString::fromUtf8("记录已失效");
    case RecordState::Unknown: return QString::fromUtf8("记录待验证");
    }
    return {};
}
