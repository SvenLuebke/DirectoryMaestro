// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ComparePanel.h"
#include "Archive.h"
#include "Async.h"
#include "Job.h"
#include "JobQueue.h"
#include "Window.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QToolButton>
#include <QVBoxLayout>

using namespace FolderCompare;

/// The panel of `window` (Window::showCompare puts it in the dock with Find), empty until setFolders. No list
/// of its own: the file lists show the result (their Compare column), and the Show buttons choose which items
/// they list. Copies go through the job queue (shown in the window's Jobs panel).
ComparePanel::ComparePanel(Window* window, QWidget* parent)
    : QWidget(parent), m_window(window)
{
    setObjectName(QStringLiteral("comparePanel"));

    // the frames (Options, Summary, Show): a line with the title in it; the Show buttons as chips: outlined,
    // filled with the highlight colour while on (light and dark)
    setStyleSheet(QStringLiteral(
        "QGroupBox#compareBox{border:1px solid palette(mid);border-radius:4px;margin-top:0.7em;padding-top:0.3em;}"
        "QGroupBox#compareBox::title{subcontrol-origin:margin;left:8px;padding:0 3px;}"
        "QToolButton[compareChip=\"true\"]{border:1px solid palette(mid);border-radius:8px;padding:0 8px;"
        "background:palette(base);color:palette(text);}"
        "QToolButton[compareChip=\"true\"]:hover{border-color:palette(highlight);}"
        "QToolButton[compareChip=\"true\"]:checked{background:palette(highlight);color:palette(highlighted-text);"
        "border-color:palette(highlight);}"));

    // left: how to compare and copy, below it what is going on (in the Options frame); then the table of what will be copied, which
    // items the file lists show, and the actions (Compare Again, Synchronize) at the bottom on the right
    auto* lay = new QGridLayout(this);
    lay->setContentsMargins(10, 10, 10, 10);   // room between the panel's edge and the frames
    m_deep = new QCheckBox(tr("&Subfolders"), this);
    m_deep->setChecked(true);
    m_contents = new QCheckBox(tr("Compare c&ontents"), this);
    m_contents->setObjectName(QStringLiteral("compareContents"));
    m_direction = new QComboBox(this);
    m_direction->addItem(tr("Both ways"));
    m_direction->addItem(tr("Left to right"));
    m_direction->addItem(tr("Right to left"));
    m_direction->setToolTip(tr("What is copied unless you choose otherwise: new files and newer versions"));
    m_again = new QPushButton(tr("Compare &Again"), this);
    m_sync = new QPushButton(tr("S&ynchronize"), this);
    m_sync->setDefault(true);   // the main button: tinted with the highlight colour (RoundButtonStyle)
    m_sync->setToolTip(tr("Copies the items with an arrow in the Copy column; files with the same name are replaced"));
    // the options, the table and the Show buttons each in a frame of just a line (no colour of its own), the
    // title in the line; all of the same height, so their lines meet
    auto lineFrame = [this](const QString& title) {
        auto* f = new QGroupBox(title, this);
        f->setObjectName(QStringLiteral("compareBox"));
        return f;
    };
    auto* how = new QHBoxLayout;
    how->addWidget(m_deep);
    how->addWidget(m_contents);
    how->addWidget(new QLabel(tr("Copy:"), this));
    how->addWidget(m_direction);
    how->addStretch();
    // which items the file lists show: what is copied, and below it the rest
    const struct { int flag; const char* text; const char* tip; const char* name; bool on; int row, col; } kinds[4] = {
        {ShowToRight, QT_TR_NOOP("Copy \u2192"), QT_TR_NOOP("Show the items copied to the right"), "compareShowToRight", true, 0, 1},
        {ShowToLeft, QT_TR_NOOP("\u2190 Copy"), QT_TR_NOOP("Show the items copied to the left"), "compareShowToLeft", true, 0, 2},
        {ShowSame, QT_TR_NOOP("Same"), QT_TR_NOOP("Show the items that are the same on both sides"), "compareShowSame", false, 1, 1},
        {ShowDifferent, QT_TR_NOOP("Different"), QT_TR_NOOP("Show the items whose files differ on both sides"), "compareShowDifferent", true, 1, 2},
    };
    m_summary = new QLabel(this);
    m_summary->setObjectName(QStringLiteral("compareSummary"));
    QGroupBox* options = lineFrame(tr("Options"));
    auto* left = new QVBoxLayout(options);   // the options at the top, what is going on at the bottom
    left->setContentsMargins(8, 4, 8, 6);
    left->addLayout(how);
    left->addStretch();
    left->addWidget(m_summary);
    lay->addWidget(options, 0, 0);
    // what Synchronize will copy, laid out as a table of labels: a bold header row, a line under it and one after
    // the type column; each label as large as its text. Grid: rows 0 header, 1 line, 2-3 files and folders;
    // columns 0 type, 1 line, 2-3 the counts.
    QGroupBox* table = lineFrame(tr("Summary"));
    auto* cells = new QGridLayout(table);
    cells->setContentsMargins(6, 2, 6, 4);
    cells->setHorizontalSpacing(10);
    cells->setVerticalSpacing(2);
    auto cell = [table, cells](const QString& text, int row, int col) {
        auto* l = new QLabel(text, table);
        l->setAlignment((col == 0 ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter);
        if (row == 0) {
            QFont f = l->font();
            f.setBold(true);
            l->setFont(f);
        }
        cells->addWidget(l, row, col);
        return l;
    };
    auto line = [table](QFrame::Shape shape) {
        auto* f = new QFrame(table);
        f->setFrameShape(shape);
        f->setFrameShadow(QFrame::Sunken);
        return f;
    };
    const QStringList heads{tr("Type"), tr("Copy to right"), tr("Copy to left")};
    const QStringList types{tr("Files"), tr("Folders")};
    for (int c = 0; c < 3; ++c) cell(heads.at(c), 0, c == 0 ? 0 : c + 1);
    cells->addWidget(line(QFrame::HLine), 1, 0, 1, 4);
    cells->addWidget(line(QFrame::VLine), 0, 1, 4, 1);
    for (int r = 0; r < 2; ++r) {
        cell(types.at(r), r + 2, 0);
        for (int c = 0; c < 2; ++c) {
            m_counts[r][c] = cell(QString(), r + 2, c + 2);
            m_counts[r][c]->setObjectName(QStringLiteral("compareCount%1%2").arg(r).arg(c));
        }
        cells->setRowStretch(r + 2, 1);   // the rows share the frame's height
    }
    lay->setColumnMinimumWidth(1, 24);   // gaps between the frames, and before the actions
    lay->addWidget(table, 0, 2);
    QGroupBox* group = lineFrame(tr("Show"));
    auto* toggles = new QGridLayout(group);
    toggles->setContentsMargins(8, 4, 8, 6);
    toggles->setSpacing(6);
    for (int i = 0; i < 4; ++i) {
        m_show[i] = new QToolButton(group);
        m_show[i]->setObjectName(QLatin1String(kinds[i].name));
        m_show[i]->setText(tr(kinds[i].text));
        m_show[i]->setToolTip(tr(kinds[i].tip));
        m_show[i]->setCheckable(true);
        m_show[i]->setChecked(kinds[i].on);
        m_show[i]->setProperty("showFlag", kinds[i].flag);
        connect(m_show[i], &QToolButton::toggled, this, &ComparePanel::updateSummary);   // the lists follow
        m_show[i]->setProperty("compareChip", true);
        m_show[i]->setCursor(Qt::PointingHandCursor);
        toggles->addWidget(m_show[i], kinds[i].row, kinds[i].col);
    }
    lay->setColumnMinimumWidth(3, 24);
    lay->addWidget(group, 0, 4);
    lay->setColumnMinimumWidth(5, 24);
    auto* actions = new QVBoxLayout;     // the actions, one above the other, at the bottom edge of the frames
    actions->addStretch();
    actions->addWidget(m_again);
    actions->addWidget(m_sync);
    lay->addLayout(actions, 0, 6);
    lay->setColumnStretch(0, 1);
    lay->setRowStretch(1, 1);

    connect(m_again, &QPushButton::clicked, this, &ComparePanel::compare);
    connect(m_sync, &QPushButton::clicked, this, [this] { synchronize(); });
    connect(m_deep, &QCheckBox::toggled, this, &ComparePanel::compare);
    connect(m_contents, &QCheckBox::toggled, this, &ComparePanel::compare);
    connect(m_direction, &QComboBox::currentIndexChanged, this, [this] {
        for (Row& row : m_rows) row.action = defaultAction(row.state, direction());
        updateSummary();
    });
    connect(FolderCompare::notifier(), &FolderCompare::Notifier::actionRequested, this,
            [this](const QObject* owner, const QStringList& paths, const QString& clicked) {
                if (owner == this) choose(paths, clicked);   // a box in a file list's Copy column
            });
    updateSummary();
}

/// Compares `left` and `right` (any kind: local, `sftp://`, archives) right away, instead of what the panel
/// showed. Window::showCompare (Tools > Compare Folders, CmdRun::FileCompareFolders).
void ComparePanel::setFolders(const QString& left, const QString& right)
{
    m_left = left;
    m_right = right;
    m_leftWritable = FolderCompare::writable(left);
    m_rightWritable = FolderCompare::writable(right);
    const bool local = FolderCompare::canCompareContents(left, right);
    m_contents->setEnabled(local);
    m_contents->setToolTip(local ? tr("Files of the same size are compared byte by byte (slower)")
                                 : tr("Only for local folders: files on a server or in an archive would have to be fetched first"));
    compare();
}

/// Empties the panel (its dock was closed): a comparison still running is stopped, and the file lists no
/// longer show its result.
void ComparePanel::clear()
{
    if (m_cancel) *m_cancel = true;
    ++m_generation;
    m_comparing = false;
    m_left.clear();
    m_right.clear();
    m_rows.clear();
    m_error.clear();
    updateSummary();
}

/// Stops a comparison that still runs (its result is dropped); the file lists no longer show it.
ComparePanel::~ComparePanel()
{
    if (m_cancel) *m_cancel = true;
    FolderCompare::withdraw(this);
}

/// Compares the folders (again) on a worker thread (FolderCompare::compare); the file lists show it when it is
/// done, and compared() is sent. An earlier comparison still running is stopped. Every row starts with the
/// action the Copy setting gives it (FolderCompare::defaultAction). Also after Synchronize's jobs are done.
void ComparePanel::compare()
{
    if (m_left.isEmpty() || m_right.isEmpty()) return;
    if (m_cancel) *m_cancel = true;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_cancel = cancel;
    const int gen = ++m_generation;
    m_comparing = true;
    m_rows.clear();
    m_error.clear();
    updateSummary();
    const QString left = m_left, right = m_right;
    const bool deep = m_deep->isChecked();
    const bool contents = m_contents->isChecked() && m_contents->isEnabled();
    Async::run(this, [left, right, deep, cancel, contents] {
        return FolderCompare::compare(left, right, deep, [cancel] { return cancel->load(); }, contents);
    }, [this, gen, deep](FolderCompare::Result res) {
        if (gen != m_generation) return;   // a newer comparison runs
        m_comparing = false;
        m_comparedDeep = deep;
        m_error = res.error;
        m_unreadable = res.unreadable;
        m_rows = res.rows;
        for (Row& row : m_rows) row.action = defaultAction(row.state, direction());
        updateSummary();
        emit compared();
    });
}

/// The Copy setting: both ways (0), left to right (1), right to left (2).
FolderCompare::Direction ComparePanel::direction() const
{
    switch (m_direction->currentIndex()) {
    case 1:  return Direction::ToRight;
    case 2:  return Direction::ToLeft;
    default: return Direction::Both;
    }
}

/// Sets the Copy setting (as choosing it does): every row gets the action it gives.
void ComparePanel::setDirection(FolderCompare::Direction d)
{
    m_direction->setCurrentIndex(d == Direction::ToRight ? 1 : d == Direction::ToLeft ? 2 : 0);
}

/// Subfolders on or off (as clicking the box does): compares again.
void ComparePanel::setDeep(bool deep)
{
    m_deep->setChecked(deep);
}

/// Which items the file lists show (FolderCompare::Show flags), as the Show buttons say.
int ComparePanel::shown() const
{
    int show = 0;
    for (const QToolButton* b : m_show)
        if (b->isChecked()) show |= b->property("showFlag").toInt();
    return show;
}

/// Sets the Show buttons (as clicking them does) to `show` (FolderCompare::Show flags); the file lists follow.
/// Example: panel->setShown(FolderCompare::ShowSame | FolderCompare::ShowDifferent)
void ComparePanel::setShown(int show)
{
    for (QToolButton* b : m_show) b->setChecked(show & b->property("showFlag").toInt());
}

/// A click on the box of `clicked` in a file list's Copy column (FilePane::compareBoxClick): the box says
/// whether Synchronize copies the item from the side it is on to the other one, so a click switches that on or
/// off; switched on, the same file on the other side is no longer copied (one row, one action). The rows of the
/// other `paths` (the selection) get the same where they allow it (FolderCompare::allows: nothing is copied
/// into an archive, a file never replaces a folder). An item inside a folder on one side only stands for that
/// folder. Returns how many rows changed.
int ComparePanel::choose(const QStringList& paths, const QString& clicked)
{
    int side = 0;
    const int at = FolderCompare::rowIndex(this, clicked, &side);
    if (at < 0 || m_comparing || m_jobsLeft > 0) return 0;
    const Action from = side == 0 ? Action::ToRight : Action::ToLeft;
    const Action next = m_rows.at(at).action == from ? Action::None : from;
    if (!allows(m_rows.at(at), next, m_leftWritable, m_rightWritable)) return 0;
    QSet<int> rows{at};
    for (const QString& p : paths)
        if (const int i = FolderCompare::rowIndex(this, p); i >= 0) rows.insert(i);
    int changed = 0;
    for (int i : std::as_const(rows)) {
        if (m_rows.at(i).action == next || !allows(m_rows.at(i), next, m_leftWritable, m_rightWritable)) continue;
        m_rows[i].action = next;
        ++changed;
    }
    if (changed > 0) updateSummary();
    return changed;
}

/// The line under the options: what is going on (comparing, copying, an error, folders not read); empty when idle.
QString ComparePanel::summary() const
{
    return m_summary->text();
}

/// Updates the line beside the buttons and enables the buttons that can do something now. The rows as they are
/// now (with their actions) go to the file lists' Compare column (FolderCompare::publish); while comparing,
/// after an error and without folders the column shows nothing.
void ComparePanel::updateSummary()
{
    int right = 0, left = 0;
    int counts[2][2] = {};   // [files, folders][to the right, to the left]
    for (const Row& row : std::as_const(m_rows)) {
        if (row.action == Action::None) continue;
        const bool toRight = row.action == Action::ToRight;
        ++(toRight ? right : left);
        ++counts[(toRight ? row.left : row.right).isDir ? 1 : 0][toRight ? 0 : 1];
    }
    const bool known = !m_left.isEmpty() && !m_comparing && m_error.isEmpty();
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 2; ++c) m_counts[r][c]->setText(known ? QString::number(counts[r][c]) : QString());
    // what is going on; the details are in the file lists
    QString text;
    if (m_left.isEmpty()) text.clear();
    else if (m_comparing) text = tr("Comparing\u2026");
    else if (!m_error.isEmpty()) text = tr("Cannot compare: %1").arg(m_error);
    else if (m_jobsLeft > 0) text = tr("Copying\u2026");
    if (!m_comparing && m_unreadable > 0) text += (text.isEmpty() ? QString() : QStringLiteral(" ")) + tr("Folders not read: %1").arg(m_unreadable);
    m_summary->setText(text);
    const bool idle = !m_comparing && m_jobsLeft == 0;
    m_sync->setEnabled(idle && right + left > 0);
    m_again->setEnabled(m_jobsLeft == 0 && !m_left.isEmpty());
    if (!m_comparing && m_error.isEmpty() && !m_left.isEmpty())
        FolderCompare::publish(this, m_left, m_right, m_rows, m_comparedDeep, shown());
    else
        FolderCompare::withdraw(this);
}

