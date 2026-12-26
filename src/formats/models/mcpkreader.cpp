#include "models/mcpkreader.h"

#include "archives/decompress.h"
#include "archives/zstddictionaries.h"
#include "core/simpletable.h"
#include "models/bfresreader.h"

#include <QFileInfo>
#include <QObject>
#include <QtEndian>

namespace {

class CompanionModel : public SimpleTable
{
public:
    CompanionModel(const QString &file, std::shared_ptr<const Table> model)
        : SimpleTable(QObject::tr("Preview from %1 (%2)").arg(file, model->name()), {{QObject::tr("Model")}}, {{model->name()}}),
          m_model(std::move(model))
    {
        setDescription(QObject::tr("Preview from %1. The MCPK mesh has not been decoded.").arg(file));
    }

    bool hasImage() const override { return m_model->hasImage(); }
    std::shared_ptr<const Image> image() const override { return m_model->image(); }
    bool hasModel() const override { return true; }
    std::shared_ptr<const Model3D> model() const override { return m_model->model(); }

private:
    std::shared_ptr<const Table> m_model;
};

}

int McpkReader::score(const QString &, QByteArrayView head) const
{
    return head.startsWith("MCPK") ? 110 : 0;
}

std::unique_ptr<Document> McpkReader::read(const QString &path, QString *error) const
{
    const auto bytes = readWholeFile(path, kMaxFileSize, error);
    return bytes ? readBytes(*bytes, path, error) : nullptr;
}

std::unique_ptr<Document> McpkReader::readBytes(const QByteArray &data, const QString &, QString *error) const
{
    if (data.size() > kMaxFileSize || data.size() < 0x1c || !data.startsWith("MCPK")) {
        if (error)
            *error = QObject::tr("Invalid MCPK package.");
        return nullptr;
    }
    const auto u32 = [&](int at) { return qFromLittleEndian<quint32>(data.constData() + at); };
    const quint32 version = u32(4);
    const QString label = QStringLiteral("%1.%2.%3").arg(version >> 16).arg((version >> 8) & 255).arg(version & 255);
    std::vector<SimpleTable::Row> rows = {
        {QObject::tr("Version"), label}, {QObject::tr("Package bytes"), qint64(data.size())}
    };
    if (version == 0x10000) {
        if (0x1cULL + u32(12) + u32(20) != quint64(data.size()) || data.mid(0x1c, 4) != "FMSH" || u32(12) < 8) {
            if (error)
                *error = QObject::tr("The MCPK section sizes or FMSH header are invalid.");
            return nullptr;
        }
        rows.push_back({QObject::tr("FMSH version"), u32(0x20)});
        rows.push_back({QObject::tr("First block bytes"), u32(12)});
        rows.push_back({QObject::tr("Second block bytes"), u32(20)});
    }
    auto table = std::make_shared<SimpleTable>(QStringLiteral("MCPK"),
        std::vector<SimpleColumn>{{QObject::tr("Property")}, {QObject::tr("Value")}}, std::move(rows));
    table->setDescription(QObject::tr("MCPK %1. Direct mesh decoding is unavailable.").arg(label));
    auto doc = std::make_unique<Document>();
    doc->tables.push_back(table);
    return doc;
}

void McpkReader::addPreview(Document &doc, const QString &path)
{
    if (!path.endsWith(QLatin1String(".bfres.mc"), Qt::CaseInsensitive))
        return;
    const QFileInfo file(path.chopped(2) + QStringLiteral("zs"));
    if (!file.isFile() || file.isSymLink())
        return;
    const auto packed = readWholeFile(file.absoluteFilePath(), BfresReader::kMaxFileSize, nullptr);
    if (!packed || detectCompression(*packed) != Compression::Zstd)
        return;
    loadZstdDictionariesNear(file.absoluteFilePath());
    const auto bytes = decompress(*packed, nullptr);
    if (!bytes || !BfresReader::isBfres(*bytes))
        return;
    const auto other = BfresReader().readDiskBytes(*bytes, file.absoluteFilePath(), nullptr);
    if (!other)
        return;
    for (const auto &table : other->tables) {
        if (table->hasModel())
            doc.tables.push_back(std::make_shared<CompanionModel>(file.fileName(), table));
    }
}
