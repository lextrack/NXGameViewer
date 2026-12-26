#pragma once

#include "core/format.h"

class McpkReader : public FormatReader
{
public:
    static constexpr qint64 kMaxFileSize = qint64{1024} * 1024 * 1024;

    QString name() const override { return QStringLiteral("Switch mesh codec package (MCPK)"); }
    int score(const QString &fileName, QByteArrayView head) const override;
    std::unique_ptr<Document> read(const QString &path, QString *error) const override;
    bool readsBytes() const override { return true; }
    std::unique_ptr<Document> readBytes(const QByteArray &data, const QString &fileName, QString *error) const override;
    static void addPreview(Document &doc, const QString &path);
};
