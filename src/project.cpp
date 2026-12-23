#include "project.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>

static bool fail(QString *error, const QString &message)
{
    if (error) *error = message;
    return false;
}

static bool validId(const QString &id)
{
    return QRegularExpression("^[A-Za-z0-9_-]{1,80}$").match(id).hasMatch();
}

static bool validRelativePath(const QString &path)
{
    const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
    return !path.isEmpty() && !QDir::isAbsolutePath(clean) && clean != ".." && !clean.startsWith("../");
}

static bool validProjectJson(const QJsonObject &json)
{
    if (json["schema"].toDouble(-1) != 1 || !validId(json["id"].toString())
        || json["name"].toString().trimmed().isEmpty() || !QDir::isAbsolutePath(json["root"].toString())
        || !json["tool"].isString() || !json["config"].isString()
        || !json["excluded"].isArray() || !json["records"].isObject()) return false;
    for (const auto value : json["excluded"].toArray())
        if (!value.isString() || !validRelativePath(value.toString())) return false;
    const auto records = json["records"].toObject();
    for (auto it = records.begin(); it != records.end(); ++it) {
        if (!validRelativePath(it.key()) || it.key() == "." || !it.value().isObject()) return false;
        const auto record = it.value().toObject();
        for (const char *key : {"fileHash", "configHash", "effectiveHash", "toolHash", "toolPath", "version", "time", "root"})
            if (!record[key].isString() || record[key].toString().isEmpty()) return false;
    }
    return true;
}

QJsonObject FormatRecord::toJson() const
{
    return {{"fileHash", fileHash}, {"configHash", configHash},
            {"effectiveHash", effectiveHash}, {"toolHash", toolHash},
            {"toolPath", toolPath}, {"version", version}, {"time", time}, {"root", root}};
}

FormatRecord FormatRecord::fromJson(const QJsonObject &json)
{
    return {json["fileHash"].toString(), json["configHash"].toString(),
            json["effectiveHash"].toString(), json["toolHash"].toString(),
            json["toolPath"].toString(), json["version"].toString(),
            json["time"].toString(), json["root"].toString()};
}

ProjectStore::ProjectStore(QString directory) : m_directory(std::move(directory)) {}
QString ProjectStore::directory() const { return m_directory; }

static QJsonObject projectJson(const Project &project, bool includeRecords)
{
    QJsonObject records;
    if (includeRecords)
        for (auto it = project.records.cbegin(); it != project.records.cend(); ++it)
            records.insert(it.key(), it.value().toJson());
    return {{"schema", 1}, {"id", project.id}, {"name", project.name},
            {"root", project.root}, {"tool", project.tool}, {"config", project.config},
            {"excluded", QJsonArray::fromStringList(project.excluded)}, {"records", records}};
}

static Project projectFromJson(const QJsonObject &json, bool includeRecords)
{
    Project project;
    project.id = json["id"].toString(); project.name = json["name"].toString();
    project.root = json["root"].toString(); project.tool = json["tool"].toString();
    project.config = json["config"].toString();
    for (const auto value : json["excluded"].toArray()) project.excluded.append(value.toString());
    if (includeRecords) {
        const auto records = json["records"].toObject();
        for (auto it = records.begin(); it != records.end(); ++it)
            project.records.insert(it.key(), FormatRecord::fromJson(it.value().toObject()));
    }
    return project;
}

static bool writeProjectJson(const QString &path, const QJsonObject &json, QString *error)
{
    QSaveFile file(path);
    const auto bytes = QJsonDocument(json).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return fail(error, file.errorString());
    return true;
}

QVector<Project> ProjectStore::load(QStringList *errors) const
{
    QVector<Project> projects;
    for (const QString &name : QDir(m_directory).entryList({"*.json"}, QDir::Files, QDir::Name)) {
        QFile file(QDir(m_directory).filePath(name));
        QJsonParseError parseError;
        const bool readable = file.open(QIODevice::ReadOnly);
        const auto doc = QJsonDocument::fromJson(readable ? file.readAll() : QByteArray(), &parseError);
        const auto json = doc.object();
        if (!readable || parseError.error != QJsonParseError::NoError || !doc.isObject()
            || !validProjectJson(json) || json["id"].toString() + ".json" != name) {
            if (errors) errors->append(QString::fromUtf8("无法加载项目，文件未改动：%1").arg(file.fileName()));
            continue;
        }
        projects.append(projectFromJson(json, true));
    }
    return projects;
}

bool ProjectStore::save(const Project &project, QString *error) const
{
    if (!validId(project.id) || project.name.trimmed().isEmpty() || !QDir::isAbsolutePath(project.root))
        return fail(error, QString::fromUtf8("项目名称、ID 或根目录无效"));
    if (!QDir().mkpath(m_directory)) return fail(error, QString::fromUtf8("无法创建项目数据目录"));
    const auto json = projectJson(project, true);
    if (!validProjectJson(json)) return fail(error, QString::fromUtf8("项目字段或执行记录无效，未保存"));
    const QString path = QDir(m_directory).filePath(project.id + ".json");
    QFile existing(path);
    if (existing.exists()) {
        if (!existing.open(QIODevice::ReadOnly)) return fail(error, existing.errorString());
        const auto previous = QJsonDocument::fromJson(existing.readAll()).object();
        if (!validProjectJson(previous) || previous["id"].toString() != project.id)
            return fail(error, QString::fromUtf8("现有项目文件已损坏，已保留原文件，拒绝覆盖"));
        existing.close();
    }
    return writeProjectJson(path, json, error);
}

bool ProjectStore::exportConfig(const Project &project, const QString &path, QString *error) const
{
    const auto json = projectJson(project, false);
    if (!validProjectJson(json)) return fail(error, QString::fromUtf8("项目配置无效，未导出"));
    const QString targetDirectory = QFileInfo(path).absoluteDir().canonicalPath();
    const QString dataDirectory = QDir(m_directory).canonicalPath();
#ifdef Q_OS_WIN
    const bool internalDirectory = targetDirectory.compare(dataDirectory, Qt::CaseInsensitive) == 0;
#else
    const bool internalDirectory = targetDirectory == dataDirectory;
#endif
    if (!targetDirectory.isEmpty() && internalDirectory)
        return fail(error, QString::fromUtf8("请选择应用内部项目数据目录以外的位置保存配置"));
    return writeProjectJson(path, json, error);
}

bool ProjectStore::importConfig(const QString &path, Project &imported, QString *error) const
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return fail(error, file.errorString());
    QJsonParseError parseError;
    const auto doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject() || !validProjectJson(doc.object()))
        return fail(error, QString::fromUtf8("项目配置 JSON 损坏、字段无效或版本不受支持，未导入"));
    Project project = projectFromJson(doc.object(), false);
    project.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!save(project, error)) return false;
    imported = project;
    return true;
}

bool ProjectStore::remove(const QString &id, QString *error) const
{
    if (!validId(id)) return fail(error, QString::fromUtf8("项目 ID 无效"));
    QFile file(QDir(m_directory).filePath(id + ".json"));
    if (!file.exists()) return true;
    return file.remove() || fail(error, file.errorString());
}
