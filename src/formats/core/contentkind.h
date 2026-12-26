#pragma once

#include <QByteArrayView>
#include <QString>

enum class ContentCategory { Archive, Compressed, Model, Texture, Image, Sound, Text, Data, Other };

QString describeContent(QByteArrayView head, const QString &fileName = {});
ContentCategory contentCategory(QByteArrayView head, const QString &fileName = {});
