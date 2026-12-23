// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FileLogWindow.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QScrollBar>
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QTabWidget>
#include <QTableView>
#include <QTextCharFormat>
#include <QVBoxLayout>
#include <algorithm>

namespace FileLog {

// ---------------------------------------------------------------- the table

Model::Model(QObject* parent) : QAbstractTableModel(parent)
{
    reload();
    connect(Notifier::instance(), &Notifier::changed, this, &Model::reload);
}

void Model::reload()
{
    beginResetModel();
    m_rows = entries();
    std::reverse(m_rows.begin(), m_rows.end());
    endResetModel();
}

int Model::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(m_rows.size()); }
int Model::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : ColumnCount; }

QVariant Model::data(const QModelIndex& idx, int role) const
{
    if (!idx.isValid() || idx.row() >= m_rows.size()) return {};
    const Entry& e = m_rows.at(idx.row());
    if (role == Qt::DisplayRole || role == Qt::ToolTipRole) {
        switch (idx.column()) {
        case Time:   return role == Qt::ToolTipRole ? QLocale().toString(e.time, QLocale::LongFormat)
                                                   : QLocale().toString(e.time, QLocale::ShortFormat);
        case Action: return actionText(e.action);
        case Source: return QDir::toNativeSeparators(e.source);
        case Dest:   return QDir::toNativeSeparators(e.dest);
        case Result: return resultText(e);
        }
    }
    if (role == Qt::DecorationRole && idx.column() == Result) {
        if (e.result == QLatin1String("ok")) return QIcon::fromTheme(QStringLiteral("dialog-ok"));
        if (e.result == QLatin1String("failed") || e.result == QLatin1String("partial"))
            return QIcon::fromTheme(QStringLiteral("dialog-error"));
        return QIcon::fromTheme(QStringLiteral("dialog-warning"));
    }
    if (role == Qt::UserRole) return e.result;
    return {};
}

QVariant Model::headerData(int section, Qt::Orientation o, int role) const
{
    if (o != Qt::Horizontal || role != Qt::DisplayRole) return {};
    switch (section) {
    case Time:   return QCoreApplication::translate("FileLog", "Time");
    case Action: return QCoreApplication::translate("FileLog", "Action");
    case Source: return QCoreApplication::translate("FileLog", "Source");
    case Dest:   return QCoreApplication::translate("FileLog", "Destination");
    case Result: return QCoreApplication::translate("FileLog", "Result");
    }
    return {};
}

}   // namespace FileLog

namespace {
// filter text over all columns, and "problems only"
class LogFilter : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    QString text;
    bool problemsOnly = false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    void refresh() { beginFilterChange(); endFilterChange(); }
#else
    void refresh() { invalidateFilter(); }
#endif
protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override
    {
        const QAbstractItemModel* m = sourceModel();
        if (problemsOnly && m->index(row, 0, parent).data(Qt::UserRole).toString() == QLatin1String("ok")) return false;
        if (text.isEmpty()) return true;
        for (int c = 0; c < m->columnCount(parent); ++c)
            if (m->index(row, c, parent).data().toString().contains(text, Qt::CaseInsensitive)) return true;
        return false;
    }
};
QPointer<FileLogWindow> g_window;
}

FileLogWindow* FileLogWindow::showWindow(int tab)
{
    if (!g_window) {
        g_window = new FileLogWindow;
        g_window->setAttribute(Qt::WA_DeleteOnClose);
    }
    if (tab >= 0) g_window->m_tabs->setCurrentIndex(tab);
    g_window->show();
    g_window->raise();
    g_window->activateWindow();
    return g_window;
}

void FileLogWindow::followReports()
{
    static bool done = false;
    if (done) return;
    done = true;
    QObject::connect(Messages::Notifier::instance(), &Messages::Notifier::reportRequested, [] { showWindow(Output); });
}

