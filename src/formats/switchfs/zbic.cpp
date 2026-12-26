#include "switchfs/zbic.h"

#include <QVector>
#include <QtGlobal>

#include <zstd.h>

#include <algorithm>
#include <cstring>

namespace {

constexpr quint32 kZbicMagic = 0x4349425A;
constexpr qsizetype kBlockMax = 128 << 10;

struct BicEntry
{
    int mid;
    int lo;
    int hi;
};

struct ZbicFailure
{
    QString message;
};

[[noreturn]] void fail(const QString &message)
{
    throw ZbicFailure{message};
}

uchar byteAt(QByteArrayView data, qsizetype at)
{
    if (at < 0 || at >= data.size())
        fail(QStringLiteral("ZBIC data is truncated."));
    return uchar(data[at]);
}

quint32 le32(QByteArrayView data, qsizetype at)
{
    return quint32(byteAt(data, at)) | quint32(byteAt(data, at + 1)) << 8 | quint32(byteAt(data, at + 2)) << 16
         | quint32(byteAt(data, at + 3)) << 24;
}

const QVector<BicEntry> &bicTable()
{
    static const QVector<BicEntry> table = [] {
        QVector<BicEntry> out;
        auto visit = [&out](auto &&self, int lo, int hi) -> void {
            if (hi - lo < 2)
                return;
            const int mid = (lo + hi) / 2;
            out.append({mid, lo, hi});
            self(self, mid, hi);
            self(self, lo, mid);
        };
        visit(visit, 0, 256);
        out.append({0, 0, 1});
        return out;
    }();
    return table;
}

struct BicTable
{
    QVector<int> counts;
    int symbols = 0;
    int log = 0;
    int used = 0;
};

BicTable readBicNCount(QByteArrayView data, qsizetype pos, qsizetype end, int maxSymbol)
{
    const qsizetype size = end - pos;
    if (size <= 0)
        fail(QStringLiteral("The ZBIC table header is empty."));
    const int raw = int(byteAt(data, pos) & 0x7F);
    const int low = int(byteAt(data, pos) >> 7);
    if (raw + 1 >= size)
        fail(QStringLiteral("The ZBIC table header is truncated."));
    int left = raw;
    auto refill = [&](quint64 v) {
        while (left > 0 && v < (quint64(1) << 40)) {
            v = quint64(byteAt(data, pos + left)) | (v << 8);
            --left;
        }
        return v;
    };
    quint64 v = refill(0);
    const int symbols = int(v % 0x34) + 1;
    v = refill(v / 0x34);
    if (symbols > maxSymbol)
        fail(QStringLiteral("The ZBIC table header has too many symbols."));
    const int log = int(v & 7) + 5;
    v = refill(v >> 3);
    qint64 total = qint64(1) << log;
    const int last = int(v % quint64(total)) + 1 + (low ? symbols + 1 : 0);
    v = refill(v / quint64(total));
    int span = 1;
    while (span <= symbols)
        span <<= 1;
    if (span > 0xFF)
        fail(QStringLiteral("The ZBIC table header has too many symbols."));
    QVector<int> cum(257, 0);
    cum[span] = last;
    const QVector<BicEntry> &order = bicTable();
    for (qsizetype index = 256 - span; index < order.size(); ++index) {
        const BicEntry &entry = order[index];
        const int a = cum[entry.lo];
        const int b = cum[entry.hi];
        if (a == b) {
            for (int k = entry.lo + 1; k < entry.hi; ++k)
                cum[k] = a;
            continue;
        }
        if (b < a)
            fail(QStringLiteral("The ZBIC table header is damaged."));
        const quint64 range = quint64(b - a) + 1;
        const quint64 value = v % range;
        v = refill(v / range);
        cum[entry.mid] = a + int(value);
    }
    QVector<int> counts;
    counts.reserve(symbols + 1);
    int acc = 0;
    for (int k = 1; k <= symbols + 1; ++k) {
        const int count = cum[k] - acc - low;
        acc = cum[k];
        if (count < -1)
            fail(QStringLiteral("The ZBIC table header is damaged."));
        counts.append(count);
        total -= std::abs(count);
    }
    if (total != 0 || left != 0)
        fail(QStringLiteral("The ZBIC table header is damaged."));
    return {counts, symbols, log, raw + 1};
}

struct BitWriter
{
    QByteArray bytes;
    quint64 pending = 0;
    int bits = 0;

