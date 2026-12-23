// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "JobPanel.h"
#include "ElidedLabel.h"
#include "Icons.h"
#include "Job.h"
#include "JobQueue.h"

#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QScrollArea>
#include <QStyle>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QVBoxLayout>

/// A progress bar of two parts in one box, with words over it: the top half shows one part (the file being
/// copied), the bottom half another (the whole job), each in thousandths; -1 switches a part off, and the
/// other one then fills the whole height. It draws itself, as a box as high as the text: styles that draw a
/// thin bar (Windows 11) would cross the words out. Used for JobRow's bar.
JobBar::JobBar(QWidget* parent) : QWidget(parent) {}

/// Sets both parts and the words at once, in thousandths (0 to 1000; -1: the part is off).
/// Examples: bar->setParts(250, 600, "Running 60%") (a file a quarter done, the job 60 %);
/// bar->setParts(-1, 1000, "Done") (the job alone, full height); bar->setParts(-1, -1, "Scanning...") (words only)
void JobBar::setParts(int top, int bottom, const QString& text)
{
    if (top == m_top && bottom == m_bottom && text == m_text) return;
    m_top = top;
    m_bottom = bottom;
    m_text = text;
    update();
}

/// As wide as asked by the layout (JobRow fixes its size); as high as a line of text.
QSize JobBar::sizeHint() const
{
    return {100, qMax(14, fontMetrics().height() + 2)};
}

/// Draws the box, the parts that are on (one: the whole height; two: the top and the bottom half, with a
/// hairline between them), then the words centred over it.
void JobBar::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath shape;
    shape.addRoundedRect(box, 3, 3);
    p.setPen(palette().color(QPalette::Mid));
    p.setBrush(palette().color(QPalette::Base));
    p.drawPath(shape);

    QColor fill = palette().color(QPalette::Highlight);
    fill.setAlpha(110);   // light enough for the words over it, in light and dark colours
    p.setClipPath(shape);
    const auto part = [&](int permille, double top, double height) {
        if (permille >= 0)
            p.fillRect(QRectF(box.left(), top, box.width() * qBound(0, permille, 1000) / 1000.0, height), fill);
    };
    if (m_top >= 0 && m_bottom >= 0) {
        const double half = box.height() / 2;
        part(m_top, box.top(), half);
        part(m_bottom, box.top() + half, half);
        QColor line = palette().color(QPalette::Mid);
        line.setAlpha(120);
        p.fillRect(QRectF(box.left(), box.top() + half - 0.5, box.width(), 1), line);
    } else {
        part(m_top >= 0 ? m_top : m_bottom, box.top(), box.height());
    }
    p.setClipping(false);
    p.setPen(palette().color(QPalette::Text));
    p.drawText(rect(), Qt::AlignCenter, m_text);
}

/// One job in one line, like a row of a table: what it does ("Copy", bold), what it works on and where to
/// (Job::route, cut in the middle when long), the job's bar with its state written over it ("Running 17%",
/// "Done", ...) and, for jobs of many files, the file being copied in its top half, then Cancel (an X)
/// or Details (a warning sign) in one place right after the bar. The bars follow the text: its column is as wide as the panel says
/// (setTextColumn, the longest text of all rows), so the rows line up and the rest of the line stays free.
JobRow::JobRow(Job* job, QWidget* parent)
    : QFrame(parent), m_job(job)
{
    auto* line = new QHBoxLayout(this);
    line->setContentsMargins(4, 0, 4, 0);
    line->setSpacing(8);
    const int barHeight = qMax(14, fontMetrics().height() + 2);

    m_action = new QLabel(job->verb(), this);
    m_action->setObjectName("jobAction");
    m_action->setStyleSheet("font-weight:bold;");
    QFont bold = font();
    bold.setBold(true);
    m_action->setFixedWidth(verbWidth(QFontMetrics(bold)));
    line->addWidget(m_action);

    m_text = new ElidedLabel(QString(), Qt::ElideMiddle, this);   // the target's end and the extension stay
    m_text->setObjectName("jobRoute");
    line->addWidget(m_text, 1);

    m_bar = new JobBar(this);
    m_bar->setObjectName("jobBar");
    m_bar->setFixedSize(stateWidth(fontMetrics()), barHeight);
    line->addWidget(m_bar);

    // Cancel (an X) while it runs, Details (a warning sign) after errors: small square icons in one place
    m_cancel = new QToolButton(this);
    m_cancel->setObjectName("jobCancel");
    QIcon x = Icons::get("window-close");
    m_cancel->setIcon(x.isNull() ? style()->standardIcon(QStyle::SP_DialogCancelButton) : x);
    m_cancel->setToolTip(tr("Cancel"));
    connect(m_cancel, &QToolButton::clicked, job, &Job::cancel);
    m_details = new QToolButton(this);
    m_details->setObjectName("jobDetails");
    m_details->setIcon(style()->standardIcon(QStyle::SP_MessageBoxWarning));
    m_details->setToolTip(tr("Details"));
    connect(m_details, &QToolButton::clicked, this, [this] {
        QMessageBox::information(this, tr("Errors"), m_job->errors().join('\n'));
    });
    auto* buttons = new QWidget(this);
    auto* both = new QHBoxLayout(buttons);
    both->setContentsMargins(0, 0, 0, 0);
    for (QToolButton* b : {m_cancel, m_details}) {
        b->setFixedSize(barHeight, barHeight);   // no taller than the bars: the line stays one text line high
        b->setIconSize(QSize(barHeight - 4, barHeight - 4));
        b->setAutoRaise(true);
        both->addWidget(b);
    }
    buttons->setFixedWidth(barHeight);   // only one of them shows: the other does not take room
    line->addWidget(buttons);
    line->addStretch(0);   // the room the text column does not take: at the end of the line

    connect(job, &Job::changed, this, &JobRow::refresh);
    connect(job, &Job::finished, this, &JobRow::refresh);
    refresh();
}

