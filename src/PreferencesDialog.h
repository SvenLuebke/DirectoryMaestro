// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QPersistentModelIndex>
#include <QPointer>
#include "DisplayConfig.h"

#include <QDialog>
#include <QHash>

class QKeySequenceEdit;
class QToolButton;
class QTableWidget;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class StatusBarWidget;
class QSpinBox;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

// Preferences: a category tree with a search box on the left, the page on the right,
// OK / Cancel / Apply at the bottom. Everything it edits lives in the same JSON file as the
// toolbars (the "display" section); the toolbar page hands over to the toolbar editor.
class PreferencesDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PreferencesDialog(QWidget* parent = nullptr);

    void showPage(const QString& id);    // "columns", "mouse", "recursive", "toolbars"
    QString currentPage() const;
    // Search: every text of every page (labels, check boxes, group titles, list and table entries,
    // choices of drop-downs, tooltips). The first match is shown and outlined; Enter / F3 goes to the next.
    struct SearchHit {
        QTreeWidgetItem* page = nullptr;
        QPointer<QWidget> widget;           // the control, or the list / table holding the entry
        QPersistentModelIndex index;         // an entry of a list / table / tree
        QString text;
    };
    QList<SearchHit> searchHits() const { return m_hits; }
    int currentHit() const { return m_hitPos; }
    void showHit(int i);
    void nextHit();
    DisplayConfig currentDisplay() const;  // what apply() would save
    bool apply();                          // saves and applies to every open window

private:
    QWidget* addPage(const QString& id, const QString& category, const QString& title,
                     QWidget* page, const QStringList& keywords);
    QWidget* buildColumnsPage();
    QWidget* buildMousePage();
    QWidget* buildRecursivePage();
    QWidget* buildViewsPage();
    QWidget* buildArchivesPage();
    QWidget* buildServersPage();
    QWidget* buildDragPage();
    QWidget* buildAppearancePage();
    QWidget* buildRenamePage();
    QWidget* buildTabsPage();
    QWidget* buildPreviewPage();
    QWidget* buildDualPage();
    QWidget* buildBackdropsPage();
    QWidget* buildTrayPage();
    class QCheckBox* m_trayIcon = nullptr;
    class QCheckBox* m_trayKeepRunning = nullptr;
    class QCheckBox* m_singleInstance = nullptr;
    class QCheckBox* m_autostart = nullptr;        // Start: with the login (Platform::setAutostart)
    class QCheckBox* m_autostartTray = nullptr;    //   only in the notification area (--tray)
    class QLabel* m_autostartOther = nullptr;      //   the entry starts another program file
    void applyAutostart();
    class QSpinBox* m_driveLabelChars = nullptr;   // Toolbars: the longest label of a drive button
    class QCheckBox* m_folderHandler = nullptr;    // Folders: open them with Directory Maestro (Platform::folderHandler)
    void applyFolderHandler();
    Backdrop::Spec backdropFromUi(int which) const;   // 0 = file displays, 1 = window window
    void refreshBackdropPreview(int which);
    struct BackdropUi { QLineEdit* image = nullptr; QComboBox* mode = nullptr; class QSpinBox* opacity = nullptr; QLabel* preview = nullptr; };
    BackdropUi m_backdrop[2];
    void refreshPathPreview();
    QWidget* buildAliasesPage();
    void addAliasRow(const QString& name, const QString& path, bool enabled = true);   // a check box in front: on/off
    QWidget* buildJobsPage();
    QWidget* buildUndoPage();
    QWidget* buildFindPage();
    QWidget* buildAdminPage();
    QWidget* buildSetsPage();
public:
    void refreshSets();   // the groups and their sets, after a change
