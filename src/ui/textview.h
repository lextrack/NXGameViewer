#pragma once

#include <QPlainTextEdit>

class QEvent;
class QResizeEvent;
class CodeHighlighter;
class LineNumberArea;

class TextView : public QPlainTextEdit
{
    Q_OBJECT

public:
    explicit TextView(QWidget *parent = nullptr);
    ~TextView() override;

    void showText(const QString &text, const QString &language);
    void clearText();
    void setLanguage(const QString &language);
    QString language() const { return m_language; }

    int lineAreaWidth() const;
    void paintLineArea(QPaintEvent *event);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void updateMargins();
    void updateLineArea(const QRect &rect, int dy);
    void updateColors();

    LineNumberArea *m_lineArea = nullptr;
    CodeHighlighter *m_highlighter = nullptr;
    QString m_language;
};
