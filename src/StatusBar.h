// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QWidget>

// Everything the status bar and the window title can show. Filled by the window.
struct StatusInfo
{
    int selFiles = 0, selDirs = 0, totFiles = 0, totDirs = 0;
    qint64 selBytes = 0, totBytes = 0;
    int hidFiles = 0, hidDirs = 0;       // hidden by the filter bar
    qint64 hidBytes = 0;
    bool showEverything = false;
    qint64 diskFree = -1, diskTotal = 0; // -1: not known (yet)
    QString diskRoot, diskLabel, fileSystem;
    QString viewMode;                    // "Details" / "Recursive"
    QString windowState;                 // "SOURCE" / "DEST" / ""
    QString dir, name, dest;
    int tab = 0, tabs = 0;

    // Value of a code (without braces, e.g. "sb", "sba", "tf", "dir"). Returns a null QString for
    // unknown codes. *number receives the numeric value where there is one (for {h!} / {h?}).
    QString value(const QString& code, double* number = nullptr) const;
};

// Codes: {code}, text styles <b> <i> <u> <#RRGGBB>...</#>, one section per line.
namespace StatusCodes {
QString expandPlain(const QString& pattern, const StatusInfo& info);   // window title: text only, styles dropped
QString defaultDefinition();
// Codes for the editor's drop-down: (group, [(code, description)]).
QList<QPair<QString, QList<QPair<QString, QString>>>> catalogue();
}

// Status bar drawn from a definition. Each line is a section; sections are separated by thin lines.
// Inside a section: text with codes and styles, {i:dir} {i:file} {i:drive} {i:filter} icons,
// {bg} bar graph (options {bg:w=80,c1=#3080d0,c2=#d03030,warn=90}), {pad:N} (section N % of the
// total width), {rpad} (section takes the remaining width; {rpad:N} N % of it), {width:N} (N pixels),
// {h!} hide the section when a value in it is zero/empty, {h?} hide it when it is not.
class QStatusBar;

class StatusBarWidget : public QWidget
{
    Q_OBJECT
public:
    explicit StatusBarWidget(QWidget* parent = nullptr);
    static QStatusBar* makeBar(QWidget* parent, StatusBarWidget** sections);
    void setDefinition(const QString& definition);
    QString definition() const { return m_definition; }
    void setInfo(const StatusInfo& info);
    QStringList visibleSectionTexts() const;   // plain text of the shown sections (tests, accessibility)

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    struct Piece { enum Kind { Text, Icon, Bar } kind; QString text; QWidget* widget = nullptr; QString opts; };
    struct Section {
        QWidget* box = nullptr;
        QWidget* separator = nullptr;   // the line before this section (none for the first)
        QList<Piece> pieces;
        bool hideIfZero = false, hideIfNonZero = false;
        int padPercent = 0;             // {pad:N}
        int rpadPercent = -1;           // {rpad} = 100 % of the rest, {rpad:N}
        int fixedWidth = 0;             // {width:N}
    };
    void rebuild();
    void refresh();
    void applyWidths();

    QString m_definition;
    StatusInfo m_info;
    QList<Section> m_sections;
};
