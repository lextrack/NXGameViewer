#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QString>

#include <optional>

std::optional<QByteArray> zbicDecompress(QByteArrayView data, qsizetype size, QString *error = nullptr);
