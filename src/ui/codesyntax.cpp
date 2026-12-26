#include "codesyntax.h"

#include <QColor>
#include <QSet>
#include <QStringList>
#include <QTextCharFormat>

#include <initializer_list>

namespace {

QSet<QString> words(std::initializer_list<const char *> list)
{
    QSet<QString> set;
    for (const char *word : list)
        set.insert(QString::fromLatin1(word));
    return set;
}

struct Syntax
{
    QSet<QString> keywords;
    QStringList lineComments;
    bool blockComment = false;
    bool preprocessor = false;
    bool markup = false;
};

const Syntax &syntaxFor(const QString &language)
{
    static const Syntax lua{
        words({"and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in",
               "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while", "self"}),
        {"--"}};
    static const Syntax python{
        words({"False", "None", "True", "and", "as", "assert", "async", "await", "break", "class", "continue", "def",
               "del", "elif", "else", "except", "finally", "for", "from", "global", "if", "import", "in", "is",
               "lambda", "nonlocal", "not", "or", "pass", "raise", "return", "try", "while", "with", "yield"}),
        {"#"}};
    static const Syntax javascript{
        words({"async", "await", "break", "case", "catch", "class", "const", "continue", "debugger", "default",
               "delete", "do", "else", "export", "extends", "false", "finally", "for", "from", "function", "get",
               "if", "import", "in", "instanceof", "let", "new", "null", "of", "return", "set", "static", "super",
               "switch", "this", "throw", "true", "try", "typeof", "undefined", "var", "void", "while", "with",
               "yield"}),
        {"//"},
        true};
    static const Syntax clike{
        words({"alignas", "alignof", "asm", "auto", "bool", "break", "byte", "case", "catch", "char", "char16_t",
               "char32_t", "char8_t", "class", "const", "const_cast", "constexpr", "continue", "co_await",
               "co_return", "co_yield", "decltype", "default", "delete", "do", "double", "dynamic_cast", "else",
               "enum", "explicit", "export", "extern", "false", "final", "float", "for", "friend", "func", "go",
               "goto", "if", "implements", "import", "inline", "int", "interface", "internal", "is", "let", "long",
               "loop", "match", "mod", "mutable", "namespace", "new", "nil", "noexcept", "null", "nullptr",
               "operator", "override", "package", "private", "protected", "pub", "public", "register", "restrict",
               "return", "self", "short", "signed", "sizeof", "static", "static_assert", "struct", "super",
               "switch", "template", "this", "thread_local", "throw", "traits", "true", "try", "typedef", "typeid",
               "typename", "union", "unsafe", "unsigned", "use", "using", "var", "virtual", "void", "volatile",
               "where", "while", "yield"}),
        {"//"},
        true,
        true};
    static const Syntax shader{
        words({"attribute", "bool", "break", "bvec2", "bvec3", "bvec4", "case", "centroid", "const", "continue",
               "default", "discard", "do", "double", "dvec2", "dvec3", "dvec4", "else", "extern", "false", "flat",
               "float", "for", "highp", "if", "in", "inout", "int", "invariant", "isampler2D", "isampler3D",
               "ivec2", "ivec3", "ivec4", "layout", "lowp", "mat2", "mat3", "mat4", "mediump", "out", "precision",
               "precise", "return", "sampler2D", "sampler3D", "samplerCube", "smooth", "struct", "switch", "true",
               "uint", "uniform", "uvec2", "uvec3", "uvec4", "varying", "vec2", "vec3", "vec4", "void", "volatile",
               "while"}),
        {"//"},
        true,
        true};
    static const Syntax shell{
        words({"case", "do", "done", "elif", "else", "esac", "fi", "for", "function", "if", "in", "local", "return",
               "select", "then", "until", "while", "export", "readonly", "set", "unset"}),
        {"#"}};
    static const Syntax json{
        words({"true", "false", "null"}),
        {}};
    static const Syntax markup{
        words({}),
        {},
        true,
        false,
        true};
    static const Syntax css{
        words({"important", "media", "keyframes", "import", "from", "to", "and", "not", "only", "supports"}),
        {},
        true};
    static const Syntax config{
        words({"true", "false", "null", "yes", "no", "on", "off"}),
        {"#", ";"}};
    static const Syntax sql{
        words({"all", "alter", "and", "as", "asc", "begin", "between", "by", "case", "cast", "check", "commit",
               "create", "cross", "default", "delete", "desc", "distinct", "drop", "else", "end", "exists", "false",
               "foreign", "from", "full", "group", "having", "in", "index", "inner", "insert", "into", "is", "join",
               "key", "left", "like", "limit", "not", "null", "on", "or", "order", "outer", "primary", "references",
               "right", "select", "set", "table", "then", "true", "union", "unique", "update", "using", "values",
               "view", "when", "where"}),
        {"--"},
        true};
    static const Syntax none;

    if (language == QLatin1String("lua"))
        return lua;
    if (language == QLatin1String("python"))
        return python;
    if (language == QLatin1String("javascript"))
        return javascript;
    if (language == QLatin1String("clike"))
        return clike;
    if (language == QLatin1String("shader"))
        return shader;
    if (language == QLatin1String("shell"))
        return shell;
    if (language == QLatin1String("json"))
        return json;
    if (language == QLatin1String("markup"))
        return markup;
    if (language == QLatin1String("css"))
        return css;
    if (language == QLatin1String("config"))
        return config;
    if (language == QLatin1String("sql"))
        return sql;
    return none;
}

struct Colors
{
    QColor keyword, string, comment, number, preprocessor, tag;
};

Colors colorsFor(bool dark)
{
    if (dark)
        return {QColor(0x56, 0x9c, 0xd6), QColor(0xce, 0x91, 0x78), QColor(0x6a, 0x99, 0x55),
                QColor(0xb5, 0xce, 0xa8), QColor(0xc5, 0x86, 0xc0), QColor(0x56, 0x9c, 0xd6)};
    return {QColor(0x00, 0x33, 0xb3), QColor(0x06, 0x7d, 0x17), QColor(0x80, 0x80, 0x80),
            QColor(0x17, 0x50, 0xeb), QColor(0x9e, 0x88, 0x0d), QColor(0x00, 0x33, 0xb3)};
}

bool at(const QString &text, qsizetype pos, const QString &marker)
{
    return pos + marker.size() <= text.size() && QStringView(text).sliced(pos, marker.size()) == QStringView(marker);
}

bool isIdentStart(QChar c)
{
    return c.isLetter() || c == u'_' || c == u'$';
}

bool isIdentPart(QChar c)
{
    return c.isLetterOrNumber() || c == u'_' || c == u'$';
}

bool isLuaLongBracket(const QString &text, qsizetype pos, qsizetype *end, qsizetype *body)
{
    if (pos >= text.size() || text[pos] != u'[')
        return false;
    qsizetype i = pos + 1;
    while (i < text.size() && text[i] == u'=')
        ++i;
    if (i >= text.size() || text[i] != u'[')
        return false;
    *body = i + 1;
    *end = *body;
    return true;
}

}

