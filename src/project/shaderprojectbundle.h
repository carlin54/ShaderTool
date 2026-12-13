#ifndef SHADERPROJECTBUNDLE_H
#define SHADERPROJECTBUNDLE_H

#include <QPair>
#include <QString>
#include <QVector>
#include <QStringList>
#include <QByteArray>
#include <QJsonObject>

class ShaderProjectBundle
{
public:
    struct ExtractResult {
        bool ok = false;
        QString tempDir;
        QJsonObject projectJson;
        QString errorMessage;
    };

    static ExtractResult extractToTemp(const QString &stprojPath);
    // assets: (absolute source path, entry name inside the zip, e.g. "assets/bunny.obj").
    static bool createBundle(const QString &outputPath, const QString &projectJsonPath,
                             const QVector<QPair<QString, QString>> &assets, QString *errorOut = nullptr);
    static void cleanupTempDir(const QString &tempDir);

    static bool isBundle(const QString &path);
};

#endif
