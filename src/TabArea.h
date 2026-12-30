// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QTabBar>
#include <QWidget>

class QStackedWidget;
struct DisplayConfig;

// Tab bar whose last tab is an empty "+" tab: same shape as a folder tab, always right after
// the last real tab. Clicking it asks for a new tab; it can never become the current tab,
// has no close button and stays last when tabs are dragged around.
class WindowTabBar : public QTabBar
{
    Q_OBJECT
public:
    explicit WindowTabBar(QWidget* parent = nullptr);
    int plusIndex() const;          // always count() - 1
    int insertRealTab(const QString& text);
    void setCloseButtons(bool on);  // the x on each tab (never on "+")
    // Preferences > Tabs: tabs that don't fit go on to further rows (else: one row with scroll buttons)
    void setMultiRow(bool on);
    bool multiRow() const { return m_multiRow; }
    int rowCount() const;
    // QTabBar's own ones know one row only: these know the rows (callers hold a WindowTabBar*)
    QRect tabRect(int index) const;
    int tabAt(const QPoint& pos) const;
    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    static constexpr const char* kMime = "application/x-dirmaestro-tab";

signals:
    void newTabRequested();
    void pressed();
    void tabMouseAction(int index, const QString& button);   // "double", "middle", "right", "back", "forward"
    void tabDraggedOut(int index);                             // dragged away from the bar: start a real drag

protected:
    void mouseMoveEvent(QMouseEvent* e) override;
    QSize tabSizeHint(int index) const override;
    QSize minimumTabSizeHint(int index) const override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void initStyleOption(QStyleOptionTab* option, int index) const override;
    void paintEvent(QPaintEvent* e) override;
    void tabLayoutChange() override;
    bool eventFilter(QObject* watched, QEvent* e) override;
    bool event(QEvent* e) override;

private:
    void keepPlusLast();
    QList<QRect> rowRects(int width) const;
    const QList<QRect>& rects() const;
    void relayoutRows();
    void placeButtons();
    bool m_placing = false;        // placeButtons is moving the buttons
    bool m_placeQueued = false;    // QTabBar moved one: placeButtons follows
    bool m_multiRow = false;
    mutable QList<QRect> m_rects;   // rects() for m_rectsWidth
    mutable int m_rectsWidth = -1;
    int m_hover = -1;               // the tab under the mouse (several rows)
    QPoint m_pressPos;
    int m_lastReal = 0;
    int m_pressIndex = -1;    // real tab under a left press, for dragging it out
};

// Tab bar + pages, like QTabWidget, with the "+" tab described above.
// Indices are those of the real tabs (the "+" tab is not counted).
class TabArea : public QWidget
{
    Q_OBJECT
public:
    explicit TabArea(QWidget* parent = nullptr);

    int addTab(QWidget* page, const QString& text);
    int insertTab(int index, QWidget* page, const QString& text);   // index < 0 or too big: at the end
    void removeTab(int index);           // does not delete the page
    int count() const;
    int currentIndex() const;
    QWidget* currentWidget() const;
    QWidget* widget(int index) const;
    int indexOf(QWidget* page) const;
    void setCurrentIndex(int index);
    void setTabText(int index, const QString& text);
    void setTabIcon(int index, const QIcon& icon);
    void setTabToolTip(int index, const QString& tip);
    // Preferences > File Displays > Tabs: no tab row while there is only one tab
    void setHideSingle(bool on);
    bool barShown() const;
    void setCloseButtons(bool on) { m_bar->setCloseButtons(on); }   // Preferences > Tabs
    void applyDisplay(const DisplayConfig& cfg);
    QString tabText(int index) const;

    WindowTabBar* tabBar() const { return m_bar; }

signals:
    void currentChanged(int index);
    void tabInserted(QWidget* page);     // a page came in (new, moved from the other side, dragged in)
    void tabCloseRequested(int index);
    void barPressed();                   // any click on the tab row
    void newTabRequested();
    void tabMouseAction(int index, const QString& button);
    void tabDraggedOut(int index);

private:
    WindowTabBar* m_bar;
    QStackedWidget* m_stack;
    bool m_hideSingle = false;
    void updateBar();
};