QList<QTextLayout::FormatRange> codeHighlightRanges(const QString &text, const QString &language, bool dark)
{
    const Syntax &syn = syntaxFor(language);
    QList<QTextLayout::FormatRange> ranges;
    if (text.isEmpty() || (syn.keywords.isEmpty() && syn.lineComments.isEmpty() && !syn.blockComment && !syn.markup))
        return ranges;
    const Colors colors = colorsFor(dark);

    auto add = [&ranges](qsizetype start, qsizetype length, const QColor &color, bool italic = false) {
        if (length <= 0)
            return;
        QTextLayout::FormatRange range;
        range.start = int(start);
        range.length = int(length);
        range.format.setForeground(color);
        if (italic)
            range.format.setFontItalic(true);
        ranges.append(range);
    };

    qsizetype first = 0;
    while (first < text.size() && text[first].isSpace())
        ++first;
    if (syn.preprocessor && first < text.size() && text[first] == u'#') {
        add(first, text.size() - first, colors.preprocessor);
        return ranges;
    }

    for (qsizetype i = 0; i < text.size();) {
        const QChar c = text[i];

        if (syn.markup && at(text, i, QStringLiteral("<!--"))) {
            const qsizetype close = text.indexOf(QLatin1String("-->"), i + 4);
            const qsizetype stop = close < 0 ? text.size() : close + 3;
            add(i, stop - i, colors.comment, true);
            i = stop;
            continue;
        }
        if (syn.blockComment && at(text, i, QStringLiteral("/*"))) {
            const qsizetype close = text.indexOf(QLatin1String("*/"), i + 2);
            const qsizetype stop = close < 0 ? text.size() : close + 2;
            add(i, stop - i, colors.comment, true);
            i = stop;
            continue;
        }
        bool lineComment = false;
        for (const QString &marker : syn.lineComments)
            if (at(text, i, marker)) {
                lineComment = true;
                break;
            }
        if (lineComment) {
            add(i, text.size() - i, colors.comment, true);
            break;
        }

        if (syn.markup && c == u'<') {
            qsizetype j = i + 1;
            if (j < text.size() && (text[j] == u'/' || text[j] == u'!' || text[j] == u'?'))
                ++j;
            const qsizetype nameStart = j;
            while (j < text.size() && (text[j].isLetterOrNumber() || text[j] == u'_' || text[j] == u'-' || text[j] == u':'))
                ++j;
            if (j > nameStart) {
                add(i, j - i, colors.tag);
                i = j;
                continue;
            }
        }

        if (language == QLatin1String("lua") && c == u'[') {
            qsizetype end = 0, body = 0;
            if (isLuaLongBracket(text, i, &end, &body)) {
                qsizetype eqs = body - i - 2;
                const QString close = QStringLiteral("]") + QString(eqs, u'=') + QStringLiteral("]");
                const qsizetype found = text.indexOf(close, body);
                const qsizetype stop = found < 0 ? text.size() : found + close.size();
                add(i, stop - i, colors.string);
                i = stop;
                continue;
            }
        }

        if (c == u'"' || c == u'\'' || (c == u'`' && language == QLatin1String("javascript"))) {
            if (language == QLatin1String("python") && i + 2 < text.size() && text[i + 1] == c && text[i + 2] == c) {
                const QString close = QString(c) + QString(c) + QString(c);
                const qsizetype found = text.indexOf(close, i + 3);
                const qsizetype stop = found < 0 ? text.size() : found + 3;
                add(i, stop - i, colors.string);
                i = stop;
                continue;
            }
            qsizetype j = i + 1;
            while (j < text.size()) {
                if (text[j] == u'\\' && j + 1 < text.size()) {
                    j += 2;
                } else if (text[j] == c) {
                    ++j;
                    break;
                } else {
                    ++j;
                }
            }
            add(i, j - i, colors.string);
            i = j;
            continue;
        }

        if (c.isDigit()) {
            qsizetype j = i + 1;
            while (j < text.size() && (text[j].isLetterOrNumber() || text[j] == u'.' || text[j] == u'_'))
                ++j;
            add(i, j - i, colors.number);
            i = j;
            continue;
        }

        if (isIdentStart(c)) {
            qsizetype j = i + 1;
            while (j < text.size() && isIdentPart(text[j]))
                ++j;
            if (syn.keywords.contains(QStringView(text).sliced(i, j - i).toString()))
                add(i, j - i, colors.keyword);
            i = j;
            continue;
        }
        ++i;
    }
    return ranges;
}
