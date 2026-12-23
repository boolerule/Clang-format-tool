#pragma once

#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <QVector>

struct FormatRecord {
    QString fileHash, configHash, effectiveHash, toolHash, toolPath, version, time, root;
    QJsonObject toJson() const;
    static FormatRecord fromJson(const QJsonObject &json);
};

struct Project {
    QString id, name, root, tool, config;
    QStringList excluded;
    QMap<QString, FormatRecord> records;
};

class ProjectStore {
public:
    explicit ProjectStore(QString directory);
    QVector<Project> load(QStringList *errors = nullptr) const;
    bool save(const Project &project, QString *error = nullptr) const;
    bool exportConfig(const Project &project, const QString &path, QString *error = nullptr) const;
    bool importConfig(const QString &path, Project &imported, QString *error = nullptr) const;
    bool remove(const QString &id, QString *error = nullptr) const;
    QString directory() const;
private:
    QString m_directory;
};
