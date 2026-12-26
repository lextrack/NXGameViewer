#pragma once

#include "core/format.h"

struct MatbTexture
{
    quint32 slot;
    QString name;
    QString archive;
};

struct MatbMaterial
{
    QString name, group, shader;
    std::vector<MatbTexture> textures;
    std::vector<std::pair<QString, std::vector<float>>> parameters;
    std::vector<std::pair<QString, quint32>> settings;
};

class MatbReader : public FormatReader
{
public:
    QString name() const override { return QStringLiteral("Material bank (MATB)"); }
    int score(const QString &fileName, QByteArrayView head) const override;
    std::unique_ptr<Document> read(const QString &path, QString *error) const override;
    bool readsBytes() const override { return true; }
    std::unique_ptr<Document> readBytes(const QByteArray &data, const QString &, QString *error) const override;

    static std::vector<MatbMaterial> companions(const QString &path);
};
