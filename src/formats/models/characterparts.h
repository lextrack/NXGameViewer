#pragma once

#include "core/format.h"

#include <QDir>

struct CharacterPart
{
    QDir root;
    QString type;
    QString id;

    static std::optional<CharacterPart> fromPath(const QString &path);
    QStringList animations() const;
    static void addPreview(Document &doc, const QString &path);
};
