// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ProgramOutput.h"
#include "Icons.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QScrollBar>
#include <QStringDecoder>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QVBoxLayout>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace ProgramOutput {

Mode takeModifier(QString* line)
{
    const QString t = line->trimmed();
    for (const auto& [word, mode] : {std::pair{QStringLiteral("@output"), Mode::Output}, std::pair{QStringLiteral("@detach"), Mode::Detach}}) {
        if (t.startsWith(word, Qt::CaseInsensitive) && (t.size() == word.size() || t.at(word.size()).isSpace())) {
            *line = t.mid(word.size()).trimmed();
            return mode;
        }
    }
    return Mode::Auto;
}

bool isConsoleProgram(const QString& program)
{
#ifdef Q_OS_WIN
    const QString suffix = QFileInfo(program).suffix().toLower();
    if (suffix == QLatin1String("bat") || suffix == QLatin1String("cmd") || suffix == QLatin1String("com")) return true;
    // an .exe: the "Subsystem" field of its PE header (2 = window of its own, 3 = console)
    QFile f(program);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray dos = f.read(64);
    if (dos.size() < 64 || !dos.startsWith("MZ")) return false;
    const quint32 peAt = quint8(dos[60]) | quint8(dos[61]) << 8 | quint8(dos[62]) << 16 | quint32(quint8(dos[63])) << 24;
    if (!f.seek(peAt)) return false;
    const QByteArray pe = f.read(24 + 70);   // signature, file header, optional header up to Subsystem
    if (pe.size() < 24 + 70 || !pe.startsWith(QByteArray("PE\0\0", 4))) return false;
    const int subsystem = quint8(pe[24 + 68]) | quint8(pe[24 + 69]) << 8;
    return subsystem == 3;
#else
    Q_UNUSED(program);
    return false;
#endif
}

void run(const QString& program, const QStringList& args, const QString& dir)
{
    ProgramOutputWindow* w = ProgramOutputWindow::instance();
    w->start(program, args, dir);
    if (w->isMinimized()) w->showNormal();
    w->show();
    w->raise();
    w->activateWindow();
}

QString text()
{
    ProgramOutputWindow* w = ProgramOutputWindow::instance(false);
    return w ? w->text() : QString();
}

bool running()
{
    ProgramOutputWindow* w = ProgramOutputWindow::instance(false);
    return w && w->runningCount() > 0;
}

} // namespace ProgramOutput

// One line of a program's output: UTF-8 if it is valid UTF-8, else the console's code page (Windows),
// the local 8-bit encoding elsewhere.
static QString decodeLine(const QByteArray& bytes)
{
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString s = utf8.decode(bytes);
    if (!utf8.hasError()) return s;
#ifdef Q_OS_WIN
    const int n = MultiByteToWideChar(CP_OEMCP, 0, bytes.constData(), int(bytes.size()), nullptr, 0);
    QString out(n, Qt::Uninitialized);
    MultiByteToWideChar(CP_OEMCP, 0, bytes.constData(), int(bytes.size()), reinterpret_cast<wchar_t*>(out.data()), n);
    return out;
#else
    return QString::fromLocal8Bit(bytes);
#endif
}

static QPointer<ProgramOutputWindow> g_window;

ProgramOutputWindow* ProgramOutputWindow::instance(bool create)
{
    if (!g_window && create) g_window = new ProgramOutputWindow;
    return g_window;
}

ProgramOutputWindow::ProgramOutputWindow(QWidget* parent)
    : QWidget(parent, Qt::Window)
{
    setObjectName("programOutput");
    setWindowTitle(tr("Program Output"));
    setWindowIcon(Icons::get(QStringLiteral("utilities-terminal")));
    resize(720, 420);
    auto* lay = new QVBoxLayout(this);
    m_text = new QPlainTextEdit;
    m_text->setObjectName("programOutputText");
    m_text->setReadOnly(true);
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_text->setMaximumBlockCount(20000);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    lay->addWidget(m_text, 1);
    auto* buttons = new QHBoxLayout;
    m_stop = new QPushButton(tr("Stop"));
    m_stop->setObjectName("programOutputStop");
    m_stop->setToolTip(tr("End the programs that are still running"));
    auto* clear = new QPushButton(tr("Clear"));
    clear->setObjectName("programOutputClear");
    auto* close = new QPushButton(tr("Close"));
    close->setObjectName("programOutputClose");
    buttons->addWidget(m_stop);
    buttons->addWidget(clear);
    buttons->addStretch(1);
    buttons->addWidget(close);
    lay->addLayout(buttons);
    connect(m_stop, &QPushButton::clicked, this, [this] {
        for (QProcess* p : std::as_const(m_running)) {
            p->setProperty("stopped", true);
            p->kill();
        }
    });
    connect(clear, &QPushButton::clicked, m_text, &QPlainTextEdit::clear);
    connect(close, &QPushButton::clicked, this, &QWidget::close);   // hidden only: programs go on
    updateButtons();
}

