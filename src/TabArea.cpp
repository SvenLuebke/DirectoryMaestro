// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "TabArea.h"
#include <QIcon>

#include <QApplication>
#include <QMimeData>
#include <QMouseEvent>
#include <QStackedWidget>
#include <QVBoxLayout>

static const char* const kPlusMarker = "dirmaestro-new-tab";

// ------------------------------------------------------------------ WindowTabBar

WindowTabBar::WindowTabBar(QWidget* parent)
    : QTabBar(parent)
{
    setObjectName("windowTabs");
    setDocumentMode(true);
    setMovable(true);
    setTabsClosable(true);
    setExpanding(false);
    setUsesScrollButtons(true);
    setElideMode(Qt::ElideNone);
    setSelectionBehaviorOnRemove(QTabBar::SelectLeftTab);   // never lands on the "+" tab

    const int i = addTab(QStringLiteral("+"));
    setTabData(i, QString::fromLatin1(kPlusMarker));
    setTabToolTip(i, tr("New tab"));
    setCloseButtons(true);

    // The "+" tab is never current: keyboard (Ctrl+Tab) or removal landing on it goes back.
    connect(this, &QTabBar::currentChanged, this, [this](int idx) {
        if (idx >= 0 && idx == plusIndex() && count() > 1) setCurrentIndex(qMin(m_lastReal, count() - 2));
        else if (idx >= 0) m_lastReal = idx;
    });
    // A tab dropped behind the "+" (by a program, or a drag that ended there): put "+" back at the end.
    connect(this, &QTabBar::tabMoved, this, [this] {
        if (!(QApplication::mouseButtons() & Qt::LeftButton)) keepPlusLast();
    });
}

void WindowTabBar::setCloseButtons(bool on)
{
    if (on != tabsClosable()) setTabsClosable(on);   // makes (or removes) the buttons of every tab
    const int p = plusIndex();
    if (p < 0) return;
    for (auto side : {QTabBar::RightSide, QTabBar::LeftSide}) {   // no close button on the "+" tab
        QWidget* b = tabButton(p, side);
        if (!b) continue;
        setTabButton(p, side, nullptr);
        b->deleteLater();
    }
}

int WindowTabBar::plusIndex() const
{
    for (int i = count() - 1; i >= 0; --i)
        if (tabData(i).toString() == QLatin1String(kPlusMarker)) return i;
    return -1;
}

int WindowTabBar::insertRealTab(const QString& text)
{
    const int at = plusIndex() < 0 ? count() : plusIndex();
    return insertTab(at, text);
}

static QString buttonName(Qt::MouseButton b)
{
    switch (b) {
    case Qt::MiddleButton:  return QStringLiteral("middle");
    case Qt::RightButton:   return QStringLiteral("right");
    case Qt::BackButton:    return QStringLiteral("back");
    case Qt::ForwardButton: return QStringLiteral("forward");
    default:                return {};
    }
}

void WindowTabBar::keepPlusLast()
{
    const int p = plusIndex();
    if (p >= 0 && p != count() - 1) moveTab(p, count() - 1);
}

// Same height as a folder tab, but only as wide as the "+" needs.
QSize WindowTabBar::tabSizeHint(int index) const
{
    QSize s = QTabBar::tabSizeHint(index);
    if (index == plusIndex()) {
        const int w = fontMetrics().horizontalAdvance(QStringLiteral("+")) + 24;
        s.setWidth(qMax(w, s.height()));
    }
    return s;
}

QSize WindowTabBar::minimumTabSizeHint(int index) const
{
    return index == plusIndex() ? tabSizeHint(index) : QTabBar::minimumTabSizeHint(index);
}

void WindowTabBar::mousePressEvent(QMouseEvent* e)
{
    emit pressed();   // a dual window: this side becomes the active one
    const int i = tabAt(e->position().toPoint());
    if (i >= 0 && i == plusIndex()) {   // a click, not a selection: and it cannot be dragged
        if (e->button() == Qt::LeftButton) emit newTabRequested();
        e->accept();
        return;
    }
    const QString b = buttonName(e->button());
    if (!b.isEmpty()) {                 // other buttons: configurable (Preferences > Mouse > Tab)
        if (i >= 0) { emit tabMouseAction(i, b); e->accept(); return; }
        e->ignore();                    // free space of the row: let the window handle back/forward
        return;
    }
    m_pressIndex = (e->button() == Qt::LeftButton) ? i : -1;
    QTabBar::mousePressEvent(e);
}

// Dragging a tab well above or below the bar turns the in-bar move into a drag to another window.
void WindowTabBar::mouseMoveEvent(QMouseEvent* e)
{
    if (m_pressIndex >= 0 && (e->buttons() & Qt::LeftButton)) {
        const int y = e->position().toPoint().y();
        const int margin = height();
        if (y < -margin || y > height() + margin) {
            const int idx = m_pressIndex;
            m_pressIndex = -1;
            // finish the bar's own move first, so it does not keep tracking the mouse
            QMouseEvent release(QEvent::MouseButtonRelease, e->position(), e->globalPosition(),
                                Qt::LeftButton, Qt::NoButton, e->modifiers());
            QTabBar::mouseReleaseEvent(&release);
            keepPlusLast();
            emit tabDraggedOut(idx == plusIndex() ? -1 : idx);
            return;
        }
    }
    QTabBar::mouseMoveEvent(e);
}

