#include "data/falcomtblreader.h"
#include "data/hexreader.h"
#include "data/jsonreader.h"
#include "core/registry.h"
#include "core/simpletable.h"
#include "sample_tbl.h"
#include "sample_switchmeta.h"
#include "switchfs/nsoreader.h"
#include "switchfs/npdmreader.h"
#include "models/mcpkreader.h"

#include <QCryptographicHash>

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

namespace {

class ThrowingReader : public FormatReader
{
public:
    QString name() const override { return QStringLiteral("Throws"); }
    int score(const QString &, QByteArrayView) const override { return 1; }
    std::unique_ptr<Document> read(const QString &, QString *) const override { throw std::bad_alloc(); }
};

}

class TestFormats : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    QString write(const QString &name, const QByteArray &bytes)
    {
        const QString path = m_dir.filePath(name);
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size())
            qFatal("cannot write test file");
        return path;
    }

    QString openWith(const QString &path, std::unique_ptr<Document> &doc)
    {
        FormatRegistry registry;
        const FormatReader *used = nullptr;
        QString error;
        doc = registry.open(path, &used, &error);
        return used ? used->name() : QString();
    }

private slots:
    void detectsTblByContentNotName()
    {
        std::unique_ptr<Document> doc;
        QCOMPARE(openWith(write("whatever.bin", sample::makeSample()), doc), QString("Falcom TBL"));
        QCOMPARE(doc->tables.size(), size_t(2));
        QCOMPARE(doc->tables[0]->name(), QString("ItemData"));
        QCOMPARE(doc->tables[0]->text(1, 0, DisplayMode::Auto), QString("Shield"));
    }

    void readsJson()
    {
        std::unique_ptr<Document> doc;
        const QString path = write("data.json", R"({"a": 1, "b": {"c": "x"}, "d": [true, null]})");
        QCOMPARE(openWith(path, doc), QString("JSON"));

        const Table &t = *doc->tables.at(0);
        QCOMPARE(t.rowCount(), 7);
        QCOMPARE(t.text(3, 0, DisplayMode::Auto), QString("b.c"));
        QCOMPARE(t.text(3, 2, DisplayMode::Auto), QString("x"));
        QCOMPARE(t.text(5, 0, DisplayMode::Auto), QString("d[0]"));
        QCOMPARE(t.text(5, 2, DisplayMode::Auto), QString("true"));
    }

    void brokenJsonFallsBackToText()
    {
        std::unique_ptr<Document> doc;
        QCOMPARE(openWith(write("broken.json", "{ not json"), doc), QString("Text"));
    }

    void unknownFileOpensAsHex()
    {
        std::unique_ptr<Document> doc;
        QCOMPARE(openWith(write("model.xyz", QByteArray("ABC\x01", 4)), doc), QString("Hex"));
        const Table &t = *doc->tables.at(0);
        QCOMPARE(t.rowCount(), 1);
        QCOMPARE(t.text(0, 0, DisplayMode::Auto), QString("41 42 43 01"));
        QCOMPARE(t.text(0, 1, DisplayMode::Auto), QString("ABC."));
        QCOMPARE(t.rowLabel(0), QString("0x00000000"));
    }

    void hexSplitsRowsOf16()
    {
        HexReader reader;
        QString error;
        const auto doc = reader.read(write("big.bin", QByteArray(40, 'z')), &error);
        QVERIFY(doc);
        QCOMPARE(doc->tables.at(0)->rowCount(), 3);
        QCOMPARE(doc->tables.at(0)->rowLabel(2), QString("0x00000020"));
    }

    void readerExceptionsBecomeErrors()
    {
        QString error;
        QVERIFY(!FormatRegistry::readWith(ThrowingReader(), write("x.bin", "x"), &error));
        QVERIFY2(error.contains("memory"), qPrintable(error));
    }

    void negativeNumbersInHexKeepTheirSign()
    {
        const SimpleTable table(QStringLiteral("t"), {{QStringLiteral("value")}},
                                {{-1}, {qint64(-255)}, {255}, {quint32(0xFFFFFFFF)}});
        QCOMPARE(table.text(0, 0, DisplayMode::Hex), QString("-0x1"));
        QCOMPARE(table.text(1, 0, DisplayMode::Hex), QString("-0xFF"));
        QCOMPARE(table.text(2, 0, DisplayMode::Hex), QString("0xFF"));
        QCOMPARE(table.text(3, 0, DisplayMode::Hex), QString("0xFFFFFFFF"));
        QCOMPARE(table.text(0, 0, DisplayMode::Auto), QString("-1"));
    }

    void anyFileCanBeForcedToHex()
    {
        HexReader reader;
        QString error;
        QVERIFY(reader.read(write("table.tbl", sample::makeSample()), &error));
    }

    void compressedNsoSegments()
    {
        QString error;
        auto bytes = samplemeta::nso();
        const auto doc = NsoReader().readBytes(bytes, {}, &error);
        QVERIFY2(doc && doc->archive(), qPrintable(error));
        QCOMPARE(doc->archive()->entries.size(), size_t(1));
        QCOMPARE(doc->archive()->entryData(0), QByteArray(256, 'A'));
        QCOMPARE(doc->archive()->entryReader(0)(4, 8), QByteArray(8, 'A'));
        bytes.chop(1);
        samplemeta::put(bytes, 0x60, quint32(bytes.size() - 256));
        const auto broken = NsoReader().readBytes(bytes, {}, &error);
        QVERIFY(broken && !broken->archive());
        QVERIFY(broken->tables.front()->description().contains("ZBIC"));

        bytes.resize(256);
        bytes += "@test";
        samplemeta::put(bytes, 12, 9);
        samplemeta::put(bytes, 24, 4);
        samplemeta::put(bytes, 0x60, 5);
        bytes.replace(0xa0, 32, QCryptographicHash::hash("test", QCryptographicHash::Sha256));
        const auto valid = NsoReader().readBytes(bytes, {}, &error);
        QVERIFY(valid && valid->archive());
        QCOMPARE(valid->archive()->entryData(0), QByteArray("test"));
        bytes[260] = 'x';
        const auto corrupt = NsoReader().readBytes(bytes, {}, &error);
        QVERIFY(corrupt && !corrupt->archive());
        QVERIFY(corrupt->tables.front()->description().contains("SHA-256"));
    }

    void rejectsInvalidNsoLayout()
    {
        QString error;
        auto bytes = samplemeta::nso();
        samplemeta::put(bytes, 16, 0);
        QVERIFY(!NsoReader().readBytes(bytes, {}, &error));
        samplemeta::put(bytes, 16, 256);
        samplemeta::put(bytes, 32, 257);
        samplemeta::put(bytes, 40, 1);
        QVERIFY(!NsoReader().readBytes(bytes, {}, &error));
        samplemeta::put(bytes, 32, 300);
        samplemeta::put(bytes, 24, quint32(NsoReader::kMaxFileSize));
        QVERIFY(!NsoReader().readBytes(bytes, {}, &error));
    }

    void processMetadata()
    {
        FormatRegistry registry;
        QString error;
        for (int prefix : {0x200, 0x300}) {
            auto bytes = samplemeta::npdm(prefix);
            const auto doc = registry.openBytes(bytes, "main.npdm", nullptr, &error);
            QVERIFY2(doc, qPrintable(error));
            QCOMPARE(doc->tables.size(), size_t(3));
            QCOMPARE(doc->tables[0]->text(1, 1, DisplayMode::Auto), QString("000000001234ABCD"));
            QCOMPARE(doc->tables[1]->text(0, 1, DisplayMode::Auto), QString("svc"));
            bytes[bytes.size() - 4] = 7;
            QVERIFY(!NpdmReader().readBytes(bytes, {}, &error));
            samplemeta::put(bytes, 0x70, 0xffffffff);
            QVERIFY(!NpdmReader().readBytes(bytes, {}, &error));
        }
    }

    void meshPackageMetadata()
    {
        QString error;
        auto bytes = samplemeta::mcpk();
        const auto doc = FormatRegistry().openBytes(bytes, "model.bfres.mc", nullptr, &error);
        QVERIFY(doc);
        QCOMPARE(doc->tables.front()->name(), QString("MCPK"));
        QVERIFY(!doc->tables.front()->hasModel());
        bytes.chop(1);
        QVERIFY(!McpkReader().readBytes(bytes, {}, &error));
    }

    void readsSwitchExecutables()
    {
        QByteArray nso(0x100, '\0');
        std::memcpy(nso.data(), "NSO0", 4);
        const QByteArray text("text"), ro("rod"), data("da");
        const QByteArray segments[3] = {text, ro, data};
        for (int i = 0; i < 3; ++i) {
            qToLittleEndian<quint32>(quint32(nso.size()), nso.data() + 0x10 + i * 0x10);
            qToLittleEndian<quint32>(quint32(segments[i].size()), nso.data() + 0x18 + i * 0x10);
            qToLittleEndian<quint32>(quint32(segments[i].size()), nso.data() + 0x60 + i * 4);
            nso += segments[i];
        }
        FormatRegistry registry;
        const FormatReader *used = nullptr;
        QString error;
        const auto doc = registry.open(write("main", nso), &used, &error);
        QVERIFY2(doc, qPrintable(error));
        QCOMPARE(used->name(), QString("Switch executable (NSO)"));
        QCOMPARE(doc->tables.size(), size_t(3));
        QCOMPARE(doc->tables[0]->name(), QString("NSO"));
        QCOMPARE(doc->tables[1]->name(), QString("Segments"));
        const auto archive = doc->tables[2]->archive();
        QVERIFY(archive);
        QCOMPARE(archive->entries.size(), size_t(3));
        QCOMPARE(archive->entryData(0), text);
        QCOMPARE(archive->entryData(2), data);
    }
};

QTEST_MAIN(TestFormats)
#include "test_formats.moc"