/// Synchronize: copies every row with an arrow to that side (FolderCompare::jobs: one copy job per direction,
/// in the job queue, replacing what is there). `ask`: confirm first. When the jobs are done the folders are
/// compared again. Returns how many jobs were started (0: nothing to do, or not confirmed).
int ComparePanel::synchronize(bool ask)
{
    int right = 0, left = 0;
    for (const Row& row : std::as_const(m_rows)) {
        if (row.action == Action::ToRight) ++right;
        if (row.action == Action::ToLeft) ++left;
    }
    if (right + left == 0 || m_comparing || m_jobsLeft > 0) return 0;
    if (ask && QMessageBox::question(this, tr("Synchronize"),
                                     tr("To be copied to the right: %1\nTo be copied to the left: %2\n\n"
                                        "Files there with the same name are replaced.").arg(right).arg(left))
                   != QMessageBox::Yes)
        return 0;
    const QList<Job*> jobs = FolderCompare::jobs(m_rows, m_left, m_right);
    m_jobsLeft = int(jobs.size());
    for (Job* job : jobs) {
        connect(job, &Job::finished, this, [this] {
            if (--m_jobsLeft == 0) compare();
            else updateSummary();
        });
        JobQueue::instance().enqueue(job);
    }
    if (m_window) m_window->showJobs();
    updateSummary();
    return int(jobs.size());
}
