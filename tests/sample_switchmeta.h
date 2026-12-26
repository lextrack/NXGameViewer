#pragma once

#include <QByteArray>
#include <QtEndian>

namespace samplemeta {

inline void put(QByteArray &data, int at, quint32 value)
{
    qToLittleEndian<quint32>(value, data.data() + at);
}

inline QByteArray nso()
{
    QByteArray data(0x100, '\0');
    data.replace(0, 4, "NSO0");
    const auto frame = QByteArray::fromHex("5a4249436000004d000010414101007b0a6001");
    put(data, 12, 0x81);
    put(data, 16, 0x100);
    put(data, 24, 256);
    put(data, 0x60, quint32(frame.size()));
    return data + frame;
}

inline QByteArray npdm(int prefix = 0x300)
{
    const int aci = 0x80 + prefix + 0x40;
    QByteArray data(aci + 0x44, '\0');
    data.replace(0, 4, "META");
    put(data, 0x70, quint32(aci));
    put(data, 0x74, 0x44);
    put(data, 0x78, 0x80);
    put(data, 0x7c, quint32(prefix + 0x40));
    data.replace(0x80 + prefix, 4, "ACID");
    data.replace(aci, 4, "ACI0");
    put(data, aci + 16, 0x1234abcd);
    put(data, aci + 0x28, 0x40);
    put(data, aci + 0x2c, 4);
    data.replace(aci + 0x40, 4, "\x02svc");
    return data;
}

inline QByteArray mcpk()
{
    QByteArray data(44, '\0');
    data.replace(0, 4, "MCPK");
    put(data, 4, 0x10000);
    put(data, 12, 12);
    put(data, 20, 4);
    data.replace(28, 4, "FMSH");
    put(data, 32, 0x10000);
    return data;
}

}
