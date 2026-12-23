// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "StatusBar.h"
#include "Icons.h"
#include "FadingScrollBar.h"

#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QRegularExpression>
#include <QStatusBar>
#include <QStyle>


// ------------------------------------------------------------------ code values

// Byte codes take a unit suffix: a = automatic (default), b = bytes, k / m / g.
static QString bytesText(qint64 v, QChar unit)
{
    const QLocale loc;
    switch (unit.unicode()) {
    case 'b': return loc.toString(v);
    case 'k': return loc.toString(double(v) / 1024.0, 'f', 1) + QStringLiteral(" KB");
    case 'm': return loc.toString(double(v) / (1024.0 * 1024.0), 'f', 1) + QStringLiteral(" MB");
    case 'g': return loc.toString(double(v) / (1024.0 * 1024.0 * 1024.0), 'f', 2) + QStringLiteral(" GB");
    default:  return loc.formattedDataSize(v);
    }
}

QString StatusInfo::value(const QString& rawCode, double* number) const
{
    const QString code = rawCode.trimmed().toLower();   // {DIR} works like {dir}
    auto num = [&](double v, const QString& text) { if (number) *number = v; return text; };
    auto count = [&](int v) { return num(v, QString::number(v)); };
    auto txt = [&](const QString& t) { return num(t.isEmpty() ? 0 : 1, t.isNull() ? QStringLiteral("") : t); };

    // byte values, with optional unit suffix
    static const QStringList byteCodes{"sbf", "sbd", "sb", "tbf", "tbd", "tb", "hbf", "hbd", "hb", "df", "du", "dt"};
    for (const QString& b : byteCodes) {
        if (!code.startsWith(b)) continue;
        const QString rest = code.mid(b.size());
        if (rest.size() > 1 || (rest.size() == 1 && !QStringLiteral("abkmg").contains(rest))) continue;
        const QChar unit = rest.isEmpty() ? QChar('a') : rest.at(0);
        qint64 v = 0;
        bool known = true;
        if (b == "sb" || b == "sbf") v = selBytes;
        else if (b == "sbd") v = 0;                       // folder sizes are not calculated
        else if (b == "tb" || b == "tbf") v = totBytes;
        else if (b == "tbd") v = 0;
        else if (b == "hb" || b == "hbf") v = hidBytes;
        else if (b == "hbd") v = 0;
        else if (b == "df") { v = diskFree; known = diskFree >= 0; }
        else if (b == "dt") { v = diskTotal; known = diskFree >= 0; }
        else if (b == "du") { v = diskTotal - diskFree; known = diskFree >= 0; }
        if (!known) return num(0, QStringLiteral(""));   // empty, not unknown
        return num(double(v), bytesText(v, unit));
    }

    if (code == "sf") return count(selFiles);
    if (code == "sd") return count(selDirs);
    if (code == "si") return count(selFiles + selDirs);
    if (code == "tf") return count(totFiles);
    if (code == "td") return count(totDirs);
    if (code == "ti") return count(totFiles + totDirs);
    if (code == "hi") return count(hidFiles + hidDirs);
    if (code == "hf") return count(hidFiles);
    if (code == "hd") return count(hidDirs);
    if (code == "hse") return num(showEverything ? 1 : 0, showEverything ? QCoreApplication::translate("StatusBar", "Showing everything") : QStringLiteral(""));
    if (code == "pf" || code == "pu") {
        if (diskFree < 0 || diskTotal <= 0) return num(0, QStringLiteral(""));
        const int pf = int(100 * diskFree / diskTotal);
        const int v = code == "pf" ? pf : 100 - pf;
        return num(v, QString::number(v) + '%');
    }
    if (code == "dlet") return txt(diskRoot);
    if (code == "dlab") return txt(diskLabel);
    if (code == "fsys") return txt(fileSystem);
    if (code == "vm") return txt(viewMode);
    if (code == "ls") return txt(windowState);
    if (code == "fl") return txt(QStringLiteral(""));             // no format lock in Directory Maestro (yet)
    if (code == "dir") return txt(dir);
    if (code == "name") return txt(name);
    if (code == "dest") return txt(dest);
    if (code == "tab") return count(tab);
    if (code == "tabs") return count(tabs);
    // the title's older names
    if (code == "files") return count(totFiles);
    if (code == "folders") return count(totDirs);
    return QString();
}

// ------------------------------------------------------------------ parsing

