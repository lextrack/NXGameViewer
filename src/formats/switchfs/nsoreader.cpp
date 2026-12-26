#include "switchfs/nsoreader.h"

#include "core/simpletable.h"
#include "core/storedreader.h"
#include "switchfs/zbic.h"
#include "unity/lz4block.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QLocale>
#include <QObject>

#include <array>

namespace {

constexpr qsizetype kHeaderSize = 0x100;

class NsoFilesTable : public SimpleTable
{
public:
    NsoFilesTable(std::vector<Row> rows, std::shared_ptr<const Archive> archive)
        : SimpleTable(QObject::tr("Files"),
                      {{QObject::tr("name")}, {QObject::tr("size")}, {QObject::tr("type")}}, std::move(rows)),
          m_archive(std::move(archive))
    {
    }

    std::shared_ptr<const Archive> archive() const override { return m_archive; }

private:
    std::shared_ptr<const Archive> m_archive;
};

struct NsoSegment
{
    QString name;
    quint32 fileOffset = 0;
    quint32 memoryOffset = 0;
    quint32 size = 0;
    quint32 fileSize = 0;
    bool compressed = false;
    bool zbic = false;
    QByteArray data;
    QString problem;
};

quint32 u32(QByteArrayView data, qsizetype at)
{
    return quint32(uchar(data[at])) | quint32(uchar(data[at + 1])) << 8 | quint32(uchar(data[at + 2])) << 16
         | quint32(uchar(data[at + 3])) << 24;
}

std::optional<QByteArray> decodeSegment(const QByteArray &file, const NsoSegment &segment, QString *error)
{
    if (segment.size == 0)
        return QByteArray();
    if (quint64(segment.fileOffset) > quint64(file.size())) {
        if (error)
            *error = QObject::tr("The segment is outside the file.");
        return std::nullopt;
    }
    const quint64 available = quint64(file.size()) - segment.fileOffset;
    if ((segment.compressed ? quint64(segment.fileSize) : quint64(segment.size)) > available) {
        if (error)
            *error = QObject::tr("The segment is outside the file.");
        return std::nullopt;
    }
    if (!segment.compressed)
        return file.mid(qint64(segment.fileOffset), qsizetype(segment.size));
    if (segment.fileSize == 0) {
        if (error)
            *error = QObject::tr("The compressed segment is empty.");
        return std::nullopt;
    }
    const QByteArrayView packed = QByteArrayView(file).sliced(qsizetype(segment.fileOffset), qsizetype(segment.fileSize));
    std::optional<QByteArray> result = segment.zbic
                                           ? zbicDecompress(packed, qsizetype(segment.size), error)
                                           : lz4BlockDecompress(packed, qsizetype(segment.size));
    if (!result && !segment.zbic && error)
        *error = QObject::tr("The LZ4 data is damaged.");
    return result;
}

}

int NsoReader::score(const QString &, QByteArrayView head) const
{
    return head.startsWith("NSO0") ? 100 : 0;
}

std::unique_ptr<Document> NsoReader::read(const QString &path, QString *error) const
{
    const std::optional<QByteArray> bytes = readWholeFile(path, kMaxFileSize, error);
    if (!bytes)
        return nullptr;
    return readBytes(*bytes, QFileInfo(path).fileName(), error);
}