FileLogWindow::FileLogWindow(QWidget* parent) : QWidget(parent, Qt::Window)
{
    setObjectName("fileLogWindow");
    setWindowTitle(tr("Log"));
    setWindowIcon(QIcon::fromTheme("view-history"));
    auto* outer = new QVBoxLayout(this);
    m_tabs = new QTabWidget;
    m_tabs->setObjectName("logTabs");
    outer->addWidget(m_tabs, 1);

    // ---- tab 1: File Actions
    auto* actions = new QWidget;
    auto* root = new QVBoxLayout(actions);

    auto* top = new QHBoxLayout;
    m_filter = new QLineEdit;
    m_filter->setObjectName("logFilter");
    m_filter->setPlaceholderText(tr("Filter (any column)"));
    m_filter->setClearButtonEnabled(true);
    top->addWidget(m_filter, 1);
    m_which = new QComboBox;
    m_which->setObjectName("logWhich");
    m_which->addItem(tr("All actions"));
    m_which->addItem(tr("Only problems"));
    top->addWidget(m_which);
    root->addLayout(top);

    m_model = new FileLog::Model(this);
    auto* proxy = new LogFilter(this);
    m_proxy = proxy;
    m_proxy->setSourceModel(m_model);
    m_table = new QTableView;
    m_table->setObjectName("logTable");
    m_table->setModel(m_proxy);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setWordWrap(false);
    m_table->setTextElideMode(Qt::ElideMiddle);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(m_table->fontMetrics().height() + 6);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionsMovable(true);
    const QFontMetrics fm = m_table->fontMetrics();
    m_table->setColumnWidth(FileLog::Model::Time, fm.horizontalAdvance(QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat)) + 24);
    m_table->setColumnWidth(FileLog::Model::Action, fm.horizontalAdvance(QStringLiteral("Move to Trash__")) + 12);
    m_table->setColumnWidth(FileLog::Model::Source, fm.averageCharWidth() * 45);
    m_table->setColumnWidth(FileLog::Model::Dest, fm.averageCharWidth() * 45);
    root->addWidget(m_table, 1);

    auto* bottom = new QHBoxLayout;
    auto* count = new QLabel;
    count->setObjectName("logCount");
    bottom->addWidget(count, 1);
    auto* copy = new QPushButton(QIcon::fromTheme("edit-copy"), tr("Copy"));
    copy->setObjectName("logCopy");
    auto* clear = new QPushButton(QIcon::fromTheme("edit-clear"), tr("Clear Log"));
    clear->setObjectName("logClear");
    bottom->addWidget(copy);
    bottom->addWidget(clear);
    root->addLayout(bottom);
    m_tabs->addTab(actions, tr("File Actions"));

    // ---- tab 2: Output: text messages for the user (Messages.h)
    auto* outPage = new QWidget;
    auto* outLay = new QVBoxLayout(outPage);
    m_output = new QPlainTextEdit;
    m_output->setObjectName("logOutput");
    m_output->setReadOnly(true);
    m_output->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_output->setMaximumBlockCount(Messages::kMaxLines);
    m_output->setPlaceholderText(tr("Messages of the program appear here, for example when something did not work."));
    outLay->addWidget(m_output, 1);
    auto* outBottom = new QHBoxLayout;
    outBottom->addStretch(1);
    auto* outCopy = new QPushButton(QIcon::fromTheme("edit-copy"), tr("Copy"));
    outCopy->setObjectName("outputCopy");
    auto* outClear = new QPushButton(QIcon::fromTheme("edit-clear"), tr("Clear"));
    outClear->setObjectName("outputClear");
    outBottom->addWidget(outCopy);
    outBottom->addWidget(outClear);
    outLay->addLayout(outBottom);
    m_tabs->addTab(outPage, tr("Output"));
    for (const Messages::Line& l : Messages::lines()) appendOutput(l);
    connect(Messages::Notifier::instance(), &Messages::Notifier::added, this, &FileLogWindow::appendOutput);
    connect(Messages::Notifier::instance(), &Messages::Notifier::cleared, m_output, &QPlainTextEdit::clear);
    connect(outCopy, &QPushButton::clicked, this, [this] {
        const QString sel = m_output->textCursor().selectedText().replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
        QApplication::clipboard()->setText(sel.isEmpty() ? m_output->toPlainText() : sel);
    });
    connect(outClear, &QPushButton::clicked, this, [] { Messages::clear(); });

    auto* closeRow = new QHBoxLayout;
    closeRow->addStretch(1);
    auto* close = new QPushButton(tr("Close"));
    closeRow->addWidget(close);
    outer->addLayout(closeRow);

    auto updateCount = [this, count] {
        count->setText(tr("%n entries", nullptr, m_proxy->rowCount())
                       + (m_proxy->rowCount() != m_model->rowCount() ? tr(" (of %1)").arg(m_model->rowCount()) : QString()));
    };
    connect(m_model, &QAbstractItemModel::modelReset, this, updateCount);
    connect(m_proxy, &QAbstractItemModel::layoutChanged, this, updateCount);
    connect(m_proxy, &QAbstractItemModel::rowsInserted, this, updateCount);
    connect(m_proxy, &QAbstractItemModel::rowsRemoved, this, updateCount);
    connect(m_filter, &QLineEdit::textChanged, this, [this, updateCount] { applyFilter(); updateCount(); });
    connect(m_which, &QComboBox::currentIndexChanged, this, [this, updateCount] { applyFilter(); updateCount(); });
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(selectionText()); });
    auto* copyKey = new QShortcut(QKeySequence::Copy, m_table);
    copyKey->setContext(Qt::WidgetShortcut);
    connect(copyKey, &QShortcut::activated, copy, &QPushButton::click);
    connect(clear, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, tr("Clear Log"), tr("Remove all entries from the file action log?"))
            == QMessageBox::Yes)
            FileLog::clear();
    });
    connect(close, &QPushButton::clicked, this, &QWidget::close);
    updateCount();

    QSettings s;
    if (!restoreGeometry(s.value("fileLog/geometry").toByteArray())) resize(980, 460);
    m_table->horizontalHeader()->restoreState(s.value("fileLog/header").toByteArray());
}