    void put(quint64 value, int count)
    {
        pending |= value << bits;
        bits += count;
        while (bits >= 8) {
            bytes.append(char(pending & 0xFF));
            pending >>= 8;
            bits -= 8;
        }
    }

    QByteArray finish()
    {
        if (bits > 0)
            bytes.append(char(pending & 0xFF));
        return bytes;
    }
};

QByteArray writeNCount(const QVector<int> &counts, int log)
{
    BitWriter writer;
    writer.pending = quint64(log - 5);
    writer.bits = 4;
    qint64 remaining = (qint64(1) << log) + 1;
    qint64 threshold = qint64(1) << log;
    int width = log + 1;
    int symbol = 0;
    bool previous0 = false;
    while (symbol < counts.size() && remaining > 1) {
        if (previous0) {
            int start = symbol;
            while (symbol < counts.size() && counts[symbol] == 0)
                ++symbol;
            if (symbol == counts.size())
                fail(QStringLiteral("The ZBIC table has no remaining probability."));
            while (symbol >= start + 3) {
                start += 3;
                writer.put(3, 2);
            }
            writer.put(quint64(symbol - start), 2);
        }
        int count = counts[symbol++];
        const qint64 top = 2 * threshold - 1 - remaining;
        remaining -= std::abs(count);
        count += 1;
        if (count >= threshold)
            count += int(top);
        writer.put(quint64(count), width - (qint64(count) < top ? 1 : 0));
        previous0 = count == 1;
        if (remaining < 1)
            fail(QStringLiteral("The ZBIC table probabilities overflow."));
        while (remaining < threshold) {
            --width;
            threshold >>= 1;
        }
    }
    if (remaining != 1)
        fail(QStringLiteral("The ZBIC table probabilities are damaged."));
    return writer.finish();
}

QPair<QByteArray, int> decodeTable(QByteArrayView data, qsizetype pos, qsizetype end, int maxSymbol)
{
    const BicTable table = readBicNCount(data, pos, end, maxSymbol);
    return {writeNCount(table.counts, table.log), table.used};
}

constexpr int kLiteralHead[4] = {3, 3, 4, 5};
constexpr int kLiteralWidth[4] = {10, 10, 14, 18};

qsizetype decodeLiterals(QByteArrayView data, qsizetype p, qsizetype end, QByteArray &out)
{
    if (p >= end)
        fail(QStringLiteral("The ZBIC literals header is truncated."));
    const uchar b0 = byteAt(data, p);
    const int kind = b0 & 3;
    int fmt = (b0 >> 2) & 3;
    if (kind < 2) {
        qsizetype head = 1;
        qsizetype size = b0 >> 3;
        if (fmt == 1) {
            head = 2;
            size = (b0 >> 4) | (qsizetype(byteAt(data, p + 1)) << 4);
        } else if (fmt == 3) {
            head = 3;
            size = (b0 >> 4) | (qsizetype(byteAt(data, p + 1)) << 4) | (qsizetype(byteAt(data, p + 2)) << 12);
        }
        const qsizetype total = head + (kind == 0 ? size : 1);
        if (p + total > end)
            fail(QStringLiteral("The ZBIC literals are truncated."));
        out.append(data.sliced(p, total));
        return p + total;
    }
    qsizetype head = kLiteralHead[fmt];
    int width = kLiteralWidth[fmt];
    if (p + head > end)
        fail(QStringLiteral("The ZBIC literals are truncated."));
    quint64 value = 0;
    for (qsizetype i = 0; i < head; ++i)
        value |= quint64(byteAt(data, p + i)) << (8 * i);
    const quint64 mask = (quint64(1) << width) - 1;
    const quint64 regen = (value >> 4) & mask;
    const quint64 comp = (value >> (4 + width)) & mask;
    const qsizetype bodyStart = p + head;
    const qsizetype endLiterals = bodyStart + qsizetype(comp);
    if (endLiterals > end)
        fail(QStringLiteral("The ZBIC literals are truncated."));
    QByteArray body = QByteArray(data.sliced(bodyStart, qsizetype(comp)));
    if (kind == 2 && !body.isEmpty() && uchar(body[0]) < 128) {
        const int h = uchar(body[0]);
        if (1 + h > body.size())
            fail(QStringLiteral("The ZBIC Huffman table is truncated."));
        const QByteArrayView bodyView(body);
        const auto table = decodeTable(bodyView, 1, 1 + h, 255);
        QByteArray weights = table.first;
        weights.append(bodyView.sliced(1 + table.second, h - table.second));
        if (weights.size() >= 128)
            fail(QStringLiteral("The ZBIC Huffman table does not fit a standard header."));
        QByteArray rewritten;
        rewritten.reserve(1 + weights.size() + body.size() - (1 + h));
        rewritten.append(char(weights.size()));
        rewritten.append(weights);
        rewritten.append(bodyView.sliced(1 + h));
        body = std::move(rewritten);
    }
    const quint64 newComp = quint64(body.size());
    if (fmt != 0) {
        while (fmt < 3 && std::max(regen, newComp) > ((quint64(1) << kLiteralWidth[fmt]) - 1))
            ++fmt;
    }
    head = kLiteralHead[fmt];
    width = kLiteralWidth[fmt];
    if (std::max(regen, newComp) >> width)
        fail(QStringLiteral("The ZBIC literals do not fit a standard header."));
    const quint64 header = quint64(kind) | (quint64(fmt) << 2) | (regen << 4) | (newComp << (4 + width));
    for (qsizetype i = 0; i < head; ++i)
        out.append(char((header >> (8 * i)) & 0xFF));
    out.append(body);
    return endLiterals;
}

QByteArray decodeBlock(QByteArrayView data, qsizetype p, qsizetype end)
{
    QByteArray out;
    p = decodeLiterals(data, p, end, out);
    if (p >= end)
        fail(QStringLiteral("The ZBIC sequences are truncated."));
    const uchar b = byteAt(data, p);
    const qsizetype countBytes = b < 128 ? 1 : b < 255 ? 2 : 3;
    if (p + countBytes > end)
        fail(QStringLiteral("The ZBIC sequences are truncated."));
    out.append(data.sliced(p, countBytes));
    p += countBytes;
    if (b != 0) {
        if (p >= end)
            fail(QStringLiteral("The ZBIC sequences are truncated."));
        const uchar modes = byteAt(data, p);
        out.append(char(modes));
        ++p;
        const int shifts[3] = {6, 4, 2};
        const int maxSymbols[3] = {35, 31, 52};
        for (int i = 0; i < 3; ++i) {
            const int mode = (modes >> shifts[i]) & 3;
            if (mode == 1) {
                if (p >= end)
                    fail(QStringLiteral("The ZBIC sequences are truncated."));
                out.append(data.sliced(p, 1));
                ++p;
            } else if (mode == 2) {
                const auto table = decodeTable(data, p, end, maxSymbols[i]);
                out.append(table.first);
                p += table.second;
            }
        }
    }
    if (p > end)
        fail(QStringLiteral("The ZBIC sequences are truncated."));
    out.append(data.sliced(p, end - p));
    return out;
}

QByteArray toZstd(QByteArrayView data)
{
    QByteArray out;
    out.reserve(data.size());
    qsizetype p = 0;
    while (p < data.size()) {
        if (p + 4 > data.size())
            fail(QStringLiteral("The ZBIC frame is truncated."));
        const quint32 magic = le32(data, p);
        if ((magic & 0xFFFFFFF0u) == 0x184D2A50u) {
            if (p + 8 > data.size())
                fail(QStringLiteral("The ZBIC skippable frame is truncated."));
            const quint32 length = le32(data, p + 4);
            const qsizetype total = qsizetype(length) + 8;
            if (p + total > data.size())
                fail(QStringLiteral("The ZBIC skippable frame is truncated."));
            out.append(data.sliced(p, total));
            p += total;
            continue;
        }
        if (magic != kZbicMagic)
            fail(QStringLiteral("No ZBIC frame at byte %1.").arg(p));
        out.append("\x28\xB5\x2F\xFD", 4);
        p += 4;
        if (p >= data.size())
            fail(QStringLiteral("The ZBIC frame header is truncated."));
        const uchar fhd = byteAt(data, p);
        const int single = (fhd >> 5) & 1;
        const int dictSizes[4] = {0, 1, 2, 4};
        const int fcsNormal[4] = {0, 2, 4, 8};
        const int fcsSingle[4] = {1, 2, 4, 8};
        const qsizetype head = 1 + (single ? 0 : 1) + dictSizes[fhd & 3] + (single ? fcsSingle[fhd >> 6] : fcsNormal[fhd >> 6]);
        if (p + head > data.size())
            fail(QStringLiteral("The ZBIC frame header is truncated."));
        out.append(data.sliced(p, head));
        p += head;
        for (;;) {
            if (p + 3 > data.size())
                fail(QStringLiteral("The ZBIC frame is truncated."));
            const quint32 blockHeader = quint32(byteAt(data, p)) | quint32(byteAt(data, p + 1)) << 8
                                      | quint32(byteAt(data, p + 2)) << 16;
            const int last = int(blockHeader & 1);
            const int kind = int((blockHeader >> 1) & 3);
            const quint32 size = blockHeader >> 3;
            p += 3;
            const qsizetype payload = kind == 1 ? 1 : qsizetype(size);
            if (kind == 3 || p + payload > data.size())
                fail(QStringLiteral("The ZBIC frame is damaged or truncated."));
            if (kind == 2) {
                const QByteArray block = decodeBlock(data, p, p + qsizetype(size));
                if (block.size() > kBlockMax)
                    fail(QStringLiteral("The ZBIC block does not fit a standard zstd block."));
                const quint32 rewritten = quint32((quint32(block.size()) << 3) | (2u << 1) | quint32(last));
                out.append(char(rewritten & 0xFF));
                out.append(char((rewritten >> 8) & 0xFF));
                out.append(char((rewritten >> 16) & 0xFF));
                out.append(block);
            } else {
                out.append(data.sliced(p - 3, payload + 3));
            }
            p += payload;
            if (last)
                break;
        }
        if (fhd & 4) {
            if (p + 4 > data.size())
                fail(QStringLiteral("The ZBIC checksum is truncated."));
            out.append(data.sliced(p, 4));
            p += 4;
        }
    }
    return out;
}

}

std::optional<QByteArray> zbicDecompress(QByteArrayView data, qsizetype size, QString *error)
{
    if (size < 0)
        return std::nullopt;
    try {
        const QByteArray zstd = toZstd(data);
        QByteArray out(size, Qt::Uninitialized);
        ZSTD_DCtx *context = ZSTD_createDCtx();
        if (!context)
            fail(QStringLiteral("Not enough memory to decompress ZBIC data."));
        ZSTD_DCtx_setParameter(context, ZSTD_d_windowLogMax, 31);
        const size_t result = ZSTD_decompressDCtx(context, out.data(), size_t(size), zstd.constData(), size_t(zstd.size()));
        ZSTD_freeDCtx(context);
        if (ZSTD_isError(result) || qsizetype(result) != size) {
            if (error)
                *error = QStringLiteral("The ZBIC data is damaged.");
            return std::nullopt;
        }
        return out;
    } catch (const ZbicFailure &failure) {
        if (error)
            *error = failure.message;
        return std::nullopt;
    } catch (const std::bad_alloc &) {
        if (error)
            *error = QStringLiteral("Not enough memory to decompress ZBIC data.");
        return std::nullopt;
    }
}