void WindowTabBar::mouseReleaseEvent(QMouseEvent* e)
{
    m_pressIndex = -1;
    QTabBar::mouseReleaseEvent(e);
    keepPlusLast();   // a tab dragged past the "+" ends up before it
}

void WindowTabBar::mouseDoubleClickEvent(QMouseEvent* e)
{
    const int i = tabAt(e->position().toPoint());
    if (i >= 0 && i == plusIndex()) { e->accept(); return; }   // the press already opened a tab
    if (i < 0) { emit newTabRequested(); e->accept(); return; } // free space of the tab row, like browsers
    if (e->button() == Qt::LeftButton) { emit tabMouseAction(i, QStringLiteral("double")); e->accept(); return; }
    QTabBar::mouseDoubleClickEvent(e);
}

// ------------------------------------------------------------------ TabArea

// Each real tab carries a pointer to its page, so moving tabs needs no bookkeeping.
static QWidget* pageOf(const QTabBar* bar, int i)
{
    if (i < 0 || i >= bar->count()) return nullptr;
    const QVariant d = bar->tabData(i);
    return d.canConvert<void*>() && d.typeId() == QMetaType::VoidStar ? static_cast<QWidget*>(d.value<void*>()) : nullptr;
}

TabArea::TabArea(QWidget* parent)
    : QWidget(parent)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    m_bar = new WindowTabBar(this);
    v->addWidget(m_bar);
    m_stack = new QStackedWidget(this);
    v->addWidget(m_stack, 1);

    connect(m_bar, &WindowTabBar::newTabRequested, this, &TabArea::newTabRequested);
    connect(m_bar, &WindowTabBar::pressed, this, &TabArea::barPressed);
    connect(m_bar, &WindowTabBar::tabMouseAction, this, [this](int i, const QString& b) {
        if (pageOf(m_bar, i)) emit tabMouseAction(i, b);
    });
    connect(m_bar, &WindowTabBar::tabDraggedOut, this, [this](int i) { if (pageOf(m_bar, i)) emit tabDraggedOut(i); });
    connect(m_bar, &QTabBar::tabCloseRequested, this, [this](int i) {
        if (pageOf(m_bar, i)) emit tabCloseRequested(i);
    });
    connect(m_bar, &QTabBar::currentChanged, this, [this](int i) {
        QWidget* w = pageOf(m_bar, i);
        if (!w) return;   // the "+" tab; the bar switches back on its own
        m_stack->setCurrentWidget(w);
        emit currentChanged(i);
    });
}

int TabArea::addTab(QWidget* page, const QString& text) { return insertTab(-1, page, text); }

int TabArea::insertTab(int index, QWidget* page, const QString& text)
{
    m_stack->addWidget(page);
    const QSignalBlocker block(m_bar);   // the page pointer must be set before anyone hears about the tab
    const int i = (index < 0 || index >= count()) ? m_bar->insertRealTab(text) : m_bar->insertTab(index, text);
    m_bar->setTabData(i, QVariant::fromValue(static_cast<void*>(page)));
    if (count() == 1) {
        m_bar->setCurrentIndex(0);
        m_stack->setCurrentWidget(page);
        emit currentChanged(0);
    }
    updateBar();
    emit tabInserted(page);
    return i;
}

void TabArea::removeTab(int index)
{
    QWidget* page = pageOf(m_bar, index);
    if (!page) return;
    m_bar->removeTab(index);       // emits currentChanged for the neighbour that becomes current
    m_stack->removeWidget(page);
    updateBar();
}

void TabArea::setTabIcon(int index, const QIcon& icon) { if (pageOf(m_bar, index)) m_bar->setTabIcon(index, icon); }
void TabArea::setTabToolTip(int index, const QString& tip) { if (pageOf(m_bar, index)) m_bar->setTabToolTip(index, tip); }
void TabArea::setHideSingle(bool on) { m_hideSingle = on; updateBar(); }
bool TabArea::barShown() const { return !m_bar->isHidden(); }
void TabArea::updateBar() { m_bar->setHidden(m_hideSingle && count() <= 1); }

int TabArea::count() const { return m_bar->count() - (m_bar->plusIndex() >= 0 ? 1 : 0); }
int TabArea::currentIndex() const { return pageOf(m_bar, m_bar->currentIndex()) ? m_bar->currentIndex() : -1; }
QWidget* TabArea::currentWidget() const { return pageOf(m_bar, m_bar->currentIndex()); }
QWidget* TabArea::widget(int index) const { return pageOf(m_bar, index); }

int TabArea::indexOf(QWidget* page) const
{
    for (int i = 0; i < m_bar->count(); ++i)
        if (pageOf(m_bar, i) == page) return i;
    return -1;
}

void TabArea::setCurrentIndex(int index) { if (pageOf(m_bar, index)) m_bar->setCurrentIndex(index); }
void TabArea::setTabText(int index, const QString& text) { if (pageOf(m_bar, index)) m_bar->setTabText(index, text); }
QString TabArea::tabText(int index) const { return m_bar->tabText(index); }