bool JobRow::isFinished() const { return m_job->isFinished(); }

/// The width the text column needs for this row's text whole (JobPanel::fitColumn).
int JobRow::textWidth() const { return m_text->fullWidth(); }

/// The text column is at most `width` pixels wide (less when the line is narrower); the same for every row,
/// so the bars line up. Set by JobPanel::fitColumn.
void JobRow::setTextColumn(int width)
{
    m_text->setMaximumWidth(qMax(1, width));
}

/// The width of the action column: the widest of the verbs, so that every row's column is the same.
int JobRow::verbWidth(const QFontMetrics& fm)
{
    int w = 0;
    for (const Job::Type t : {Job::Copy, Job::Move, Job::Delete})
        for (const bool trash : {false, true})   // Copy and Move twice: no matter
            w = qMax(w, fm.horizontalAdvance(Job::verb(t, trash)));
    return w + 2;
}

/// The width of the job's bar: room for the widest of the words written over it.
int JobRow::stateWidth(const QFontMetrics& fm)
{
    int w = 0;
    for (const QString& s : {stateText(Job::Queued, 0, 0), stateText(Job::Scanning, 0, 0), stateText(Job::Running, 100, 0),
                             stateText(Job::Done, 100, 0), stateText(Job::Cancelled, 100, 0), stateText(Job::Failed, 100, 999)})
        w = qMax(w, fm.horizontalAdvance(s));
    return qMax(100, w + 16);
}

/// The words over the job's bar for a state: "Queued", "Scanning…", "Running 17%", "Done", "Cancelled 40%",
/// "3 errors". Used by refresh and stateWidth.
QString JobRow::stateText(int state, int percent, int errors)
{
    const QString p = QStringLiteral(" %1%").arg(percent);
    switch (state) {
    case Job::Queued:    return tr("Queued");
    case Job::Scanning:  return tr("Scanning\u2026");
    case Job::Running:   return tr("Running") + p;
    case Job::Done:      return tr("Done");
    case Job::Failed:    return tr("%n error(s)", nullptr, errors);
    case Job::Cancelled: return tr("Cancelled") + p;
    }
    return {};
}

/// Shows the job's state: the text (Job::route), the bars and the words over the job's bar, the buttons.
/// Tells the panel when the text needs another width (textChanged).
void JobRow::refresh()
{
    const qint64 done = m_job->done(), total = m_job->total();
    const int permille = total > 0 ? int(qMin<qint64>(1000, done * 1000 / total)) : 0;
    const int nerr = m_job->errors().size();
    const Job::State state = m_job->state();

    const QString before = m_text->fullText();
    m_text->setFullText(m_job->route());
    m_text->setToolTip(m_job->title());
    // the top half: the file being copied, while copying or moving more than one file; the bottom half: the
    // whole job (nothing while scanning: the total is not known yet)
    const qint64 fileSize = m_job->fileSize();
    const bool showFile = state == Job::Running && m_job->type() != Job::Delete && m_job->manyFiles() && fileSize > 0;
    const int file = showFile ? int(qMin<qint64>(1000, m_job->fileDone() * 1000 / fileSize)) : -1;
    const int whole = state == Job::Scanning ? -1 : state == Job::Done ? 1000 : state == Job::Queued ? 0 : permille;
    m_bar->setParts(file, whole, stateText(state, permille / 10, nerr));
    m_bar->setToolTip(m_job->manyFiles() && m_job->type() != Job::Delete
                          ? tr("Top: the file being copied; bottom: the whole job") : QString());
    m_cancel->setVisible(!m_job->isFinished());
    m_details->setVisible(m_job->isFinished() && nerr > 0);
    if (m_text->fullText() != before) emit textChanged();
}

