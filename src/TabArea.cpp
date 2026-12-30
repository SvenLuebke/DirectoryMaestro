// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "TabArea.h"
#include "DisplayConfig.h"
#include <QIcon>

#include <QApplication>
#include <QHelpEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QStackedWidget>
#include <QStyleOptionTab>
#include <QStylePainter>
#include <QToolTip>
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
        relayoutRows();
    });
}

// ---- several rows
// QTabBar lays its tabs out in one row, in private code. With several rows this bar keeps QTabBar for the
// tabs themselves (texts, icons, data, close buttons, keys, styles) and does the rest itself: the rects of
// the tabs (rowRects), the style option of a tab (initStyleOption: Qt places the close buttons by it too),
// painting, the mouse (selecting, moving a tab), tool tips and the hover mark.

/// Turns several rows on or off (Preferences > File Displays > Tabs, through TabArea::applyDisplay).
/// Off: one row with scroll buttons, all QTabBar's own.
void WindowTabBar::setMultiRow(bool on)
{
    if (on == m_multiRow) return;
    m_multiRow = on;
    m_hover = -1;
    setUsesScrollButtons(!on);
    // new close buttons: QTabBar's ones keep the clip area of the last one-row painting, which would cut
    // them off below the first row
    if (tabsClosable()) {
        setTabsClosable(false);
        setCloseButtons(true);
    }
    relayoutRows();
}

/// The rects of all tabs in a bar width wide: in order, a tab that doesn't fit any more starts a new row.
/// All rows are as high as the highest tab; a tab wider than the bar is cut to its width.
QList<QRect> WindowTabBar::rowRects(int width) const
{
    QList<QSize> sizes;
    int rowHeight = 0;
    for (int i = 0; i < count(); ++i) {
        sizes << tabSizeHint(i);
        rowHeight = qMax(rowHeight, sizes.last().height());
    }
    QList<QRect> r;
    int x = 0, y = 0;
    for (const QSize& s : std::as_const(sizes)) {
        const int w = qMin(s.width(), qMax(1, width));
        if (x > 0 && x + w > width) {
            x = 0;
            y += rowHeight;
        }
        r << QRect(x, y, w, rowHeight);
        x += w;
    }
    return r;
}

/// rowRects for the bar's current width, kept until the tabs or the width change (relayoutRows).
const QList<QRect>& WindowTabBar::rects() const
{
    if (m_rectsWidth != width() || m_rects.size() != count()) {
        m_rects = rowRects(width());
        m_rectsWidth = width();
    }
    return m_rects;
}

/// After a change of the tabs (text, icon, order, number) or of the width: new rects, the close buttons
/// placed on them (as QTabBar places them, from the style option), a new height when the rows changed.
void WindowTabBar::relayoutRows()
{
    const int rows = m_rects.isEmpty() ? 0 : m_rects.last().bottom();
    m_rectsWidth = -1;
    if (!m_multiRow) return;
    placeButtons();
    if (rects().isEmpty() || rects().last().bottom() != rows) updateGeometry();
    update();
}

/// With several rows: the close buttons on their tabs (as QTabBar places them, from the style option). QTabBar
/// places them itself too, knowing one row only (a resize, another current tab, a new button, a moved tab):
/// each button is watched, and a move of QTabBar's brings this one after it (eventFilter).
void WindowTabBar::placeButtons()
{
    if (!m_multiRow) return;
    m_placing = true;
    for (int i = 0; i < count(); ++i)
        for (auto side : {QTabBar::LeftSide, QTabBar::RightSide}) {
            QWidget* b = tabButton(i, side);
            if (!b) continue;
            if (!b->property("maestroRows").toBool()) {
                b->installEventFilter(this);
                b->setProperty("maestroRows", true);
            }
            QStyleOptionTab o;
            initStyleOption(&o, i);
            // worked out for the tab at 0,0 and moved onto it: some styles (Fusion with Qt 6.8) take the
            // button's height from the top of the bar, whatever row the tab is in
            const QPoint at = o.rect.topLeft();
            o.rect.moveTopLeft(QPoint(0, 0));
            b->move(at + style()->subElementRect(side == QTabBar::LeftSide ? QStyle::SE_TabBarTabLeftButton
                                                                          : QStyle::SE_TabBarTabRightButton, &o, this).topLeft());
        }
    m_placing = false;
}

