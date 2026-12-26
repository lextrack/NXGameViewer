#include "models/matbreader.h"

#include "archives/decompress.h"
#include "core/bytes.h"
#include "core/simpletable.h"
#include "core/storedreader.h"

#include <QDir>
#include <QFileInfo>

namespace {

constexpr qsizetype maxSize = 16 << 20;

bool supported(quint32 version)
{
    return version == 0x10001 || version == 0x10002;
}

std::vector<MatbMaterial> parse(QByteArrayView data)
{
    if (data.size() > maxSize)
        return {};
    ByteCursor cursor(data);
    auto field = [&](int length) {
        auto bytes = cursor.take(length);
        const auto end = bytes.indexOf('\0');
        return QString::fromUtf8(end < 0 ? bytes : bytes.first(end));
    };
    std::vector<MatbMaterial> materials;
    try {
        const auto version = cursor.read<quint32>();
        const auto count = cursor.read<quint32>();
        if (!supported(version) || count > 16384)
            return {};
        for (quint32 i = 0; i < count; ++i) {
            MatbMaterial m;
            m.name = field(32);
            m.group = field(16);
            m.shader = field(32);
            const auto parameters = cursor.read<quint32>();
            const auto textures = cursor.read<quint32>();
            const auto settings = cursor.read<quint32>();
            const auto extra = version == 0x10002 ? cursor.read<quint32>() : 0;
            if (m.name.isEmpty() || std::max({parameters, textures, settings, extra}) > 4096)
                return {};
            for (quint32 j = 0; j < parameters; ++j) {
                const QString key = field(32);
                const auto n = cursor.read<quint32>();
                if (n < 1 || n > 4)
                    return {};
                auto &values = m.parameters.emplace_back(key, std::vector<float>{}).second;
                for (quint32 k = 0; k < n; ++k)
                    values.push_back(cursor.readFloat());
            }
            for (quint32 j = 0; j < textures; ++j) {
                MatbTexture t{cursor.read<quint32>(), field(40), {}};
                cursor.take(8);
                t.archive = field(76);
                m.textures.push_back(std::move(t));
            }
            for (quint32 j = 0; j < settings + extra; ++j)
                m.settings.push_back({field(j < settings ? 16 : 32), cursor.read<quint32>()});
            materials.push_back(std::move(m));
        }
    } catch (const ParseFailure &) {
        return {};
    }
    if (cursor.pos() != cursor.size())
        return {};
    return materials;
}

}

int MatbReader::score(const QString &fileName, QByteArrayView head) const
{
    return fileName.endsWith(".matb", Qt::CaseInsensitive) && head.size() >= 8 && supported(le32(head, 0)) ? 95 : 0;
}

std::vector<MatbMaterial> MatbReader::companions(const QString &path)
{
    const QFileInfo info(path);
    QString stem = decompressedName(info.fileName());
    if (!stem.endsWith(".bfres", Qt::CaseInsensitive))
        return {};
    stem.chop(6);
    for (const auto &suffix : {".matb", ".matb.zst"}) {
        const QString file = info.dir().filePath(stem + suffix);
        if (auto bytes = readWholeFile(file, maxSize, nullptr))
            if (auto unpacked = unwrapCompression(*bytes, file, nullptr))
                return parse(unpacked->bytes);
    }
    return {};
}

std::unique_ptr<Document> MatbReader::read(const QString &path, QString *error) const
{
    auto data = readWholeFile(path, maxSize, error);
    return data ? readBytes(*data, path, error) : nullptr;
}

std::unique_ptr<Document> MatbReader::readBytes(const QByteArray &data, const QString &, QString *error) const
{
    const auto materials = parse(data);
    if (materials.empty()) {
        if (error)
            *error = QObject::tr("Invalid or unsupported MATB material bank.");
        return nullptr;
    }
    std::vector<SimpleTable::Row> rows, textures, parameters;
    for (const auto &m : materials) {
        rows.push_back({m.name, m.group, m.shader, int(m.textures.size()), int(m.parameters.size())});
        for (const auto &t : m.textures)
            textures.push_back({m.name, t.slot, t.name, t.archive});
        for (const auto &[key, values] : m.parameters) {
            QStringList components;
            for (float value : values)
                components << QString::number(value, 'g', 8);
            parameters.push_back({m.name, key, components.join(", ")});
        }
        for (const auto &[key, value] : m.settings)
            parameters.push_back({m.name, key, value});
    }
    auto doc = std::make_unique<Document>();
    auto table = [&](QString name, std::vector<SimpleColumn> columns, std::vector<SimpleTable::Row> &items) {
        if (!items.empty())
            doc->tables.push_back(std::make_shared<SimpleTable>(name, std::move(columns), std::move(items)));
    };
    table(QObject::tr("Materials"), {{"material"}, {"group"}, {"shader"}, {"textures"}, {"parameters"}}, rows);
    table(QObject::tr("Textures"), {{"material"}, {"slot", true}, {"texture"}, {"archive"}}, textures);
    table(QObject::tr("Parameters"), {{"material"}, {"name"}, {"value"}}, parameters);
    return doc;
}