JobPanel::JobPanel(QWidget* parent)
    : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(2, 1, 2, 1);
    // Clear finished: no room of its own here; the window shows it as a button in the dock's title bar
    m_clear = new QAction(Icons::get("edit-clear"), tr("Clear finished"), this);
    m_clear->setObjectName("clearFinished");
    m_clear->setEnabled(false);

    // the rows scroll: a long queue must not stretch the window
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName("jobScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* inner = new QWidget;
    auto* innerLayout = new QVBoxLayout(inner);
    innerLayout->setContentsMargins(0, 0, 0, 0);
    m_rows = new QVBoxLayout;
    m_rows->setSpacing(1);
    innerLayout->addLayout(m_rows);
    m_more = new QLabel(inner);
    m_more->setObjectName("jobsMore");
    m_more->hide();
    innerLayout->addWidget(m_more);
    innerLayout->addStretch(1);
    scroll->setWidget(inner);
    root->addWidget(scroll, 1);

    connect(m_clear, &QAction::triggered, this, [this] {
        for (JobRow* r : rows())
            if (r->isFinished()) delete r;
        trim();
        fitColumn(true);
    });
    connect(&JobQueue::instance(), &JobQueue::jobAdded, this, &JobPanel::addRow);
    connect(&JobQueue::instance(), &JobQueue::displayChanged, this, &JobPanel::trim);
    for (Job* j : JobQueue::instance().jobs())
        if (!j->isFinished()) addRow(j);
}

/// The panel's natural size: as high as one job line (the first row's own height; without rows, the height
/// of a progress bar, which sets a line's height), so that the Jobs dock opens small (Window::showJobs). More rows scroll, or
/// show when the dock is made taller.
QSize JobPanel::sizeHint() const
{
    const QList<JobRow*> all = rows();
    const int row = all.isEmpty() ? qMax(14, fontMetrics().height() + 2) : all.first()->sizeHint().height();
    const QMargins m = layout()->contentsMargins();
    return {QWidget::sizeHint().width(), row + m.top() + m.bottom()};
}

/// Makes the text column as wide as the longest text of the rows so far (it grows, so the bars do not jump
/// back and forth from file to file) and gives it to every row, so their bars line up. `fresh`: measure
/// again from the rows there are (after Clear finished). Called when a row's text changes (JobRow::textChanged).
void JobPanel::fitColumn(bool fresh)
{
    const QList<JobRow*> all = rows();
    if (fresh) m_column = 0;
    for (JobRow* r : all) m_column = qMax(m_column, r->textWidth());
    for (JobRow* r : all) r->setTextColumn(m_column);
}

void JobPanel::addRow(Job* job)
{
    auto* row = new JobRow(job, m_rows->parentWidget());
    m_rows->addWidget(row);
    connect(row, &JobRow::textChanged, this, [this] { fitColumn(false); });
    fitColumn(false);
    connect(job, &Job::finished, this, &JobPanel::trim, Qt::QueuedConnection);
    trim();
}

QList<JobRow*> JobPanel::rows() const
{
    QList<JobRow*> out;
    for (int i = 0; i < m_rows->count(); ++i)
        if (auto* r = qobject_cast<JobRow*>(m_rows->itemAt(i)->widget())) out << r;
    return out;
}

int JobPanel::shownRows() const
{
    int n = 0;
    for (JobRow* r : rows()) n += r->isVisibleTo(const_cast<JobPanel*>(this)) ? 1 : 0;
    return n;
}

void JobPanel::trim()
{
    const int max = JobQueue::instance().maxShown();
    QList<JobRow*> all = rows();
    for (int i = 0; i < all.size() && all.size() > max;) {   // oldest finished first
        if (all[i]->isFinished()) { delete all.takeAt(i); continue; }
        ++i;
    }
    int hidden = 0;
    for (int i = 0; i < all.size(); ++i) {
        all[i]->setVisible(i < max);
        if (i >= max) ++hidden;
    }
    m_more->setText(tr("%n more job(s) waiting", nullptr, hidden));
    m_more->setVisible(hidden > 0);
    m_clear->setEnabled(std::any_of(all.cbegin(), all.cend(), [](JobRow* r) { return r->isFinished(); }));
}