std::unique_ptr<Document> NsoReader::readBytes(const QByteArray &data, const QString &, QString *error) const
{
    auto fail = [error](const QString &message) -> std::unique_ptr<Document> {
        if (error)
            *error = message;
        return nullptr;
    };
    if (data.size() > kMaxFileSize)
        return fail(fileTooLargeMessage(kMaxFileSize));
    if (data.size() < kHeaderSize || !QByteArrayView(data).startsWith("NSO0"))
        return fail(QObject::tr("Not a Switch executable (no \"NSO0\" header)."));
    const QByteArrayView view(data);
    const quint32 version = u32(view, 0x04);
    const quint32 flags = u32(view, 0x0C);
    const quint32 moduleNameOffset = u32(view, 0x1C);
    const quint32 moduleNameSize = u32(view, 0x2C);
    const quint32 bssSize = u32(view, 0x3C);
    QString moduleName;
    if (moduleNameSize > 0 && moduleNameSize <= 4096 && moduleNameOffset >= kHeaderSize
        && moduleNameOffset <= quint32(data.size())
        && moduleNameSize <= quint32(data.size()) - moduleNameOffset) {
        const QByteArray raw = data.mid(qsizetype(moduleNameOffset), qsizetype(moduleNameSize));
        const qsizetype nul = raw.indexOf('\0');
        moduleName = QString::fromUtf8(nul >= 0 ? raw.left(nul) : raw);
    }
    const QByteArray moduleId = data.mid(0x40, 0x20);
    const bool zbic = (flags & 0x80) != 0;

    std::array<NsoSegment, 3> segments;
    const char *const names[3] = {"text", "rodata", "data"};
    const qsizetype offsetOffsets[3] = {0x10, 0x20, 0x30};
    const qsizetype fileSizeOffsets[3] = {0x60, 0x64, 0x68};
    const qsizetype hashOffsets[3] = {0xA0, 0xC0, 0xE0};
    QStringList problems;
    quint64 decodedSize = 0;
    for (int i = 0; i < 3; ++i) {
        NsoSegment &segment = segments[size_t(i)];
        segment.name = QString::fromLatin1(names[i]);
        segment.fileOffset = u32(view, offsetOffsets[i]);
        segment.memoryOffset = u32(view, offsetOffsets[i] + 4);
        segment.size = u32(view, offsetOffsets[i] + 8);
        segment.fileSize = u32(view, fileSizeOffsets[i]);
        segment.compressed = (flags & (1u << i)) != 0;
        segment.zbic = zbic;
        if (!segment.compressed)
            segment.fileSize = segment.size;
        if (!segment.size)
            continue;
        decodedSize += segment.size;
        if (decodedSize > kMaxFileSize)
            return fail(QObject::tr("The NSO segments exceed the 512 MiB decompression limit."));
        if (segment.fileOffset < kHeaderSize)
            return fail(QObject::tr("%1 overlaps the NSO header.").arg(segment.name));
        for (int j = 0; j < i; ++j) {
            const auto &other = segments[size_t(j)];
            if (other.size && segment.fileOffset < quint64(other.fileOffset) + other.fileSize
                && other.fileOffset < quint64(segment.fileOffset) + segment.fileSize)
                return fail(QObject::tr("The NSO segments overlap."));
        }
    }
    for (int i = 0; i < 3; ++i) {
        auto &segment = segments[size_t(i)];
        if (!segment.size)
            continue;
        const auto decoded = decodeSegment(data, segment, &segment.problem);
        if (decoded) {
            segment.data = *decoded;
            if ((flags & (1u << (3 + i))) != 0
                && QCryptographicHash::hash(segment.data, QCryptographicHash::Sha256) != data.mid(hashOffsets[i], 0x20))
                segment.problem = QObject::tr("The SHA-256 hash does not match.");
        }
        if (!segment.problem.isEmpty())
            problems << QStringLiteral("%1: %2").arg(segment.name, segment.problem);
    }

    const QLocale locale;
    const QString compression = !(flags & 7) ? QObject::tr("none")
                                             : zbic ? QStringLiteral("ZBIC") : QStringLiteral("LZ4");
    std::vector<SimpleTable::Row> rows = {
        {QObject::tr("module"), moduleName.isEmpty() ? QObject::tr("(unnamed)") : moduleName},
        {QObject::tr("module ID"), QString::fromLatin1(moduleId.toHex())},
        {QObject::tr("version"), int(version)},
        {QObject::tr("flags"), QStringLiteral("0x%1").arg(flags, 2, 16, QLatin1Char('0'))},
        {QObject::tr("compression"), compression},
        {QObject::tr("BSS size"), locale.formattedDataSize(bssSize)},
    };
    for (int i = 0; i < 3; ++i) {
        const NsoSegment &segment = segments[size_t(i)];
        rows.push_back({QObject::tr("%1 size").arg(segment.name), locale.formattedDataSize(segment.size)});
        if (segment.compressed)
            rows.push_back({QObject::tr("%1 stored size").arg(segment.name), locale.formattedDataSize(segment.fileSize)});
        if (!segment.problem.isEmpty())
            rows.push_back({QObject::tr("%1 problem").arg(segment.name), segment.problem});
    }
    auto headerTable = std::make_shared<SimpleTable>(
        QObject::tr("NSO"), std::vector<SimpleColumn>{{QObject::tr("property")}, {QObject::tr("value")}}, rows);
    headerTable->setDescription(problems.isEmpty()
                                    ? QObject::tr("%1, %2, %3")
                                          .arg(moduleName.isEmpty() ? QObject::tr("Switch executable") : moduleName,
                                               compression, locale.formattedDataSize(data.size()))
                                    : problems.join(QStringLiteral("; ")));

    std::vector<SimpleTable::Row> segmentRows;
    for (const NsoSegment &segment : segments) {
        const QString state = !segment.problem.isEmpty()
                                  ? segment.problem
                                  : segment.compressed ? (segment.zbic ? QStringLiteral("ZBIC") : QStringLiteral("LZ4"))
                                                       : QObject::tr("stored");
        segmentRows.push_back({segment.name,
                               QStringLiteral("0x%1").arg(segment.fileOffset, 8, 16, QLatin1Char('0')),
                               qint64(segment.fileSize),
                               QStringLiteral("0x%1").arg(segment.memoryOffset, 8, 16, QLatin1Char('0')),
                               qint64(segment.size), state});
    }
    auto segmentTable = std::make_shared<SimpleTable>(
        QObject::tr("Segments"),
        std::vector<SimpleColumn>{{QObject::tr("segment")},
                                  {QObject::tr("file offset")},
                                  {QObject::tr("file size")},
                                  {QObject::tr("memory offset")},
                                  {QObject::tr("size")},
                                  {QObject::tr("compression")}},
        std::move(segmentRows));
    segmentTable->setDescription(QObject::tr("%1 segment(s), %2").arg(3).arg(compression));

    auto archive = std::make_shared<Archive>();
    std::vector<SimpleTable::Row> fileRows;
    std::vector<QByteArray> files;
    for (NsoSegment &segment : segments) {
        if (segment.data.isEmpty() || !segment.problem.isEmpty())
            continue;
        const QString entryName = segment.name + QStringLiteral(".bin");
        archive->entries.push_back({entryName, 0, segment.data.size(), segment.data.left(64)});
        fileRows.push_back({entryName, qint64(segment.data.size()), QObject::tr("segment")});
        files.push_back(std::move(segment.data));
    }
    archive->loader = [files = std::move(files)](size_t index) { return files.at(index); };
    auto filesTable = std::make_shared<NsoFilesTable>(std::move(fileRows), archive);

    auto doc = std::make_unique<Document>();
    doc->tables.push_back(headerTable);
    doc->tables.push_back(segmentTable);
    if (!archive->entries.empty())
        doc->tables.push_back(filesTable);
    return doc;
}
