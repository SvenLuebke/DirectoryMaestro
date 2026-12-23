// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QTabBar>
#include <QWidget>

class QStackedWidget;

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

private:
    void keepPlusLast();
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
