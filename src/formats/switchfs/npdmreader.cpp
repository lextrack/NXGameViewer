#include "switchfs/npdmreader.h"

#include "core/simpletable.h"

#include <QObject>
#include <QtEndian>

int NpdmReader::score(const QString &, QByteArrayView head) const
{
    return head.startsWith("META") ? 100 : 0;
}

std::unique_ptr<Document> NpdmReader::read(const QString &path, QString *error) const
{
    const auto bytes = readWholeFile(path, kMaxFileSize, error);
    return bytes ? readBytes(*bytes, path, error) : nullptr;
}

std::unique_ptr<Document> NpdmReader::readBytes(const QByteArray &data, const QString &, QString *error) const
{
    auto fail = [error](const QString &message) -> std::unique_ptr<Document> {
        if (error)
            *error = message;
        return nullptr;
    };
    if (data.size() > kMaxFileSize)
        return fail(fileTooLargeMessage(kMaxFileSize));
    if (data.size() < 0x80 || !data.startsWith("META"))
        return fail(QObject::tr("Missing or truncated NPDM header."));
    const auto u32 = [&](qsizetype at) { return qFromLittleEndian<quint32>(data.constData() + at); };
    const auto id = [&](qsizetype at) {
        return QStringLiteral("%1").arg(qFromLittleEndian<quint64>(data.constData() + at), 16, 16, QLatin1Char('0')).toUpper();
    };
    const auto field = [&](qsizetype at) { return QString::fromLatin1(data.mid(at, 16).split('\0').first()); };
    const qint64 aci = u32(0x70), aciSize = u32(0x74), acid = u32(0x78), acidSize = u32(0x7c);
    if (aci < 0x80 || aciSize < 0x40 || aci + aciSize > data.size() || acid < 0x80
        || acid + acidSize > data.size() || (aci < acid + acidSize && acid < aci + aciSize)
        || data.mid(aci, 4) != "ACI0")
        return fail(QObject::tr("Invalid NPDM section boundaries or ACI0 header."));
    const auto hasAcid = [&](int offset) {
        return acidSize >= offset + 0x40 && data.mid(acid + offset, 4) == "ACID";
    };
    const int offset = hasAcid(0x300) ? 0x300 : hasAcid(0x200) ? 0x200 : 0;
    if (!offset)
        return fail(QObject::tr("Missing or truncated ACID header."));
    std::vector<SimpleTable::Row> services;
    std::vector<SimpleTable::Row> sections;
    const QStringList names{QObject::tr("File system"), QObject::tr("Services"), QObject::tr("Kernel capabilities")};
    for (bool requested : {true, false}) {
        const qint64 start = requested ? aci : acid;
        const qint64 size = requested ? aciSize : acidSize;
        const int header = requested ? 0 : offset;
        const QString source = requested ? QStringLiteral("ACI0") : QStringLiteral("ACID");
        for (int i = 0; i < 3; ++i) {
            const qint64 entry = start + header + 0x20 + i * 8;
            const qint64 pos = u32(entry), length = u32(entry + 4);
            if (!length)
                continue;
            if (pos < header + 0x40 || pos + length > size)
                return fail(QObject::tr("Invalid %1 section in %2.").arg(names[i], source));
            sections.push_back({source, names[i], start + pos, length});
            if (i != 1)
                continue;
            const qint64 end = start + pos + length;
            for (qint64 p = start + pos; p < end;) {
                const uchar flags = uchar(data[p++]);
                const int n = (flags & 7) + 1;
                if (n > end - p || services.size() >= 8192)
                    return fail(QObject::tr("Invalid NPDM service list."));
                services.push_back({source, QString::fromLatin1(data.constData() + p, n),
                                    flags & 0x80 ? QObject::tr("Provide") : QObject::tr("Use")});
                p += n;
            }
        }
    }
    std::vector<SimpleTable::Row> rows = {
        {QObject::tr("Process"), field(0x20)}, {QObject::tr("Program ID"), id(aci + 0x10)},
        {QObject::tr("Product code"), field(0x30)}, {QObject::tr("Version"), qint64(u32(0x18))},
        {QObject::tr("Architecture"), uchar(data[12]) & 1 ? QStringLiteral("64-bit") : QStringLiteral("32-bit")},
        {QObject::tr("Main thread priority"), int(uchar(data[14]))},
        {QObject::tr("Main thread core"), int(uchar(data[15]))},
        {QObject::tr("Stack bytes"), qint64(u32(0x1c))}, {QObject::tr("System resource bytes"), qint64(u32(0x14))},
        {QObject::tr("Minimum program ID"), id(acid + offset + 0x10)},
        {QObject::tr("Maximum program ID"), id(acid + offset + 0x18)}
    };
    auto doc = std::make_unique<Document>();
    auto info = std::make_shared<SimpleTable>(QStringLiteral("NPDM"),
        std::vector<SimpleColumn>{{QObject::tr("Property")}, {QObject::tr("Value")}}, std::move(rows));
    info->setDescription(QStringLiteral("%1 (%2)").arg(field(0x20), id(aci + 0x10)));
    doc->tables.push_back(info);
    doc->tables.push_back(std::make_shared<SimpleTable>(QObject::tr("Services"),
        std::vector<SimpleColumn>{{QObject::tr("Source")}, {QObject::tr("Name")}, {QObject::tr("Access")}}, std::move(services)));
    doc->tables.push_back(std::make_shared<SimpleTable>(QObject::tr("Sections"),
        std::vector<SimpleColumn>{{QObject::tr("Source")}, {QObject::tr("Section")}, {QObject::tr("Offset"), true},
                                  {QObject::tr("Bytes")}}, std::move(sections)));
    return doc;
}
