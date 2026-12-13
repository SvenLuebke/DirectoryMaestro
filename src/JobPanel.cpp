#include "JobPanel.h"
#include "Job.h"
#include "JobQueue.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

JobRow::JobRow(Job* job, QWidget* parent)
    : QFrame(parent), m_job(job)
{
    setFrameShape(QFrame::StyledPanel);
    auto* grid = new QHBoxLayout(this);
    grid->setContentsMargins(6, 3, 6, 3);

    auto* texts = new QVBoxLayout;
    m_title = new QLabel(job->title(), this);
    m_title->setStyleSheet("font-weight:bold;");
    m_status = new QLabel(this);
    m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);   // long paths must not widen the dock
    texts->addWidget(m_title);
    texts->addWidget(m_status);
    grid->addLayout(texts, 1);

    // two bars above each other: the current file and (with more than one file) the whole job
    auto* bars = new QVBoxLayout;
    bars->setSpacing(2);
    const int barHeight = qMax(14, fontMetrics().height() + 2);
    m_fileBar = new QProgressBar(this);
    m_fileBar->setObjectName("jobFileBar");
    m_fileBar->setRange(0, 1000);
    m_fileBar->setFixedSize(180, barHeight);
    m_fileBar->setToolTip(tr("The file being copied"));
    m_fileBar->hide();
    m_bar = new QProgressBar(this);
    m_bar->setObjectName("jobBar");
    m_bar->setRange(0, 1000);
    m_bar->setFixedSize(180, barHeight);
    bars->addStretch(1);
    bars->addWidget(m_fileBar);
    bars->addWidget(m_bar);
    bars->addStretch(1);
    grid->addLayout(bars);

    m_details = new QToolButton(this);
    m_details->setText(tr("Details"));
    connect(m_details, &QToolButton::clicked, this, [this] {
        QMessageBox::information(this, tr("Errors"), m_job->errors().join('\n'));
    });
    grid->addWidget(m_details);

    m_cancel = new QToolButton(this);
    m_cancel->setText(tr("Cancel"));
    connect(m_cancel, &QToolButton::clicked, job, &Job::cancel);
    grid->addWidget(m_cancel);

    connect(job, &Job::changed, this, &JobRow::refresh);
    connect(job, &Job::finished, this, &JobRow::refresh);
    refresh();
}

bool JobRow::isFinished() const { return m_job->isFinished(); }

void JobRow::refresh()
{
    const qint64 done = m_job->done(), total = m_job->total();
    const int permille = total > 0 ? int(qMin<qint64>(1000, done * 1000 / total)) : 0;
    const int nerr = m_job->errors().size();

    switch (m_job->state()) {
    case Job::Queued:
        m_status->setText(tr("Queued"));
        m_bar->setRange(0, 1000);
        m_bar->setValue(0);
        break;
    case Job::Scanning:
        m_status->setText(tr("Scanning\u2026"));
        m_bar->setRange(0, 0);   // busy indicator
        break;
    case Job::Running:
        m_status->setText(QFileInfo(m_job->currentFile()).fileName());
        m_bar->setRange(0, 1000);
        m_bar->setValue(permille);
        break;
    case Job::Done:
        m_status->setText(tr("Done"));
        m_bar->setRange(0, 1000);
        m_bar->setValue(1000);
        break;
    case Job::Failed:
        m_status->setText(tr("Finished with %n error(s)", nullptr, nerr));
        m_bar->setRange(0, 1000);
        m_bar->setValue(permille);
        break;
    case Job::Cancelled:
        m_status->setText(tr("Cancelled"));
        m_bar->setRange(0, 1000);
        m_bar->setValue(permille);
        break;
    }
    // the file bar: while copying or moving more than one file, for a file with bytes to follow
    const qint64 fileSize = m_job->fileSize();
    m_fileSeen = m_fileSeen || fileSize > 0;
    const bool showFile = m_job->state() == Job::Running && m_job->type() != Job::Delete && m_job->manyFiles() && m_fileSeen;
    if (showFile) m_fileBar->setValue(fileSize > 0 ? int(qMin<qint64>(1000, m_job->fileDone() * 1000 / fileSize)) : 0);
    m_fileBar->setVisible(showFile);
    m_bar->setFormat(showFile ? tr("All %p%") : QStringLiteral("%p%"));
    m_bar->setToolTip(m_job->manyFiles() ? tr("The whole job") : QString());
    m_cancel->setVisible(!m_job->isFinished());
    m_details->setVisible(m_job->isFinished() && nerr > 0);
}

JobPanel::JobPanel(QWidget* parent)
    : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(4, 4, 4, 4);

    auto* top = new QHBoxLayout;
    top->addStretch(1);
    auto* clear = new QPushButton(tr("Clear finished"), this);
    top->addWidget(clear);
    root->addLayout(top);

    // the rows scroll: a long queue must not stretch the window
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName("jobScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* inner = new QWidget;
    auto* innerLayout = new QVBoxLayout(inner);
    innerLayout->setContentsMargins(0, 0, 0, 0);
    m_rows = new QVBoxLayout;
    m_rows->setSpacing(3);
    innerLayout->addLayout(m_rows);
    m_more = new QLabel(inner);
    m_more->setObjectName("jobsMore");
    m_more->hide();
    innerLayout->addWidget(m_more);
    innerLayout->addStretch(1);
    scroll->setWidget(inner);
    root->addWidget(scroll, 1);

    connect(clear, &QPushButton::clicked, this, [this] {
        for (JobRow* r : rows())
            if (r->isFinished()) delete r;
        trim();
    });
    connect(&JobQueue::instance(), &JobQueue::jobAdded, this, &JobPanel::addRow);
    connect(&JobQueue::instance(), &JobQueue::displayChanged, this, &JobPanel::trim);
    for (Job* j : JobQueue::instance().jobs())
        if (!j->isFinished()) addRow(j);
}

void JobPanel::addRow(Job* job)
{
    auto* row = new JobRow(job, m_rows->parentWidget());
    m_rows->addWidget(row);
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
}
