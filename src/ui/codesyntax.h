#pragma once

#include <QList>
#include <QString>
#include <QTextLayout>

QList<QTextLayout::FormatRange> codeHighlightRanges(const QString &text, const QString &language, bool dark);