namespace {

struct Token { enum Kind { Literal, Code, Style } kind; QString text; };

// Splits a template into literal text, {codes} and recognised <style> tags.
QList<Token> tokenize(const QString& s)
{
    static const QRegularExpression style(QStringLiteral("^<(/?[biu]|#[0-9A-Fa-f]{6}|/#)>"));
    QList<Token> out;
    QString lit;
    auto flush = [&] { if (!lit.isEmpty()) { out.append({Token::Literal, lit}); lit.clear(); } };
    for (int i = 0; i < s.size(); ++i) {
        if (s.at(i) == '{') {
            const int end = s.indexOf('}', i + 1);
            if (end > i) { flush(); out.append({Token::Code, s.mid(i + 1, end - i - 1)}); i = end; continue; }
        } else if (s.at(i) == '<') {
            const auto m = style.matchView(QStringView(s).mid(i));
            if (m.hasMatch()) { flush(); out.append({Token::Style, m.captured(1)}); i += m.capturedLength() - 1; continue; }
        }
        lit += s.at(i);
    }
    flush();
    return out;
}

// Text piece -> HTML for a QLabel (values escaped, styles mapped), plus the numbers seen.
QString toHtml(const QString& tmpl, const StatusInfo& info, QList<double>* numbers, QString* plain)
{
    QString html, text;
    for (const Token& t : tokenize(tmpl)) {
        switch (t.kind) {
        case Token::Literal:
            html += t.text.toHtmlEscaped();
            text += t.text;
            break;
        case Token::Code: {
            double n = 0;
            const QString v = info.value(t.text, &n);
            if (v.isNull()) { html += ('{' + t.text + '}').toHtmlEscaped(); text += '{' + t.text + '}'; break; }   // unknown: visible
            if (numbers) numbers->append(n);
            html += v.toHtmlEscaped();
            text += v;
            break;
        }
        case Token::Style:
            if (t.text.startsWith('#')) html += QStringLiteral("<span style=\"color:%1\">").arg(t.text);
            else if (t.text == "/#") html += QStringLiteral("</span>");
            else html += '<' + t.text + '>';
            break;
        }
    }
    if (plain) *plain = text;
    return html;
}

QMap<QString, QString> parseOpts(const QString& s)   // "w=80,c1=#fff" -> map
{
    QMap<QString, QString> m;
    for (const QString& part : s.split(',', Qt::SkipEmptyParts)) {
        const int eq = part.indexOf('=');
        if (eq > 0) m.insert(part.left(eq).trimmed().toLower(), part.mid(eq + 1).trimmed());
    }
    return m;
}

// Code name and options: "bg:w=80" / "bg+w=80" / "pad:30" / "width120" / "i:dir"
void splitCode(const QString& code, QString* name, QString* opts)
{
    int i = 0;
    while (i < code.size() && (code.at(i).isLetter() || code.at(i) == '!' || code.at(i) == '?')) ++i;
    *name = code.left(i).toLower();
    QString rest = code.mid(i);
    if (rest.startsWith(':') || rest.startsWith('+')) rest.remove(0, 1);
    *opts = rest;
}

class BarGraph : public QWidget
{
public:
    explicit BarGraph(const QString& opts, QWidget* parent) : QWidget(parent)
    {
        const auto o = parseOpts(opts);
        m_fill = QColor(o.value("c1"));
        m_warnColor = QColor(o.value("c2", "#d03030"));
        m_warn = o.value("warn", "90").toInt();
        setFixedSize(o.value("w", "70").toInt(), o.value("h", "12").toInt());
        setObjectName("statusBarGraph");
    }
    void setPercent(int p) { if (p != m_percent) { m_percent = p; update(); } }
    int percent() const { return m_percent; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const QRect r = rect().adjusted(0, 0, -1, -1);
        p.fillRect(r, palette().color(QPalette::Base));
        const QColor fill = m_percent > m_warn ? m_warnColor
                          : m_fill.isValid() ? m_fill : palette().color(QPalette::Highlight);
        p.fillRect(QRect(r.left() + 1, r.top() + 1, (r.width() - 1) * qBound(0, m_percent, 100) / 100, r.height() - 1), fill);
        p.setPen(palette().color(QPalette::Mid));
        p.drawRect(r);   // flat, no 3D
    }

private:
    QColor m_fill, m_warnColor;
    int m_warn = 90, m_percent = 0;
};

QPixmap iconFor(const QString& which, const QStyle* style)
{
    if (which == "dir" || which == "folder") return style->standardIcon(QStyle::SP_DirIcon).pixmap(16, 16);
    if (which == "file") return style->standardIcon(QStyle::SP_FileIcon).pixmap(16, 16);
    if (which == "drive" || which == "disk") return style->standardIcon(QStyle::SP_DriveHDIcon).pixmap(16, 16);
    if (which == "filter") return Icons::get("builtin:filter").pixmap(16, 16);
    return {};
}

} // namespace