/// A close button moved by QTabBar (one row): placeButtons again, once, when the event loop comes back.
bool WindowTabBar::eventFilter(QObject* watched, QEvent* e)
{
    if (e->type() == QEvent::Move && m_multiRow && !m_placing && !m_placeQueued) {
        m_placeQueued = true;
        QMetaObject::invokeMethod(this, [this] { m_placeQueued = false; placeButtons(); }, Qt::QueuedConnection);
    }
    return QTabBar::eventFilter(watched, e);
}


/// QTabBar laid its tabs out anew (text, icon, a tab more or less, size, style): the rows follow.
void WindowTabBar::tabLayoutChange()
{
    QTabBar::tabLayoutChange();
    relayoutRows();
}

/// The number of rows (1 with one row).
int WindowTabBar::rowCount() const
{
    if (!m_multiRow || rects().isEmpty()) return 1;
    const int h = rects().first().height();
    return h > 0 ? rects().last().bottom() / h + 1 : 1;
}

/// Where tab index is in the bar; with several rows from rects(), else QTabBar's.
QRect WindowTabBar::tabRect(int index) const
{
    if (!m_multiRow) return QTabBar::tabRect(index);
    return index >= 0 && index < rects().size() ? rects().at(index) : QRect();
}

/// The tab at pos (bar coordinates), or -1.
int WindowTabBar::tabAt(const QPoint& pos) const
{
    if (!m_multiRow) return QTabBar::tabAt(pos);
    for (int i = 0; i < rects().size(); ++i)
        if (rects().at(i).contains(pos)) return i;
    return -1;
}

/// With several rows the height depends on the width.
bool WindowTabBar::hasHeightForWidth() const { return m_multiRow || QTabBar::hasHeightForWidth(); }

/// The height all tabs need in a bar width wide.
int WindowTabBar::heightForWidth(int width) const
{
    if (!m_multiRow) return QTabBar::heightForWidth(width);
    const QList<QRect> r = rowRects(width);
    return r.isEmpty() ? 0 : r.last().bottom() + 1;
}

/// With several rows: as wide as one row would be, as high as the rows at the current width.
QSize WindowTabBar::sizeHint() const
{
    QSize s = QTabBar::sizeHint();
    if (m_multiRow) s.setHeight(heightForWidth(width() > 0 ? width() : s.width()));
    return s;
}

/// With several rows: as narrow as the widest tab, so the bar never makes the window wider.
QSize WindowTabBar::minimumSizeHint() const
{
    if (!m_multiRow) return QTabBar::minimumSizeHint();
    int w = 0;
    for (int i = 0; i < count(); ++i) w = qMax(w, minimumTabSizeHint(i).width());
    return {w, rects().isEmpty() ? 0 : rects().first().height()};
}

/// QTabBar's style option of a tab, with several rows on the tab's rect in its row: the first and last tab
/// of each row are drawn as such, and the hover mark is the one of this bar.
void WindowTabBar::initStyleOption(QStyleOptionTab* o, int index) const
{
    QTabBar::initStyleOption(o, index);
    if (!m_multiRow || index < 0 || index >= rects().size()) return;
    const QList<QRect>& r = rects();
    o->rect = r.at(index);
    const bool first = index == 0 || r.at(index - 1).top() != o->rect.top();
    const bool last = index == r.size() - 1 || r.at(index + 1).top() != o->rect.top();
    o->position = first && last ? QStyleOptionTab::OnlyOneTab
                : first ? QStyleOptionTab::Beginning : last ? QStyleOptionTab::End : QStyleOptionTab::Middle;
    const int cur = currentIndex();
    o->selectedPosition = !first && cur == index - 1 ? QStyleOptionTab::PreviousIsSelected
                        : !last && cur == index + 1 ? QStyleOptionTab::NextIsSelected : QStyleOptionTab::NotAdjacent;
    o->state.setFlag(QStyle::State_MouseOver, index == m_hover);
}

