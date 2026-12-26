#include "textview.h"

#include "codesyntax.h"

#include <QEvent>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <QResizeEvent>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextOption>

class CodeHighlighter : public QSyntaxHighlighter
{
public:
    explicit CodeHighlighter(QTextDocument *document) : QSyntaxHighlighter(document) {}

    void setLanguage(const QString &language)
    {
        m_language = language;
        rehighlight();
    }

    void setDark(bool dark)
    {
        if (m_dark == dark)
            return;
        m_dark = dark;
        rehighlight();
    }

protected:
    void highlightBlock(const QString &text) override
    {
        if (m_language.isEmpty())
            return;
        const QList<QTextLayout::FormatRange> ranges = codeHighlightRanges(text, m_language, m_dark);
        for (const QTextLayout::FormatRange &range : ranges)
            setFormat(range.start, range.length, range.format);
    }

private:
    QString m_language;
    bool m_dark = true;
};

class LineNumberArea : public QWidget
{
public:
    explicit LineNumberArea(TextView *editor) : QWidget(editor), m_editor(editor) {}

    QSize sizeHint() const override { return QSize(m_editor->lineAreaWidth(), 0); }

protected:
    void paintEvent(QPaintEvent *event) override { m_editor->paintLineArea(event); }

private:
    TextView *m_editor;
};

TextView::TextView(QWidget *parent) : QPlainTextEdit(parent)
{
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    setLineWrapMode(QPlainTextEdit::WidgetWidth);
    setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    setTabStopDistance(QFontMetricsF(font()).horizontalAdvance(u' ') * 4);
    setReadOnly(true);
    m_lineArea = new LineNumberArea(this);
    m_highlighter = new CodeHighlighter(document());
    updateColors();
    updateMargins();
    connect(this, &QPlainTextEdit::blockCountChanged, this, [this] { updateMargins(); });
    connect(this, &QPlainTextEdit::updateRequest, this, &TextView::updateLineArea);
}

TextView::~TextView() = default;

void TextView::updateColors()
{
    const bool dark = palette().color(QPalette::Base).lightness() < 128;
    if (m_highlighter)
        m_highlighter->setDark(dark);
}

void TextView::showText(const QString &text, const QString &language)
{
    setLanguage(language);
    setPlainText(text);
    document()->setModified(false);
    updateMargins();
}

void TextView::clearText()
{
    setLanguage({});
    clear();
    document()->setModified(false);
}

void TextView::setLanguage(const QString &language)
{
    m_language = language;
    if (m_highlighter)
        m_highlighter->setLanguage(language);
}

int TextView::lineAreaWidth() const
{
    int digits = 1;
    for (int max = qMax(1, blockCount()); max >= 10; max /= 10)
        ++digits;
    return 10 + fontMetrics().horizontalAdvance(u'9') * digits;
}

void TextView::paintLineArea(QPaintEvent *event)
{
    QPainter painter(m_lineArea);
    painter.fillRect(event->rect(), palette().color(QPalette::AlternateBase));
    painter.setFont(font());
    painter.setPen(palette().color(QPalette::Text));
    QTextBlock block = firstVisibleBlock();
    int number = block.blockNumber();
    qreal top = blockBoundingGeometry(block).translated(contentOffset()).top();
    qreal bottom = top + blockBoundingRect(block).height();
    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            const QString label = QString::number(number + 1);
            painter.drawText(0, int(top), m_lineArea->width() - 5, fontMetrics().height(), Qt::AlignRight, label);
        }
        block = block.next();
        top = bottom;
        bottom = top + blockBoundingRect(block).height();
        ++number;
    }
}

void TextView::updateMargins()
{
    setViewportMargins(lineAreaWidth(), 0, 0, 0);
    const QRect area = contentsRect();
    m_lineArea->setGeometry(QRect(area.left(), area.top(), lineAreaWidth(), area.height()));
}

void TextView::updateLineArea(const QRect &rect, int dy)
{
    if (dy)
        m_lineArea->scroll(0, dy);
    else
        m_lineArea->update(0, rect.y(), m_lineArea->width(), rect.height());
    if (rect.contains(viewport()->rect()))
        updateMargins();
}

void TextView::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    const QRect area = contentsRect();
    m_lineArea->setGeometry(QRect(area.left(), area.top(), lineAreaWidth(), area.height()));
}

void TextView::changeEvent(QEvent *event)
{
    QPlainTextEdit::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange)
        updateColors();
}