// ------------------------------------------------------------------ public helpers

QString StatusCodes::expandPlain(const QString& pattern, const StatusInfo& info)
{
    QString out;
    for (const Token& t : tokenize(pattern)) {
        if (t.kind == Token::Literal) out += t.text;
        else if (t.kind == Token::Code) {
            const QString v = info.value(t.text);
            out += v.isNull() ? '{' + t.text + '}' : v;   // unknown codes stay visible, so a typo shows
        }
    }
    return out;
}

QString StatusCodes::defaultDefinition()
{
    // Same content as the fixed status bar before: folders, files, sizes ... SOURCE, free space + bar.
    return QStringLiteral("{i:dir} {sd} / {td}\n"
                          "{i:file} {sf} / {tf}\n"
                          "{h!}<#D03030><b>{hi} hidden</b></#>{h!}\n"
                          "{sb} / {tb} {rpad}\n"
                          "{h!}<b>{ls}</b>{h!}\n"
                          "{df} {bg}");
}

QList<QPair<QString, QList<QPair<QString, QString>>>> StatusCodes::catalogue()
{
    return {
        {QCoreApplication::translate("StatusBar", "Selection"), {{"{sf}", QCoreApplication::translate("StatusBar", "Selected files")}, {"{sd}", QCoreApplication::translate("StatusBar", "Selected folders")}, {"{si}", QCoreApplication::translate("StatusBar", "Selected items")},
                           {"{sb}", QCoreApplication::translate("StatusBar", "Selected bytes (auto units; {sbb} bytes, {sbk} KB, {sbm} MB, {sbg} GB)")},
                           {"{sbf}", QCoreApplication::translate("StatusBar", "Selected file bytes")}}},
        {QCoreApplication::translate("StatusBar", "Totals"), {{"{tf}", QCoreApplication::translate("StatusBar", "Total files")}, {"{td}", QCoreApplication::translate("StatusBar", "Total folders")}, {"{ti}", QCoreApplication::translate("StatusBar", "Total items")},
                        {"{tb}", QCoreApplication::translate("StatusBar", "Total bytes")}, {"{tbf}", QCoreApplication::translate("StatusBar", "Total file bytes")}}},
        {QCoreApplication::translate("StatusBar", "Hidden by filter"), {{"{hi}", QCoreApplication::translate("StatusBar", "Hidden items")}, {"{hf}", QCoreApplication::translate("StatusBar", "Hidden files")}, {"{hd}", QCoreApplication::translate("StatusBar", "Hidden folders")},
                                  {"{hb}", QCoreApplication::translate("StatusBar", "Hidden bytes")}, {"{hse}", QCoreApplication::translate("StatusBar", "\"Show everything\" state")}}},
        {QCoreApplication::translate("StatusBar", "Disk"), {{"{df}", QCoreApplication::translate("StatusBar", "Disk space free")}, {"{du}", QCoreApplication::translate("StatusBar", "Disk space used")}, {"{dt}", QCoreApplication::translate("StatusBar", "Disk space total")},
                      {"{pf}", QCoreApplication::translate("StatusBar", "Disk percentage free")}, {"{pu}", QCoreApplication::translate("StatusBar", "Disk percentage used")},
                      {"{dlet}", QCoreApplication::translate("StatusBar", "Current drive")}, {"{dlab}", QCoreApplication::translate("StatusBar", "Disk label")}, {"{fsys}", QCoreApplication::translate("StatusBar", "File system")},
                      {"{bg}", QCoreApplication::translate("StatusBar", "Bar graph of disk use ({bg:w=80,c1=#3080d0,c2=#d03030,warn=90})")}}},
        {QCoreApplication::translate("StatusBar", "Window"), {{"{ls}", QCoreApplication::translate("StatusBar", "Window state (SOURCE / DEST)")}, {"{vm}", QCoreApplication::translate("StatusBar", "View mode")}, {"{dir}", QCoreApplication::translate("StatusBar", "Folder path")},
                        {"{name}", QCoreApplication::translate("StatusBar", "Folder name")}, {"{dest}", QCoreApplication::translate("StatusBar", "Destination folder")}, {"{tab}", QCoreApplication::translate("StatusBar", "Tab number")},
                        {"{tabs}", QCoreApplication::translate("StatusBar", "Number of tabs")}}},
        {QCoreApplication::translate("StatusBar", "Icons"), {{"{i:dir}", QCoreApplication::translate("StatusBar", "Folder icon")}, {"{i:file}", QCoreApplication::translate("StatusBar", "File icon")}, {"{i:drive}", QCoreApplication::translate("StatusBar", "Drive icon")},
                       {"{i:filter}", QCoreApplication::translate("StatusBar", "Filter icon")}}},
        {QCoreApplication::translate("StatusBar", "Layout"), {{"{rpad}", QCoreApplication::translate("StatusBar", "Take the remaining width (sections after it go to the right)")},
                        {"{pad:25}", QCoreApplication::translate("StatusBar", "Pad to % of the total width")}, {"{width:120}", QCoreApplication::translate("StatusBar", "Set to an absolute width")},
                        {"{h!}", QCoreApplication::translate("StatusBar", "Hide section if zero")}, {"{h?}", QCoreApplication::translate("StatusBar", "Hide section if not zero")}}},
        {QCoreApplication::translate("StatusBar", "Text styles"), {{"<b></b>", QCoreApplication::translate("StatusBar", "Bold")}, {"<i></i>", QCoreApplication::translate("StatusBar", "Italic")}, {"<u></u>", QCoreApplication::translate("StatusBar", "Underline")},
                             {"<#FF0000></#>", QCoreApplication::translate("StatusBar", "Colour")}}},
    };
}

