#pragma once
#include <QFrame>

class Job;
class QLabel;
class QProgressBar;
class QToolButton;
class QVBoxLayout;

class JobRow : public QFrame
{
    Q_OBJECT
public:
    JobRow(Job* job, QWidget* parent = nullptr);
    bool isFinished() const;
    Job* job() const { return m_job; }

private:
    void refresh();
    Job* m_job;
    QLabel *m_title, *m_status;
    QProgressBar* m_bar;       // the whole job
    QProgressBar* m_fileBar;   // the file being copied; shown above m_bar when the job has more than one file
    bool m_fileSeen = false;   // a file with bytes to follow came: the file bar stays for the rest of the run
    QToolButton *m_cancel, *m_details;
};

// Shows every job of the (process-wide) queue; one panel per window.
// At most JobQueue::maxShown() rows: the oldest finished ones go first; if more jobs than that are still
// running or waiting, the rest is counted in a line below.
class JobPanel : public QWidget
{
    Q_OBJECT
public:
    explicit JobPanel(QWidget* parent = nullptr);
    QList<JobRow*> rows() const;          // in order, shown or not
    int shownRows() const;
    void trim();

private:
    void addRow(Job* job);
    QVBoxLayout* m_rows;
    QLabel* m_more;
};