/// Paints the tabs; with several rows as QTabBar does in one row: the base line, the tabs, the current one last.
void WindowTabBar::paintEvent(QPaintEvent* e)
{
    if (!m_multiRow) {
        QTabBar::paintEvent(e);
        return;
    }
    QStylePainter p(this);
    QStyleOptionTabBarBase base;
    base.initFrom(this);
    base.shape = shape();
    base.documentMode = documentMode();
    const int overlap = style()->pixelMetric(QStyle::PM_TabBarBaseOverlap, nullptr, this);
    base.rect = QRect(0, height() - overlap, width(), overlap);
    for (const QRect& r : rects()) base.tabBarRect |= r;
    const int cur = currentIndex();
    base.selectedTabRect = tabRect(cur);
    if (drawBase() && overlap > 0) p.drawPrimitive(QStyle::PE_FrameTabBarBase, base);
    for (int i = 0; i < count(); ++i) {
        if (i == cur) continue;
        QStyleOptionTab o;
        initStyleOption(&o, i);
        p.drawControl(QStyle::CE_TabBarTab, o);
    }
    if (cur >= 0) {
        QStyleOptionTab o;
        initStyleOption(&o, cur);
        p.drawControl(QStyle::CE_TabBarTab, o);
    }
}

/// With several rows: the tool tip and the hover mark of the tab under the mouse (QTabBar's own know one row).
bool WindowTabBar::event(QEvent* e)
{
    if (m_multiRow && e->type() == QEvent::ToolTip) {
        auto* he = static_cast<QHelpEvent*>(e);
        const int i = tabAt(he->pos());
        if (i >= 0 && !tabToolTip(i).isEmpty()) QToolTip::showText(he->globalPos(), tabToolTip(i), this, tabRect(i));
        else QToolTip::hideText();
        return true;
    }
    const bool r = QTabBar::event(e);
    if (m_multiRow && (e->type() == QEvent::HoverMove || e->type() == QEvent::HoverEnter || e->type() == QEvent::HoverLeave)) {
        const int h = e->type() == QEvent::HoverLeave ? -1 : tabAt(static_cast<QHoverEvent*>(e)->position().toPoint());
        if (h != m_hover) {
            m_hover = h;
            update();
        }
    }
    return r;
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
    if (m_multiRow) {   // several rows: QTabBar's own handling knows one row only
        m_pressPos = e->position().toPoint();
        if (i >= 0) setCurrentIndex(i);
        e->accept();
        return;
    }
    QTabBar::mousePressEvent(e);
}

// Dragging a tab well above or below the bar turns the in-bar move into a drag to another window.
void WindowTabBar::mouseMoveEvent(QMouseEvent* e)
{
    if (m_pressIndex >= 0 && (e->buttons() & Qt::LeftButton)) {
        const int y = e->position().toPoint().y();
        const int margin = m_multiRow ? tabRect(0).height() : height();   // a row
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
    if (m_multiRow) {
        // moving a tab: it takes the place of the tab under the mouse, but only when it then is under the
        // mouse itself (tabs of other widths would otherwise swap back and forth)
        const QPoint pos = e->position().toPoint();
        if (m_pressIndex >= 0 && (e->buttons() & Qt::LeftButton) && isMovable()
            && (pos - m_pressPos).manhattanLength() >= QApplication::startDragDistance()) {
            const int to = tabAt(pos);
            if (to >= 0 && to != m_pressIndex && to != plusIndex()) {
                moveTab(m_pressIndex, to);
                if (tabAt(pos) == to) m_pressIndex = to;
                else moveTab(to, m_pressIndex);
            }
        }
        const int h = tabAt(pos);
        if (h != m_hover) {
            m_hover = h;
            update();
        }
        return;
    }
    QTabBar::mouseMoveEvent(e);
}

void WindowTabBar::mouseReleaseEvent(QMouseEvent* e)
{
    m_pressIndex = -1;
    if (!m_multiRow) QTabBar::mouseReleaseEvent(e);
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
/// The tab settings of Preferences > File Displays > Tabs; for a new window and after Preferences.
void TabArea::applyDisplay(const DisplayConfig& cfg)
{
    setHideSingle(cfg.tabsHideSingle);
    setCloseButtons(cfg.tabsCloseButtons);
    m_bar->setMultiRow(cfg.tabsRows);
}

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