private:
    QWidget* buildIconsPage();
    void fillIconThemes(const QString& select);
    void refreshIconPreview();
    QWidget* buildLanguagePage();
    void refreshDragPreview();
    void addArchiveRow(const QString& ext, const QString& library);
    void refreshArchiveStatus();
    QWidget* buildToolbarsPage();
    QWidget* buildFilterPage();
    QWidget* buildTitlePage();
    QWidget* buildStatusBarPage();
    QWidget* buildFileTypesPage();
    void showFileType(int row);    // list -> editor widgets
    void storeFileType();          // editor widgets -> m_types
    void refreshStatusPreview();
    void load(const DisplayConfig& c);
    void filter(const QString& text);
    QList<SearchHit> collectHits(QTreeWidgetItem* page, QWidget* root, const QString& needle) const;
    void clearHighlight();
    bool eventFilter(QObject* obj, QEvent* ev) override;
    void fillActionCombo(QComboBox* box);
    void addField(const QString& id, int width = 0);
    void setSortField(QTreeWidgetItem* it);
    void refreshAvailable();
    void filterFields(const QString& text);
    static void setAction(QComboBox* box, const DisplayConfig::Action& a);
    static DisplayConfig::Action action(const QComboBox* box, const DisplayConfig::Action& old);

    QTreeWidget* m_tree;
    QCheckBox* m_tabsHideSingle = nullptr;
    QCheckBox* m_previewWrap = nullptr;
    QCheckBox* m_previewLineNumbers = nullptr;
    QSpinBox* m_previewTabWidth = nullptr;
    QSpinBox* m_previewServerMB = nullptr;
    QSpinBox* m_previewTextKB = nullptr;
    QLineEdit* m_previewEnd = nullptr;
    QCheckBox* m_tabsCloseButtons = nullptr;
    QCheckBox* m_tabsRows = nullptr;
    QCheckBox* m_pathButtonsInner = nullptr;
    QCheckBox* m_tabDoubleClose = nullptr;
    QComboBox* m_tabIcons = nullptr;
    QKeySequenceEdit* m_newTabKey = nullptr;
    QString m_loadedNewTabKey;
    QHash<QString, QToolButton*> m_pathColorButtons;   // "activeBorder", ... -> button (property "color")
    QLineEdit* m_pathPreview[2] = {nullptr, nullptr};
    QLineEdit* m_search;
    QStackedWidget* m_pages;
    QHash<QString, QTreeWidgetItem*> m_pageItems;
    QHash<QTreeWidgetItem*, QStringList> m_keywords;
    QLabel* m_searchInfo;
    QList<SearchHit> m_hits;
    int m_hitPos = -1;
    QPointer<QWidget> m_highlight;      // the outline around the control found

    DisplayConfig m_loaded;
    QTreeWidget* m_available;      // every field, grouped by category
    class QCheckBox* m_propsEnabled = nullptr;   // Windows property columns
    class QCheckBox* m_propsNetwork = nullptr;
    class QCheckBox* m_propsCloud = nullptr;
    QLineEdit* m_fieldSearch;
    QTreeWidget* m_displayed;      // Field | Width | Sort
    QCheckBox* m_reverse;
    QCheckBox* m_foldersFirst;
    QHash<QString, QComboBox*> m_mouseBoxes;
    QComboBox* m_selectBy;
    QCheckBox* m_selectFolderLeft;
    QLineEdit* m_filterKey;
    QCheckBox* m_filterFolders;
    QCheckBox* m_filterCloseOnAction;
    QCheckBox* m_showHidden;
    QLineEdit* m_title;
    QLabel* m_titlePreview;
    QPlainTextEdit* m_statusDef;   // one section per line
    StatusBarWidget* m_statusPreview;
    QList<DisplayConfig::FileType> m_types;
    int m_typeRow = -1;
    bool m_typeLoading = false;
    QListWidget* m_typeList;
    QLineEdit *m_typeName, *m_typePatterns;
    QHash<QString, QComboBox*> m_typeBoxes;    // button -> command
    QHash<QString, QLineEdit*> m_typeArgs;     // button -> arguments (JSON)
    QWidget* m_typeEditor;
    QCheckBox* m_recursive;
    QSpinBox* m_depth;
    QComboBox* m_viewDefault;
    QCheckBox* m_menuHover;
    QCheckBox* m_lockToolbars;
    QSpinBox* m_thumbSize;
    QSpinBox* m_thumbWheel = nullptr;
    QComboBox* m_thumbShape = nullptr;
    QComboBox* m_sizeFormat = nullptr;
    QComboBox* m_thumbLayout = nullptr;
    QSpinBox* m_thumbGap = nullptr;
    QSpinBox* m_nameMargin = nullptr;
    QSpinBox* m_rowSpacing = nullptr;   // -1 = as the style draws them
    QCheckBox* m_altRows = nullptr;
    QToolButton* m_altColor = nullptr;   // property "color": "" = automatic
    void refreshAltColor();
    QSpinBox* m_undoSteps = nullptr;
    QSpinBox* m_serverRefresh = nullptr;
    QSpinBox* m_findKept = nullptr;
    QLineEdit* m_adminDurations = nullptr;
    QLabel* m_adminPreview = nullptr;
    QTableWidget* m_setsTable = nullptr;
    QCheckBox* m_undoTrash = nullptr;
    class QTableWidget* m_archiveTable = nullptr;
    QComboBox* m_dragImage = nullptr;
    QCheckBox* m_dragLabel = nullptr;
    class QCheckBox* m_renameInPlace = nullptr;
    class QCheckBox* m_renameOnClick = nullptr;
    QComboBox* m_renameSelect = nullptr;
    class QTableWidget* m_aliasTable = nullptr;
    class QSpinBox* m_jobsShown = nullptr;
    class QSpinBox* m_logEntries = nullptr;
    class QLineEdit* m_copyName = nullptr;   // the name of a copy (Job::copyName)
    class QLabel* m_copyNamePreview = nullptr;
    QComboBox* m_language = nullptr;
    QComboBox* m_iconTheme = nullptr;
    QLabel* m_iconPreview = nullptr;
    class QSlider* m_dragOpacity = nullptr;
    class QSpinBox* m_buttonRadius = nullptr;
    class QSpinBox* m_tooltipDelay = nullptr;
    class QCheckBox* m_expertMode = nullptr;
    class QComboBox* m_colorScheme = nullptr;
    bool expertShown() const;           // the expert mode as ticked here (before Apply too)
    void showSwitches();                // path aliases and file types: check boxes or not, after expertShown()
    QList<class QPushButton*> m_buttonSamples;
    QLabel* m_dragOpacityText = nullptr;
    QLabel* m_dragPreview = nullptr;
    QListWidget* m_dragSample = nullptr;
    QHash<QString, QLineEdit*> m_archiveLib;      // library id -> path field
    QHash<QString, QLabel*> m_archiveStatus;      // library id -> found / version / error
};
