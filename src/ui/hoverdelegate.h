#pragma once

#include "contenticons.h"
#include "core/textdecode.h"
#include "tablemodel.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QTextOption>
#include <QToolTip>

#include <algorithm>

#include "codesyntax.h"

class HoverRowDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void setHoverRow(int row) { m_hoverRow = row; }
    int hoverRow() const { return m_hoverRow; }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QString language = index.data(TableModel::SyntaxRole).toString();
        if (!language.isEmpty() && index.column() == 0 && !(option.state & QStyle::State_Selected)) {
            paintCode(painter, option, index, language);
            return;
        }
        paintRow(painter, option, index);
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                   const QModelIndex &index) override
    {
        if (!event || !view || event->type() != QEvent::ToolTip || !index.isValid())
            return QStyledItemDelegate::helpEvent(event, view, option, index);
        const QString own = index.data(Qt::ToolTipRole).toString();
        const QString full = isCutOff(option, index) ? index.data(Qt::DisplayRole).toString() : QString();
        QString tip;
        if (!full.isEmpty())
            tip = full.toHtmlEscaped().replace(u'\n', QStringLiteral("<br>"));
        if (!own.isEmpty())
            tip += (tip.isEmpty() ? QString() : QStringLiteral("<hr>")) + own.toHtmlEscaped().replace(u'\n', QStringLiteral("<br>"));
        if (tip.isEmpty()) {
            QToolTip::hideText();
            return true;
        }
        QToolTip::showText(event->globalPos(), QStringLiteral("<qt>%1</qt>").arg(tip), view->viewport(),
                           view->visualRect(index));
        return true;
    }

private:
    void paintRow(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
    {
        if (index.row() == m_hoverRow && !(option.state & QStyle::State_Selected)) {
            QColor tint = option.palette.color(QPalette::Highlight);
            tint.setAlpha(45);
            painter->fillRect(option.rect, tint);
        }
        QStyledItemDelegate::paint(painter, option, index);
    }

    void paintCode(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index,
                   const QString &language) const
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QString text = opt.text;
        if (text.isEmpty()) {
            paintRow(painter, option, index);
            return;
        }
        const QWidget *widget = opt.widget;
        QStyle *style = widget ? widget->style() : QApplication::style();
        const bool dark = opt.palette.color(QPalette::Base).lightness() < 128;
        if (index.row() == m_hoverRow && !(opt.state & QStyle::State_Selected)) {
            QColor tint = opt.palette.color(QPalette::Highlight);
            tint.setAlpha(45);
            painter->fillRect(opt.rect, tint);
        }
        const QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, widget);
        opt.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);
        if (textRect.isEmpty())
            return;

        QTextLayout layout(text, opt.font);
        QTextOption textOption;
        textOption.setWrapMode(QTextOption::NoWrap);
        layout.setTextOption(textOption);
        layout.setFormats(codeHighlightRanges(text, language, dark));
        layout.beginLayout();
        QTextLine line = layout.createLine();
        if (line.isValid())
            line.setLineWidth(1e9);
        layout.endLayout();
        if (!line.isValid())
            return;

        const qreal height = line.height();
        const qreal y = textRect.top() + std::max<qreal>(0, (textRect.height() - height) / 2);
        painter->save();
        painter->setClipRect(textRect);
        painter->setPen(opt.palette.color(QPalette::Text));
        layout.draw(painter, QPointF(textRect.left(), y));
        painter->restore();
    }

    bool isCutOff(const QStyleOptionViewItem &option, const QModelIndex &index) const
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        if (opt.text.contains(u'\n'))
            return true;
        const QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
        const QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, opt.widget);
        const int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, opt.widget) + 1;
        return opt.fontMetrics.horizontalAdvance(opt.text) > textRect.width() - 2 * margin;
    }

    int m_hoverRow = -1;
};
