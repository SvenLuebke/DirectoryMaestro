// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>

// Source code colouring for the preview pane, built in (no extra library): keywords, types,
// strings, numbers, comments, preprocessor lines, tags and attributes, per language.
// Not a full parser: a set of regular expressions per language, plus block comments.
class SyntaxHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT
public:
    explicit SyntaxHighlighter(QTextDocument* doc);
    // "cpp", "python", "json", ... ("" = plain text, no colours)
    void setLanguage(const QString& language);
    QString language() const { return m_language; }

    // The language for a file name ("" if not source code). Covers file names such as
    // CMakeLists.txt and Makefile as well as extensions.
    static QString languageFor(const QString& fileName);
    static QStringList languages();
    // tests: the format role at a position of a line ("keyword", "string", "comment", ... or "")
    static QString roleAt(const QString& language, const QString& line, int pos);

protected:
    void highlightBlock(const QString& text) override;

private:
    struct Rule { QRegularExpression re; QString role; int group = 0; };
    struct Lang {
        QList<Rule> rules;
        QString blockStart, blockEnd;   // block comment delimiters ("" = none)
        QString blockRole = QStringLiteral("comment");
    };
    static const Lang& lang(const QString& language);
    QTextCharFormat format(const QString& role) const;

    QString m_language;
    QHash<QString, QTextCharFormat> m_formats;
};