QString ProgramOutputWindow::text() const { return m_text->toPlainText(); }
int ProgramOutputWindow::runningCount() const { return int(m_running.size()); }

void ProgramOutputWindow::updateButtons() { m_stop->setEnabled(!m_running.isEmpty()); }

void ProgramOutputWindow::append(const QString& text, Kind kind)
{
    QTextCharFormat f;
    switch (kind) {
    case Header: f.setFontWeight(QFont::Bold); break;
    case Err: f.setForeground(QColor(0xc0, 0x39, 0x2b)); break;
    case Footer: f.setForeground(palette().color(QPalette::PlaceholderText)); f.setFontItalic(true); break;
    case Out: break;
    }
    QScrollBar* bar = m_text->verticalScrollBar();
    const bool atEnd = bar->value() >= bar->maximum() - 2;
    QTextCursor c(m_text->document());
    c.movePosition(QTextCursor::End);
    if (!m_text->document()->isEmpty()) c.insertBlock();
    c.insertText(text, f);
    if (atEnd) bar->setValue(bar->maximum());   // follow the output unless scrolled up
}

// whole lines only; the rest waits for more (or the end)
void ProgramOutputWindow::readFrom(QProcess* p, bool err)
{
    const char* key = err ? "errBuf" : "outBuf";
    QByteArray buf = p->property(key).toByteArray() + (err ? p->readAllStandardError() : p->readAllStandardOutput());
    qsizetype nl;
    while ((nl = buf.indexOf('\n')) >= 0) {
        QByteArray line = buf.left(nl);
        buf.remove(0, nl + 1);
        if (line.endsWith('\r')) line.chop(1);
        append(decodeLine(line), err ? Err : Out);
    }
    p->setProperty(key, buf);
}

void ProgramOutputWindow::start(const QString& program, const QStringList& args, const QString& dir)
{
    QStringList shown{QDir::toNativeSeparators(program)};
    for (const QString& a : args) shown << (a.contains(u' ') || a.isEmpty() ? u'"' + a + u'"' : a);
    append(QStringLiteral("▶ %1   [%2]").arg(shown.join(u' '), QDir::toNativeSeparators(dir)), Header);

    auto* p = new QProcess(this);
    p->setProgram(program);
    p->setArguments(args);
    p->setWorkingDirectory(dir);
#ifdef Q_OS_WIN
    p->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) { a->flags |= CREATE_NO_WINDOW; });
#endif
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] { readFrom(p, false); });
    connect(p, &QProcess::readyReadStandardError, this, [this, p] { readFrom(p, true); });
    auto done = [this, p](const QString& footer) {
        if (!m_running.contains(p)) return;
        readFrom(p, false);
        readFrom(p, true);
        for (const char* key : {"outBuf", "errBuf"}) {   // a last line without its line break
            const QByteArray rest = p->property(key).toByteArray();
            if (!rest.isEmpty()) append(decodeLine(rest), qstrcmp(key, "errBuf") == 0 ? Err : Out);
        }
        append(footer, Footer);
        m_running.removeAll(p);
        updateButtons();
        p->deleteLater();
    };
    connect(p, &QProcess::finished, this, [p, done](int code, QProcess::ExitStatus status) {
        if (p->property("stopped").toBool()) done(tr("■ Stopped"));
        else if (status == QProcess::CrashExit) done(tr("■ Ended abnormally"));
        else done(tr("■ Finished (exit code %1)").arg(code));
    });
    connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) done(tr("■ Could not start: %1").arg(p->errorString()));
    });
    m_running << p;
    updateButtons();
    p->start();
    p->closeWriteChannel();   // no input: a program that asks for some gets end of file
}