// ------------------------------------------------------------------ widget

StatusBarWidget::StatusBarWidget(QWidget* parent)
    : QWidget(parent)
{
    setObjectName("statusSections");
    auto* lay = new QHBoxLayout(this);
    // on the right as far in as the file list's scrollbar: the last section ends where the list's text ends
    lay->setContentsMargins(2, 0, FadingScrollBar::kExtent + 2, 0);
    lay->setSpacing(6);
    setDefinition(StatusCodes::defaultDefinition());
}

/// A window side's status bar: a flat QStatusBar (no size grip, no frames around its items) that holds a
/// StatusBarWidget taking all its width, returned in `*sections`. The window's sides and the preview in
/// Preferences > Status Bar are made here, so they look the same.
/// Example: `StatusBarWidget* sec; QStatusBar* bar = StatusBarWidget::makeBar(column, &sec);`
QStatusBar* StatusBarWidget::makeBar(QWidget* parent, StatusBarWidget** sections)
{
    auto* bar = new QStatusBar(parent);
    bar->setSizeGripEnabled(false);
    bar->setStyleSheet("QStatusBar::item{border:none;}");
    auto* sec = new StatusBarWidget(bar);
    // a side may get narrow: the status bar must not set its minimum width (what does not fit is cut off)
    sec->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    sec->setMinimumWidth(0);
    bar->addWidget(sec, 1);
    *sections = sec;
    return bar;
}

void StatusBarWidget::setDefinition(const QString& definition)
{
    if (definition == m_definition && !m_sections.isEmpty()) return;
    m_definition = definition;
    rebuild();
    refresh();
}

void StatusBarWidget::setInfo(const StatusInfo& info)
{
    m_info = info;
    refresh();
}