FileLogWindow::~FileLogWindow()
{
    QSettings s;
    s.setValue("fileLog/geometry", saveGeometry());
    s.setValue("fileLog/header", m_table->horizontalHeader()->saveState());
}

void FileLogWindow::applyFilter()
{
    auto* p = static_cast<LogFilter*>(m_proxy);
    p->text = m_filter->text().trimmed();
    p->problemsOnly = m_which->currentIndex() == 1;
    p->refresh();
}

QString FileLogWindow::selectionText() const
{
    QList<int> rows;
    for (const QModelIndex& i : m_table->selectionModel()->selectedRows()) rows << i.row();
    if (rows.isEmpty())   // nothing selected: everything shown
        for (int r = 0; r < m_proxy->rowCount(); ++r) rows << r;
    std::sort(rows.begin(), rows.end());
    QStringList lines;
    for (int r : rows) {
        QStringList cols;
        for (int c = 0; c < FileLog::Model::ColumnCount; ++c) cols << m_proxy->index(r, c).data().toString();
        lines << cols.join('\t');
    }
    return lines.join('\n');
}

void FileLogWindow::appendOutput(const Messages::Line& line)
{
    QTextCharFormat f;
    if (line.level == Messages::Level::Error) f.setForeground(QColor(0xD0, 0x30, 0x30));
    else if (line.level == Messages::Level::Warning) f.setForeground(QColor(0xB0, 0x70, 0x00));
    QTextCursor c(m_output->document());
    c.movePosition(QTextCursor::End);
    if (!m_output->document()->isEmpty()) c.insertBlock();
    c.insertText(Messages::format(line), f);
    m_output->verticalScrollBar()->setValue(m_output->verticalScrollBar()->maximum());
}