void StatusBarWidget::rebuild()
{
    auto* lay = static_cast<QHBoxLayout*>(layout());
    while (QLayoutItem* it = lay->takeAt(0)) { delete it->widget(); delete it; }
    m_sections.clear();

    bool anyRpad = false;
    for (const QString& rawLine : m_definition.split('\n')) {
        const QString line = rawLine;   // blanks at its ends are kept: they move the section's contents
        if (line.trimmed().isEmpty()) continue;
        Section sec;
        sec.box = new QWidget(this);
        auto* row = new QHBoxLayout(sec.box);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(3);
        QString text;
        // only blanks: at the start or end of the line they keep their width ("{df} {bg}   " moves the bar to
        // the left); between two pieces one blank is the usual gap and each further one adds its width
        auto flushText = [&](bool atEnd = false) {
            if (text.isEmpty()) return;
            if (text.trimmed().isEmpty()) {
                const int n = int(text.size()) - (sec.pieces.isEmpty() || atEnd ? 0 : 1);
                if (n > 0) row->addSpacing(fontMetrics().horizontalAdvance(QString(n, QLatin1Char(' '))));
                text.clear();
                return;
            }
            auto* l = new QLabel(sec.box);
            l->setTextFormat(Qt::RichText);
            row->addWidget(l);
            sec.pieces.append({Piece::Text, text, l, {}});
            text.clear();
        };
        for (const Token& t : tokenize(line)) {
            if (t.kind != Token::Code) {
                text += t.kind == Token::Style ? '<' + t.text + '>' : t.text;
                continue;
            }
            QString name, opts;
            splitCode(t.text, &name, &opts);
            if (name == "h!") { sec.hideIfZero = true; continue; }
            if (name == "h?") { sec.hideIfNonZero = true; continue; }
            if (name == "pad") { sec.padPercent = qBound(1, opts.isEmpty() ? 25 : opts.toInt(), 100); continue; }
            if (name == "rpad") { sec.rpadPercent = opts.isEmpty() ? 100 : qBound(1, opts.toInt(), 100); anyRpad = true; continue; }
            if (name == "width") { sec.fixedWidth = qMax(0, opts.toInt()); continue; }
            if (name == "i") {
                flushText();
                auto* l = new QLabel(sec.box);
                l->setPixmap(iconFor(opts.toLower(), style()));
                row->addWidget(l);
                sec.pieces.append({Piece::Icon, opts, l, {}});
                continue;
            }
            if (name == "bg") {
                flushText();
                auto* g = new BarGraph(opts, sec.box);
                row->addWidget(g);
                sec.pieces.append({Piece::Bar, {}, g, opts});
                continue;
            }
            text += '{' + t.text + '}';   // a value code: stays in the text piece
        }
        flushText(true);
        if (sec.rpadPercent < 0) row->addStretch(0);
        if (!m_sections.isEmpty()) {
            auto* sep = new QFrame(this);
            sep->setObjectName("statusSeparator");
            sep->setFixedSize(1, 14);
            sep->setAutoFillBackground(true);
            sep->setStyleSheet("background:palette(mid);");
            lay->addWidget(sep);
            sec.separator = sep;
        }
        lay->addWidget(sec.box, sec.rpadPercent > 0 ? sec.rpadPercent : 0);
        m_sections.append(sec);
    }
    if (!anyRpad) lay->addStretch(1);   // without {rpad} everything sits on the left
    applyWidths();
}

void StatusBarWidget::applyWidths()
{
    for (Section& s : m_sections) {
        if (s.fixedWidth > 0) s.box->setFixedWidth(s.fixedWidth);
        else if (s.padPercent > 0) s.box->setMinimumWidth(width() * s.padPercent / 100);
    }
}

void StatusBarWidget::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    applyWidths();
}

void StatusBarWidget::refresh()
{
    bool first = true;
    for (Section& s : m_sections) {
        QList<double> numbers;
        bool empty = true;
        for (Piece& p : s.pieces) {
            if (p.kind == Piece::Text) {
                QString plain;
                static_cast<QLabel*>(p.widget)->setText(toHtml(p.text, m_info, &numbers, &plain));
                p.widget->setProperty("plainText", plain);
                empty = empty && plain.trimmed().isEmpty();
            } else if (p.kind == Piece::Bar) {
                double pu = 0;
                m_info.value("pu", &pu);
                static_cast<BarGraph*>(p.widget)->setPercent(int(pu));
                numbers.append(m_info.diskFree >= 0 ? 1 : 0);
            }
        }
        bool zero = false, nonZero = false;
        for (double n : std::as_const(numbers)) (n == 0 ? zero : nonZero) = true;
        bool hide = (s.hideIfZero && (zero || numbers.isEmpty())) || (s.hideIfNonZero && nonZero);
        if (s.hideIfZero && empty) hide = true;
        s.box->setVisible(!hide);
        if (s.separator) s.separator->setVisible(!hide && !first);
        if (!hide) first = false;
    }
}

QStringList StatusBarWidget::visibleSectionTexts() const
{
    QStringList out;
    for (const Section& s : m_sections) {
        if (s.box->isHidden()) continue;
        QStringList parts;
        for (const Piece& p : s.pieces) {
            if (p.kind == Piece::Text) parts << p.widget->property("plainText").toString().trimmed();
            else if (p.kind == Piece::Icon) parts << "[" + p.text + "]";
            else parts << QStringLiteral("[bar %1%]").arg(static_cast<BarGraph*>(p.widget)->percent());
        }
        out << parts.join(' ');
    }
    return out;
}
