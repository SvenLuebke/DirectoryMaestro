// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
// Headless test of the toolbar editor: load/save roundtrip and effect on live toolbars.
#include "TestResult.h"
#include "../src/TabArea.h"
#include "../src/Layouts.h"
#include "../src/FolderTab.h"
#include "../src/FilePane.h"
#include "../src/CommandRegistry.h"
#include "../src/DisplayConfig.h"
#include "../src/Window.h"
#include "../src/ToolbarBuilder.h"
#include "../src/ToolbarEditor.h"
#include "../src/ContextMenu.h"
#include "../src/ContextMenuEditor.h"
#include "../src/BarMenu.h"
#include "../src/CommandForm.h"
#include "../src/ButtonEditDialog.h"
#include "../src/CommandCompleter.h"
#include <QDialogButtonBox>
#include <QFile>
#include <QCheckBox>
#include <QComboBox>
#include <QMenu>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QJsonArray>
#include "../src/UtilsJson.h"
#include <QJsonDocument>
#include <QKeySequenceEdit>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <functional>
#include <QLabel>
#include <QToolButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QSettings>
#include <QStandardPaths>
#include <QToolBar>
#include <QTest>
#include <QDragMoveEvent>
#include <QMimeData>
#include <QTreeWidget>
#include <cstdio>

static int failures = 0;
static void settle() { for (int i = 0; i < 5; ++i) QApplication::processEvents(); }   // deferred deletes and the like
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

int main(int argc, char** argv)
{
    hideOffscreenNotes();   // the offscreen platform's notes (TestResult.h)
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QApplication::setOrganizationName("dirmaestro-test");
    QApplication::setApplicationName("dirmaestro-test");
    // Test mode redirects config/settings to a separate location (works on every platform);
    // start from a clean slate so no earlier run can influence this one.
    QStandardPaths::setTestModeEnabled(true);
    // Linux: the trash lives in the data folder, and moving to the trash fails while that folder is missing
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)).removeRecursively();
    QSettings().clear();
    CommandRegistry::instance().registerBuiltins();

    QTemporaryDir work;
    Window* window = Window::openNew(work.path());
    const QJsonObject defaults = ToolbarBuilder::defaultConfig();
    CHECK(!defaults.isEmpty());
    CHECK(QFile::exists(ToolbarBuilder::userConfigPath()));   // the first load writes the default files

    // 1. Loading the defaults into the editor and reading them back changes nothing.
    {
        ToolbarEditor ed(window);
        CHECK(QJsonDocument(ed.currentConfig()) == QJsonDocument(defaults));
    }

    // 1b. The form of "Action properties" loads and stores its own fields; the key text of the lists
    {
        CommandForm form(QStringLiteral("t"));
        const QJsonObject item{{"command", "nav.goto"}, {"args", QJsonObject{{"path", "C:/x"}}}, {"label", "To X"},
                               {"tip", "Tip"}, {"icon", "home"}, {"shortcut", "Ctrl+Alt+F8"}, {"locked", true}, {"id", "toX"}};
        form.load(item);
        QJsonObject back = item;
        form.store(back);
        CHECK(back == item);   // loading and storing changes nothing
        form.setLabel(QStringLiteral("  "));
        form.setRowVisible(CommandForm::TipRow, false);
        form.setTip(QString());
        form.store(back);
        CHECK(!back.contains("label") && back.value("tip").toString() == "Tip");   // a hidden row is not taken
        form.setCommand(QStringLiteral("nav.home"));
        form.setLocked(false);
        form.store(back);
        CHECK(back.value("command").toString() == "nav.home" && !back.contains("args") && !back.contains("id")
              && !back.contains("locked"));   // another command: its old arguments and name go
        form.setCommand(QString());
        form.store(back);
        CHECK(back.value("command").toString() == "nav.home");   // empty: the old command stays
        CHECK(ToolbarBuilder::keyText(QJsonObject{{"shortcut", "Ctrl+T"}}) == QKeySequence("Ctrl+T").toString(QKeySequence::NativeText));
        CHECK(ToolbarBuilder::keyText(QJsonObject{{"shortcut", "Ctrl+T"}, {"keyDisabled", true}}).endsWith(" (off)"));
        CHECK(ToolbarBuilder::keyText(QJsonObject{}).isEmpty());
    }

    // 2. Add a command with label + shortcut to the "buttons" bar, break the args field, save.
    {
        ToolbarEditor ed(window);
        auto* bars = ed.findChild<QListWidget*>("barList");
        auto* tree = ed.findChild<QTreeWidget*>("itemTree");
        auto* cmds = ed.findChild<QTreeWidget*>("commandList");
        CHECK(bars && tree && cmds);

        bars->setCurrentRow(1);                       // "Buttons"
        CHECK(tree->topLevelItemCount() > 0);
        tree->setCurrentItem(tree->topLevelItem(0));  // new item goes after this one

        QTreeWidgetItem* rename = nullptr;
        for (int i = 0; i < cmds->topLevelItemCount(); ++i)
            if (cmds->topLevelItem(i)->data(0, Qt::UserRole).toString() == "file.rename") rename = cmds->topLevelItem(i);
        CHECK(rename != nullptr);
        emit cmds->itemDoubleClicked(rename, 0);

        QTreeWidgetItem* added = tree->currentItem();
        CHECK(added && tree->indexOfTopLevelItem(added) == 1);

        auto* label = ed.findChild<QLineEdit*>("itemLabel");
        auto* shortcut = ed.findChild<QKeySequenceEdit*>("itemShortcut");
        CHECK(!ed.findChild<QLineEdit*>("argsEdit"));   // no JSON field any more: arguments follow the command
        label->setText("Ren");
        emit label->editingFinished();
        shortcut->setKeySequence(QKeySequence("Ctrl+Shift+R"));

        CHECK(ed.save());
    }

    // 3. The saved file has exactly that change ...
    const QJsonObject saved = ToolbarBuilder::loadConfig();
    CHECK(QFile::exists(ToolbarBuilder::userConfigPath()));
    const QJsonArray items = saved["toolbars"].toArray()[1].toObject()["items"].toArray();
    const QJsonObject item = items[1].toObject();
    CHECK(item["command"] == "file.rename");
    CHECK(item["label"] == "Ren");
    CHECK(item["shortcut"] == "Ctrl+Shift+R");
    CHECK(!item.contains("args"));
    CHECK(items.size() == defaults["toolbars"].toArray()[1].toObject()["items"].toArray().size() + 1);
    CHECK(saved["toolbars"].toArray().size() == defaults["toolbars"].toArray().size());   // other bars untouched

    // 4. ... and the running window was rebuilt with it (one bar per id, new action present).
    int buttonBars = 0;
    QToolBar* bar = nullptr;
    for (QToolBar* tb : window->findChildren<QToolBar*>())
        if (tb->objectName() == "buttons") { ++buttonBars; bar = tb; }
    CHECK(buttonBars == 1);
    QAction* ren = nullptr;
    if (bar) for (QAction* a : bar->actions()) if (a->text() == "Ren") ren = a;
    CHECK(ren != nullptr);
    if (ren) CHECK(ren->shortcut() == QKeySequence("Ctrl+Shift+R"));

    // 5. A corrupt user file falls back to the built-in defaults instead of breaking the app.
    QFile f(ToolbarBuilder::userConfigPath());
    CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write("{ this is not json");
    f.close();
    CHECK(QJsonDocument(ToolbarBuilder::loadConfig()) == QJsonDocument(defaults));
    window->reloadToolbars();   // must not crash and must rebuild from defaults
    int bars = 0;
    for (QToolBar* tb : window->findChildren<QToolBar*>()) { Q_UNUSED(tb); ++bars; }
    CHECK(bars == defaults["toolbars"].toArray().size());

    // 5a. Both open at once: what Preferences saves meanwhile survives the toolbar editor's Save
    {
        ToolbarEditor ed(window);
        DisplayConfig d = DisplayConfig::load();
        d.showHidden = !d.showHidden;
        DisplayConfig::save(d);
        CHECK(ed.save());
        CHECK(DisplayConfig::load().showHidden == d.showHidden);
        d.showHidden = !d.showHidden;
        DisplayConfig::save(d);
    }

    // 5b. A new toolbar's file: named after its title, or a name of your own; the old file goes on a rename
    {
        CHECK(ToolbarBuilder::toolbarFileName("Projekte") == "Projekte.json");
        CHECK(ToolbarBuilder::toolbarFileName(" my:bar?.JSON ") == "my_bar_.JSON");
        CHECK(ToolbarBuilder::toolbarFileName("..\\..\\x") == "_.._x.json");
        CHECK(ToolbarBuilder::toolbarFileName("setup").isEmpty() && ToolbarBuilder::toolbarFileName("  ").isEmpty());
        CHECK(ToolbarBuilder::proposedFileName("My Projects") == "toolbar_My_Projects.json");
        const QString dir = ToolbarBuilder::settingsDir();
        auto newBarNamed = [&](const QString& title, const QString& file) {
            ToolbarEditor ed(window);
            ed.findChild<QPushButton*>("newBar")->click();
            auto* t = ed.findChild<QLineEdit*>("barTitle");
            t->setText(title);
            emit t->textEdited(title);
            auto* f = ed.findChild<QLineEdit*>("barFile");
            CHECK(f && f->isEnabled() && f->placeholderText() == ToolbarBuilder::proposedFileName(title));
            if (!file.isEmpty()) { f->setText(file); emit f->textEdited(file); }
            return ed.save();
        };
        CHECK(newBarNamed("My Projects", QString()));
        CHECK(QFile::exists(dir + "/toolbar_My_Projects.json") && !QFile::exists(dir + "/toolbar_bar1.json"));
        CHECK(newBarNamed("Second", "Projekte"));
        CHECK(QFile::exists(dir + "/Projekte.json"));
        // rename a file: the old one is removed; a name another bar has is refused (red)
        {
            ToolbarEditor ed(window);
            auto* bars = ed.findChild<QListWidget*>("barList");
            bars->setCurrentRow(bars->count() - 1);
            auto* f = ed.findChild<QLineEdit*>("barFile");
            CHECK(f->text() == "Projekte.json");
            f->setText("toolbar_menus.json");
            emit f->textEdited(f->text());
            CHECK(f->styleSheet().contains("red"));
            f->setText("Renamed");
            emit f->textEdited(f->text());
            CHECK(!f->styleSheet().contains("red"));
            CHECK(ed.save());
            CHECK(QFile::exists(dir + "/Renamed.json") && !QFile::exists(dir + "/Projekte.json"));
            CHECK(QFile::exists(dir + "/toolbar_menus.json"));
        }
        // and away again: both new bars deleted, their files too
        QJsonObject cfg = ToolbarBuilder::loadConfig();
        QJsonArray bars = cfg["toolbars"].toArray();
        bars.removeLast();
        bars.removeLast();
        cfg["toolbars"] = bars;
        CHECK(ToolbarBuilder::saveUserConfig(cfg));
        CHECK(!QFile::exists(dir + "/Renamed.json") && !QFile::exists(dir + "/toolbar_My_Projects.json"));
    }

    // 6a. Arguments written after the command: read by the program, never as JSON
    {
        auto parse = [](const QString& line) {
            QString id;
            QVariantMap a;
            const bool ok = CommandRegistry::parseLine(line, &id, &a);
            return std::make_pair(ok ? id : QString(), a);
        };
        auto [id1, a1] = parse("nav.goto D:\\My Projects");   // blanks need no quotes
        CHECK(id1 == "nav.goto" && a1.size() == 1 && a1["path"] == "D:\\My Projects");
        auto [id2, a2] = parse("nav.goto \"D:\\a=b\"");
        CHECK(a2["path"] == "D:\\a=b");
        auto [id3, a3] = parse("item.run notepad.exe {path} -n workdir=C:\\Temp");
        CHECK(a3["program"] == "notepad.exe" && a3["arguments"].toStringList() == (QStringList{"{path}", "-n"}) && a3["workdir"] == "C:\\Temp");
        auto [id4, a4] = parse("Go D:\\x NEWTAB");
        CHECK(id4 == "Go" && a4["path"] == "D:\\x" && a4["newtab"] == true);
        auto [id5, a5] = parse("go up");
        CHECK(id5 == "Go" && a5.size() == 1 && a5["up"] == true);
        auto [id6, a6] = parse("view.sortBy size order=descending");
        CHECK(a6["column"] == "size" && a6["order"] == "descending");
        auto [id7, a7] = parse("file.delete confirm=false");
        CHECK(a7["confirm"].typeId() == QMetaType::Bool && !a7["confirm"].toBool());
        auto [id8, a8] = parse("file.newFolder Photos\\2026 go");
        CHECK(a8["name"] == "Photos\\2026" && a8["go"] == true);
        // and back: what formatLine writes, parseLine reads as the same arguments
        const QList<std::pair<QString, QVariantMap>> cases = {
            {"nav.goto", {{"path", "D:\\My Projects"}}},
            {"nav.goto", {{"path", "sftp://me@nas/a=b"}}},
            {"view.sortBy", {{"column", "size"}, {"order", "descending"}}},
            {"item.run", {{"program", "C:\\Program Files\\x.exe"}, {"arguments", QVariantList{"{path}", "a b"}}}},
            {"file.delete", {{"confirm", false}}},
            {"file.newFolder", {{"name", "go"}}},   // a value that looks like a switch is quoted
            {"Go", {{"path", "D:\\x"}, {"newtab", true}}},
            {"app.adminMode", {{"minutes", "15"}}},
        };
        for (const auto& [cid, cargs] : cases) {
            const QString line = CommandRegistry::formatLine(cid, cargs);
            auto [bid, bargs] = parse(line);
            if (bid != cid || bargs != cargs) { std::printf("  round trip: %s\n", qPrintable(line)); CHECK(false); }
        }
        CHECK(CommandRegistry::formatLine("nav.goto", {{"path", "D:\\x"}}) == "nav.goto D:\\x");
        // Windows paths the usual way: path arguments get Qt's form before a command sees them
        {
            const QVariantMap n = CommandRegistry::normalizePathArgs({{"path", "C:\\blub\\blubba\\huiboo"}, {"dir", "D:"},
                {"to", "sftp://me@nas/a\\b"}, {"workdir", "{dir}\\sub"}, {"name", "a\\b"}, {"files", QVariantList{"C:\\x\\y.txt"}}});
#ifdef Q_OS_WIN
            CHECK(n["path"] == "C:/blub/blubba/huiboo" && n["dir"] == "D:/" && n["files"].toList().value(0) == "C:/x/y.txt");
#else
            CHECK(n["path"] == "C:\\blub\\blubba\\huiboo" && n["dir"] == "D:");   // \ is a normal character there
#endif
            CHECK(n["to"] == "sftp://me@nas/a\\b" && n["workdir"] == "{dir}\\sub" && n["name"] == "a\\b");
        }
        CHECK(CommandRegistry::formatLine("view.sortBy", {{"column", "name"}}) == "view.sortBy name");

        // in the editor: Folder > Sort By > Size shows as one line; typing a line stores command + args
        ToolbarEditor ed(window);
        auto* bars = ed.findChild<QListWidget*>("barList");
        auto* tree = ed.findChild<QTreeWidget*>("itemTree");
        auto* cmd = ed.findChild<QPlainTextEdit*>("itemCommand");
        auto* hint = ed.findChild<QLabel*>("itemCommandStatus");
        CHECK(bars && tree && cmd && hint);
        bars->setCurrentRow(0);   // the menus
        QTreeWidgetItem* size = nullptr;
        std::function<void(QTreeWidgetItem*)> find = [&](QTreeWidgetItem* p) {
            for (int i = 0; i < p->childCount(); ++i) {
                const QVariantMap o = p->child(i)->data(0, Qt::UserRole).toMap();
                if (o.value("command") == "view.sortBy" && o.value("args").toMap().value("column") == "size") size = p->child(i);
                find(p->child(i));
            }
        };
        find(tree->invisibleRootItem());
        CHECK(size != nullptr);
        if (size) {
            tree->setCurrentItem(size);
            CHECK(cmd->toPlainText() == "view.sortBy size");
            CHECK(!hint->isHidden() && hint->text().contains("order=descending"));
            cmd->setPlainText("nav.goto D:\\Work Files");
            const QVariantMap o = size->data(0, Qt::UserRole).toMap();
            CHECK(o.value("command") == "nav.goto" && o.value("args").toMap() == (QVariantMap{{"path", "D:\\Work Files"}}));
            cmd->setPlainText("Go D:\\Work NEWTAB");   // lines stay as typed
            const QVariantMap g = size->data(0, Qt::UserRole).toMap();
            CHECK(g.value("command") == "Go D:\\Work NEWTAB" && !g.contains("args"));
            cmd->setPlainText("file.copy");
            CHECK(!size->data(0, Qt::UserRole).toMap().contains("args") && hint->isHidden());
        }

        // proposals while typing: commands for the first word, the command's switches and NAME= after it
        auto* comp = cmd->findChild<CommandCompleter*>();
        CHECK(comp != nullptr);
        if (comp) {
            auto at = [&](const QString& text) {   // the cursor at the end
                cmd->setPlainText(text);
                cmd->moveCursor(QTextCursor::End);
                return comp->proposals();
            };
            QStringList p = at("nav.go");
            CHECK(!p.isEmpty() && p.first() == "nav.goto ");   // takes a value: a blank after it
            p = at("goto");
            CHECK(p.contains("nav.goto "));                     // the part after the dot
            p = at("Go D:\\Work new");
            CHECK(p == (QStringList{"NEWTAB", "NEWWINDOW"}));
            p = at("Go D:\\Work NEWTAB n");
            CHECK(p == (QStringList{"NEWWINDOW"}));             // not twice
            p = at("view.sortBy size o");
            CHECK(p == (QStringList{"order="}));
            p = at("echo.exe {F");
            CHECK(p == (QStringList{"{F!}", "{F?}", "{Fd!}", "{Fd?}"}));   // a program: the codes only (also the destination's)
            CHECK(at("echo.exe -n").isEmpty());
            p = at("item.run notepad.exe {f");
            CHECK(p == (QStringList{"{f!}", "{f?}", "{fd!}", "{fd?}"}));
            p = at("item.run notepad.exe {fd");
            CHECK(p == (QStringList{"{fd!}", "{fd?}"}));        // the destination's alone
            CHECK(at("// nav").isEmpty() && at("nav.goto \"D:\\My go").isEmpty() && at("view.sortBy order=desc").isEmpty());
            CHECK(at("nav.goto D:\\x\n/* a\nnav").isEmpty() && !at("nav.goto D:\\x\n/* a */\nnav").isEmpty());
            // taking one replaces the whole word, also the part after the cursor
            cmd->setPlainText("view.sortBy size\nnav.go");
            cmd->moveCursor(QTextCursor::End);
            cmd->moveCursor(QTextCursor::Left);
            comp->insert("nav.goto ");
            CHECK(cmd->toPlainText() == "view.sortBy size\nnav.goto ");
            cmd->setReadOnly(true);
            CHECK(at("nav.go").isEmpty());
            cmd->setReadOnly(false);
        }
    }

    // 6. The Shortcuts tab: every key in one table; a key used twice is a conflict; double-click goes to the item
    {
        ToolbarEditor ed(window);
        auto* tabs = ed.findChild<QTabWidget*>("editorTabs");
        auto* table = ed.findChild<QTreeWidget*>("shortcutTable");
        auto* filter = ed.findChild<QLineEdit*>("shortcutFilter");
        auto* summary = ed.findChild<QLabel*>("shortcutSummary");
        CHECK(tabs && table && filter && summary && tabs->count() == 3);
        tabs->setCurrentIndex(1);
        auto rowOf = [&](const QString& command) -> QTreeWidgetItem* {
            for (int i = 0; i < table->topLevelItemCount(); ++i)
                if (table->topLevelItem(i)->text(2) == command) return table->topLevelItem(i);
            return nullptr;
        };
        QTreeWidgetItem* refresh = rowOf("nav.refresh");
        CHECK(refresh && refresh->text(0) == QKeySequence(Qt::Key_F5).toString(QKeySequence::NativeText));
        CHECK(refresh && refresh->text(3).contains(" > "));   // bar > menu
        CHECK(table->topLevelItemCount() > 20 && !rowOf("file.copy"));
        bool anyConflict = false;
        for (int i = 0; i < table->topLevelItemCount(); ++i) anyConflict |= table->topLevelItem(i)->data(0, Qt::UserRole + 2).toBool();
        CHECK(!anyConflict);   // the defaults use each key once
        // filter
        filter->setText("refresh");
        int shown = 0;
        for (int i = 0; i < table->topLevelItemCount(); ++i) shown += !table->topLevelItem(i)->isHidden();
        CHECK(shown >= 1 && shown < table->topLevelItemCount());
        filter->clear();
        // F5 also on a button: both red, the summary names the conflict
        ed.findChild<QListWidget*>("barList")->setCurrentRow(1);
        auto* tree = ed.findChild<QTreeWidget*>("itemTree");
        tree->setCurrentItem(tree->topLevelItem(0));
        ed.findChild<QKeySequenceEdit*>("itemShortcut")->setKeySequence(QKeySequence(Qt::Key_F5));
        tabs->setCurrentIndex(0);
        tabs->setCurrentIndex(1);   // filled again from the editor, not yet saved
        int red = 0;
        for (int i = 0; i < table->topLevelItemCount(); ++i) red += table->topLevelItem(i)->data(0, Qt::UserRole + 2).toBool();
        CHECK(red == 2 && summary->text().contains("more than once"));
        // double-click: the Command Editor on that entry; it says who else has the key; OK puts it back here
        refresh = rowOf("nav.refresh");
        if (refresh) emit table->itemDoubleClicked(refresh, 0);
        auto* dlg = ed.findChild<ButtonEditDialog*>();
        CHECK(dlg && dlg->isVisible() && dlg->kind() == ButtonEditDialog::Kind::Button && tabs->currentIndex() == 1);
        CHECK(dlg && dlg->windowTitle() == "Command Editor");
        auto okOf = [](QDialog* d) { return d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok); };
        if (dlg) {
            auto* note = dlg->findChild<QLabel*>("buttonShortcutNote");
            CHECK(note && !note->isHidden() && note->text().contains("Also used by"));
            CHECK(!dlg->findChild<QPushButton*>("buttonAdvanced")->isVisible());
            dlg->findChild<QKeySequenceEdit*>("buttonShortcut")->setKeySequence(QKeySequence("Ctrl+Shift+F12"));
            CHECK(note->isHidden());
            okOf(dlg)->click();
        }
        settle();
        refresh = rowOf("nav.refresh");
        CHECK(refresh && refresh->text(0) == QKeySequence("Ctrl+Shift+F12").toString(QKeySequence::NativeText) && table->currentItem() == refresh);
        red = 0;
        for (int i = 0; i < table->topLevelItemCount(); ++i) red += table->topLevelItem(i)->data(0, Qt::UserRole + 2).toBool();
        CHECK(red == 0);

        // a key without a button: New Shortcut..., a command and a key are needed. The shipped one (F7 =
        // New Folder, besides Ctrl+N in the menu) is there already
        const QString f7 = QKeySequence("F7").toString(QKeySequence::NativeText);
        auto keyRow = [&]() -> QTreeWidgetItem* {   // the new key without a button
            for (int i = 0; i < table->topLevelItemCount(); ++i)
                if (table->topLevelItem(i)->text(3) == "No button" && table->topLevelItem(i)->text(2) == "nav.up") return table->topLevelItem(i);
            return nullptr;
        };
        auto* newBtn = ed.findChild<QPushButton*>("shortcutNew");
        CHECK(newBtn);
        if (newBtn) newBtn->click();
        auto* keyDlg = ed.findChild<ButtonEditDialog*>();
        CHECK(keyDlg && keyDlg->kind() == ButtonEditDialog::Kind::Key);
        if (keyDlg) {
            CHECK(!keyDlg->findChild<QLineEdit*>("buttonIcon")->isVisible() && !keyDlg->findChild<QLineEdit*>("buttonTip")->isVisible());
            okOf(keyDlg)->click();   // nothing filled in: stays open and says why
            CHECK(keyDlg->isVisible() && keyDlg->findChild<QLabel*>("buttonCommandStatus")->text().contains("command"));
            keyDlg->findChild<QPlainTextEdit*>("buttonCommand")->setPlainText("nav.up");
            okOf(keyDlg)->click();
            CHECK(keyDlg->isVisible() && keyDlg->findChild<QLabel*>("buttonCommandStatus")->text().contains("key"));
            keyDlg->findChild<QKeySequenceEdit*>("buttonShortcut")->setKeySequence(QKeySequence("Ctrl+Alt+U"));
            keyDlg->findChild<QLineEdit*>("buttonLabel")->setText("Up quickly");
            okOf(keyDlg)->click();
        }
        settle();
        QTreeWidgetItem* up = keyRow();
        CHECK(up && up->text(1) == "Up quickly" && up->text(3) == "No button" && table->currentItem() == up);
        CHECK(ed.save());
        QJsonObject keysFile;
        {
            QFile f(ToolbarBuilder::settingsDir() + "/hotkeys.json");
            CHECK(f.open(QIODevice::ReadOnly));
            keysFile = QJsonDocument::fromJson(f.readAll()).object();
        }
        const qsizetype shippedKeys = ToolbarBuilder::defaultConfig().value("hotkeys").toArray().size();
        CHECK(keysFile.value("hotkeys").toArray().size() == shippedKeys + 1
              && keysFile.value("hotkeys").toArray().first().toObject().value("shortcut") == "F7"
              && keysFile.value("hotkeys").toArray().last().toObject().value("shortcut") == "Ctrl+Alt+U");
        CHECK(ToolbarBuilder::loadConfig().value("hotkeys").toArray().size() == shippedKeys + 1);
        bool keyWorks = false;   // the window has an action for it
        for (QAction* a : window->findChildren<QAction*>())
            keyWorks |= a->shortcut() == QKeySequence("Ctrl+Alt+U") && a->text() == "Up quickly";
        CHECK(keyWorks);
        // edit it again: a Key editor on the same entry
        up = keyRow();
        if (up) emit table->itemDoubleClicked(up, 0);
        keyDlg = ed.findChild<ButtonEditDialog*>();
        CHECK(keyDlg && keyDlg->kind() == ButtonEditDialog::Kind::Key
              && keyDlg->findChild<QPlainTextEdit*>("buttonCommand")->toPlainText() == "nav.up");
        if (keyDlg) keyDlg->reject();
        settle();
        // Clone...: a new key without a button for the same command; the original keeps its key
        {
            auto* cloneBtn = ed.findChild<QPushButton*>("shortcutClone");
            CHECK(cloneBtn);
            const int rowsBefore = table->topLevelItemCount();
            table->setCurrentItem(rowOf("nav.refresh"));
            if (cloneBtn) cloneBtn->click();
            auto* cloneDlg = ed.findChild<ButtonEditDialog*>();
            CHECK(cloneDlg && cloneDlg->kind() == ButtonEditDialog::Kind::Key
                  && cloneDlg->findChild<QPlainTextEdit*>("buttonCommand")->toPlainText() == "nav.refresh"
                  && cloneDlg->findChild<QKeySequenceEdit*>("buttonShortcut")->keySequence().isEmpty());
            if (cloneDlg) {
                cloneDlg->findChild<QKeySequenceEdit*>("buttonShortcut")->setKeySequence(QKeySequence("Ctrl+Alt+R"));
                okOf(cloneDlg)->click();
            }
            settle();
            const QString ctrlAltR = QKeySequence("Ctrl+Alt+R").toString(QKeySequence::NativeText);
            QTreeWidgetItem* copy = nullptr;
            for (int i = 0; i < table->topLevelItemCount(); ++i)
                if (table->topLevelItem(i)->text(0) == ctrlAltR) copy = table->topLevelItem(i);
            CHECK(copy && copy->text(2) == "nav.refresh" && copy->text(3) == "No button" && table->currentItem() == copy);
            int refreshRows = 0;   // the button's row is still there
            for (int i = 0; i < table->topLevelItemCount(); ++i) refreshRows += table->topLevelItem(i)->text(2) == "nav.refresh";
            CHECK(table->topLevelItemCount() == rowsBefore + 1 && refreshRows == 2);
            if (copy) { table->setCurrentItem(copy); ed.findChild<QPushButton*>("shortcutRemove")->click(); }
            CHECK(table->topLevelItemCount() == rowsBefore);
        }
        // Delete: the key without a button goes; a button only loses its key
        table->setCurrentItem(keyRow());
        ed.findChild<QPushButton*>("shortcutRemove")->click();
        CHECK(!keyRow());
        table->setCurrentItem(rowOf("nav.refresh"));
        const int before = table->topLevelItemCount();
        ed.findChild<QPushButton*>("shortcutRemove")->click();
        CHECK(!rowOf("nav.refresh") && table->topLevelItemCount() == before - 1);
        CHECK(ed.currentConfig().value("hotkeys").toArray() == ToolbarBuilder::defaultConfig().value("hotkeys").toArray());   // the shipped keys
        CHECK(ed.save() && ToolbarBuilder::loadConfig().value("hotkeys").toArray().size() == shippedKeys);
        // the toolbars as before for the next sections
        CHECK(ToolbarBuilder::saveUserConfig(ToolbarBuilder::defaultConfig()));
        Window::reloadAllToolbars();
    }

    // 7. The Context Menus tab: the menus of context_menus.json, edited and saved with the toolbars
    {
        CHECK(QFile::exists(ToolbarBuilder::settingsDir() + "/context_menus.json"));   // written with the defaults
        const QJsonObject builtIn = defaults.value("contextMenus").toObject();
        CHECK(ToolbarBuilder::loadConfig().value("contextMenus").toObject() == builtIn);
        CHECK(builtIn.value("files").toObject().value("items").toArray().first().toObject().value("command") == "item.open");

        ToolbarEditor ed(window);
        auto* tabs = ed.findChild<QTabWidget*>("editorTabs");
        CHECK(tabs && tabs->tabText(2) == "Context Menus");
        tabs->setCurrentIndex(2);
        auto* page = ed.contextMenuPage();
        auto* list = ed.findChild<QListWidget*>("contextMenuList");
        auto* tree = ed.findChild<QTreeWidget*>("contextItemTree");
        auto* cmds = ed.findChild<QTreeWidget*>("contextCommandList");
        auto* label = ed.findChild<QLineEdit*>("contextLabel");
        auto* when = ed.findChild<QComboBox*>("contextWhen");
        auto* clip = ed.findChild<QCheckBox*>("contextClipboard");
        CHECK(page && list && tree && cmds && label && when && clip);
        // the same Commands column as the Toolbars tab: a category filter too
        {
            auto* cat = ed.findChild<QComboBox*>("contextCommandCategory");
            auto* search = ed.findChild<QLineEdit*>("contextCommandSearch");
            CHECK(cat && search && cat->count() > 2 && ed.findChild<QPushButton*>("contextAddCommand"));
            if (cat && cmds) {
                cat->setCurrentIndex(1);
                const QString chosen = cat->currentData().toString();
                int shown = 0;
                bool others = false;
                for (int i = 0; i < cmds->topLevelItemCount(); ++i) {
                    QTreeWidgetItem* it = cmds->topLevelItem(i);
                    if (it->isHidden()) continue;
                    ++shown;
                    others |= it->data(0, Qt::UserRole + 1).toString() != chosen;
                }
                CHECK(shown > 0 && shown < cmds->topLevelItemCount() && !others);
                cat->setCurrentIndex(0);
            }
        }
        CHECK(page && page->menus() == builtIn);   // loading and reading back changes nothing
        CHECK(page && page->selectMenu("files") && !page->selectMenu("nope"));
        CHECK(tree && tree->topLevelItem(0)->data(0, Qt::UserRole).toMap().value("command") == "item.open");
        // the shipped Open Location is locked: outside Expert mode it can't be removed, its lock is grey
        {
            QTreeWidgetItem* loc = nullptr;
            for (int i = 0; i < tree->topLevelItemCount(); ++i)
                if (tree->topLevelItem(i)->data(0, Qt::UserRole).toMap().value("id") == "openLocation") loc = tree->topLevelItem(i);
            auto* lock = ed.findChild<QToolButton*>("contextLock");
            auto* remove = ed.findChild<QPushButton*>("contextRemove");
            CHECK(loc && lock && remove && !DisplayConfig::expert());
            if (loc && lock && remove) {
                CHECK(!loc->icon(1).isNull() && loc->toolTip(1).contains("can't be deleted"));
                tree->setCurrentItem(loc);
                CHECK(!lock->isHidden() && !lock->isEnabled() && lock->isChecked() && lock->toolTip().contains("can't be deleted"));
                CHECK(!remove->isEnabled() && remove->toolTip().contains("can't be deleted"));
                // its command can't be changed either: read-only, the codes and folder buttons greyed
                auto* cmd = ed.findChild<QPlainTextEdit*>("contextCommand");
                CHECK(cmd && cmd->isReadOnly() && cmd->toPlainText().startsWith("nav.goto")
                      && !ed.findChild<QToolButton*>("contextChooseFolder")->isEnabled());
                // the scripts folder button stays usable (it only opens the folder; not clicked here)
                auto* scripts = ed.findChild<QToolButton*>("contextOpenScripts");
                CHECK(scripts && scripts->isEnabled() && !scripts->icon().isNull() && scripts->toolTip().contains("scripts folder"));
                const int n = tree->topLevelItemCount();
                remove->click();   // greyed: nothing happens
                CHECK(tree->topLevelItemCount() == n);
                // an action that isn't locked: no lock shown, Remove can be used
                tree->setCurrentItem(tree->topLevelItem(0));
                CHECK(lock->isHidden() && remove->isEnabled() && tree->topLevelItem(0)->icon(1).isNull());
                // Expert mode: the lock is a switch, and a locked action can be removed
                DisplayConfig::setExpert(true);
                tree->setCurrentItem(loc);
                CHECK(!lock->isHidden() && lock->isEnabled() && remove->isEnabled());
                CHECK(!ed.findChild<QPlainTextEdit*>("contextCommand")->isReadOnly());   // the command can be edited
                lock->click();   // unlocked
                CHECK(!loc->data(0, Qt::UserRole).toMap().contains("locked") && loc->icon(1).isNull());
                lock->click();   // locked again
                CHECK(loc->data(0, Qt::UserRole).toMap().value("locked").toBool() && !loc->icon(1).isNull());
                DisplayConfig::setExpert(false);
                tree->setCurrentItem(tree->topLevelItem(0));
                CHECK(page->menus() == builtIn);   // as shipped again
            }
        }
        // a command after the first entry, for one folder with files on the clipboard, with a label of its own
        tree->setCurrentItem(tree->topLevelItem(0));
        QTreeWidgetItem* refresh = nullptr;
        for (int i = 0; i < cmds->topLevelItemCount(); ++i)
            if (cmds->topLevelItem(i)->data(0, Qt::UserRole) == "nav.refresh") refresh = cmds->topLevelItem(i);
        CHECK(refresh);
        if (refresh) emit cmds->itemDoubleClicked(refresh, 0);
        CHECK(tree->currentItem() == tree->topLevelItem(1));
        label->setText("Refresh Here");
        emit label->editingFinished();
        when->setCurrentIndex(5);   // One folder
        emit when->activated(5);
        clip->setChecked(true);
        CHECK(tree->topLevelItem(1)->text(2).contains("One folder"));
        // the tab menu: a separator at the end (left out when the menu is built)
        CHECK(page->selectMenu("tab"));
        tree->setCurrentItem(tree->topLevelItem(tree->topLevelItemCount() - 1));
        ed.findChild<QPushButton*>("contextAddSeparator")->click();
        CHECK(ed.save());

        const QJsonObject saved = ToolbarBuilder::loadConfig().value("contextMenus").toObject();
        const QJsonObject added = saved.value("files").toObject().value("items").toArray().at(1).toObject();
        CHECK(added == (QJsonObject{{"command", "nav.refresh"}, {"label", "Refresh Here"},
                                    {"when", QJsonArray{"single", "folder", "clipboard"}}}));
        CHECK(saved.value("tab").toObject().value("items").toArray().last().toObject().value("type") == "separator");
        CHECK(saved.value("background") == builtIn.value("background"));
        // the toolbars are untouched by it
        CHECK(ToolbarBuilder::loadConfig().value("toolbars") == ed.currentConfig().value("toolbars"));

        // the menu built from it: the entry only for one folder, and only with files on the clipboard
        QMenu* m = ContextMenu::build(window, {work.path()}, false, nullptr);
        bool hasRefresh = false;
        for (QAction* a : m->actions()) hasRefresh |= a->objectName() == "nav.refresh";
        CHECK(!hasRefresh);   // the clipboard is empty
        delete m;
        QMenu* tm = ContextMenu::buildForTab(window, window->currentTab(), nullptr);
        CHECK(tm && !tm->actions().isEmpty() && !tm->actions().last()->isSeparator());
        delete tm;

        // Right-click on a menu in the list: Restore Default of that menu alone (the tab menu keeps its change)
        {
            QString picked;
            ContextMenu::setTestHook([&](QMenu* m) {
                for (QAction* a : m->actions())
                    if (a->objectName() == "contextRestoreDefault" || a->objectName() == "barRestoreDefault") {
                        picked = a->isEnabled() ? a->objectName() : QStringLiteral("greyed");
                        a->trigger();
                    }
            });
            const QJsonObject before = page->menus();
            CHECK(before.value("files") != builtIn.value("files") && before.value("tab") != builtIn.value("tab"));
            const int filesRow = int(ContextMenu::menuIds().indexOf("files"));
            emit list->customContextMenuRequested(list->visualItemRect(list->item(filesRow)).center());
            CHECK(picked == "contextRestoreDefault");
            const QJsonObject after = page->menus();
            CHECK(after.value("files") == builtIn.value("files") && after.value("tab") == before.value("tab"));
            CHECK(tree->topLevelItemCount() == builtIn.value("files").toObject().value("items").toArray().size());

            // the same on the Toolbars tab: one toolbar back as shipped, the others keep their changes
            tabs->setCurrentIndex(0);
            auto* bars = ed.findChild<QListWidget*>("barList");
            auto* title = ed.findChild<QLineEdit*>("barTitle");
            bars->setCurrentRow(1);
            const QString shippedTitle = title->text();
            title->setText("Renamed");
            emit title->textEdited("Renamed");
            CHECK(bars->item(1)->text().startsWith("Renamed"));
            picked.clear();
            emit bars->customContextMenuRequested(bars->visualItemRect(bars->item(1)).center());
            CHECK(picked == "barRestoreDefault" && title->text() == shippedTitle && bars->item(1)->text().startsWith(shippedTitle));
            ContextMenu::setTestHook({});
            tabs->setCurrentIndex(2);
        }
        // Restore All Defaults on this tab: the built-in menus again (saved with Apply)
        page->restoreDefaults();
        CHECK(page->menus() == builtIn);
        CHECK(ed.save() && ToolbarBuilder::loadConfig().value("contextMenus").toObject() == builtIn);
        CHECK(ToolbarBuilder::loadConfig().value("toolbars") == defaults.value("toolbars"));   // the restored bar too
    }

    // 8. Switching entries off without deleting them: "disabled" (the entry), "keyDisabled" (a button's key)
    {
        DisplayConfig::setExpert(true);   // the check boxes are shown in expert mode only
        QJsonObject o{{"command", "nav.up"}};
        CHECK(ToolbarBuilder::isActive(o) && ToolbarBuilder::isKeyEnabled(o));
        ToolbarBuilder::setEnabled(o, false);
        CHECK(o.value("disabled").toBool() && !ToolbarBuilder::isActive(o));
        ToolbarBuilder::setEnabled(o, true);
        CHECK(!o.contains("disabled"));   // on is the default: not written

        // a toolbar entry: unchecked in the items tree -> left out of the bar, kept in the file
        ToolbarEditor ed(window);
        auto* bars = ed.findChild<QListWidget*>("barList");
        auto* tree = ed.findChild<QTreeWidget*>("itemTree");
        auto* tabs = ed.findChild<QTabWidget*>("editorTabs");
        CHECK(bars && tree && tabs);
        bars->setCurrentRow(1);
        const QString barId = ed.currentConfig().value("toolbars").toArray().at(1).toObject().value("id").toString();
        auto builtAt = [&](const QString& path) {   // the bar in the window has an entry from that place
            auto* tb = window->findChild<QToolBar*>(barId);
            if (!tb) return false;
            for (QAction* a : tb->actions())
                if (a->property("cfgPath").toString() == path) return true;
            return false;
        };
        QTreeWidgetItem* first = tree->topLevelItem(0);
        CHECK(first && (first->flags() & Qt::ItemIsUserCheckable) && first->checkState(0) == Qt::Checked);
        CHECK(builtAt("0"));
        if (first) first->setCheckState(0, Qt::Unchecked);
        CHECK(first && first->data(0, Qt::UserRole).toMap().value("disabled").toBool());
        CHECK(ed.save());
        settle();
        CHECK(!builtAt("0"));
        const QJsonObject saved = ToolbarBuilder::loadConfig().value("toolbars").toArray().at(1).toObject();
        CHECK(saved.value("items").toArray().at(0).toObject().value("disabled").toBool());   // still in the file
        if (first) first->setCheckState(0, Qt::Checked);
        CHECK(ed.save());
        settle();
        CHECK(builtAt("0"));

        // keys: the Shortcuts tab's check box. A key without a button goes off as a whole ...
        tabs->setCurrentIndex(1);
        auto* table = ed.shortcutTable();
        auto rowOf = [&](const QString& command) -> QTreeWidgetItem* {
            for (int i = 0; i < table->topLevelItemCount(); ++i)
                if (table->topLevelItem(i)->text(2) == command) return table->topLevelItem(i);
            return nullptr;
        };
        auto keyRowOf = [&](const QString& command) -> QTreeWidgetItem* {   // the key without a button
            for (int i = 0; i < table->topLevelItemCount(); ++i)
                if (table->topLevelItem(i)->text(2) == command && table->topLevelItem(i)->text(3) == "No button")
                    return table->topLevelItem(i);
            return nullptr;
        };
        QTreeWidgetItem* f7 = keyRowOf("file.newFolder");
        CHECK(f7 && f7->checkState(0) == Qt::Checked);
        ed.setShortcutEnabled(f7, false);
        settle();
        CHECK(ed.currentConfig().value("hotkeys").toArray().at(0).toObject().value("disabled").toBool());
        f7 = keyRowOf("file.newFolder");
        CHECK(f7 && f7->checkState(0) == Qt::Unchecked && f7->font(0).strikeOut());
        // ... a button keeps its place, only its key goes off; it clashes with nothing then
        QTreeWidgetItem* refresh = rowOf("nav.refresh");
        CHECK(refresh && refresh->text(3) != "No button");
        ed.setShortcutEnabled(refresh, false);
        settle();
        refresh = rowOf("nav.refresh");
        CHECK(refresh && refresh->checkState(0) == Qt::Unchecked);
        CHECK(ToolbarEditor::keyUsers(ed.currentConfig(), "F5").isEmpty());   // switched off: used by nobody
        CHECK(tree->currentItem() && tree->currentItem()->data(0, Qt::UserRole).toMap().value("keyDisabled").toBool()
              && tree->currentItem()->text(2).endsWith("(off)"));
        CHECK(ed.save());
        settle();
        bool f5Works = false;
        for (QAction* a : window->findChildren<QAction*>())
            f5Works |= a->shortcut() == QKeySequence(Qt::Key_F5) && a->isEnabled() && a->parent();
        CHECK(!f5Works);
        CHECK(ToolbarBuilder::saveUserConfig(ToolbarBuilder::defaultConfig()));
        Window::reloadAllToolbars();
        settle();
    }

    // 9. Context menu entries, file types and path aliases switched off
    {
        QJsonObject cfg = ToolbarBuilder::loadConfig();
        QJsonObject menus = cfg.value("contextMenus").toObject();
        QJsonObject files = menus.value("files").toObject();
        QJsonArray items = files.value("items").toArray();
        QJsonObject open = items.at(0).toObject();
        CHECK(open.value("command") == "item.open");
        ToolbarBuilder::setEnabled(open, false);
        items[0] = open;
        files["items"] = items;
        menus["files"] = files;
        cfg["contextMenus"] = menus;
        CHECK(ToolbarBuilder::saveUserConfig(cfg));
        QFile f(work.path() + "/a.txt");
        CHECK(f.open(QIODevice::WriteOnly));
        f.close();
        QMenu* m = ContextMenu::buildMenu(window, "files", {work.path() + "/a.txt"}, nullptr);
        bool hasOpen = false, hasCopy = false;
        for (QAction* a : m ? m->actions() : QList<QAction*>()) {
            hasOpen |= a->objectName() == "item.open";
            hasCopy |= a->objectName() == "edit.copyFiles";
        }
        CHECK(m && !hasOpen && hasCopy);
        delete m;
        {   // the editor shows it unchecked
            ToolbarEditor ed(window);
            auto* page = ed.contextMenuPage();
            auto* tree = ed.findChild<QTreeWidget*>("contextItemTree");
            CHECK(page && tree && page->selectMenu("files") && tree->topLevelItem(0)->checkState(0) == Qt::Unchecked);
        }
        {   // without expert mode: no check boxes; the entry that is off stays grey and struck through
            DisplayConfig::setExpert(false);
            ToolbarEditor ed(window);
            auto* page = ed.contextMenuPage();
            auto* tree = ed.findChild<QTreeWidget*>("contextItemTree");
            QTreeWidgetItem* it = page && tree && page->selectMenu("files") ? tree->topLevelItem(0) : nullptr;
            CHECK(it && !(it->flags() & Qt::ItemIsUserCheckable) && !it->data(0, Qt::CheckStateRole).isValid());
            CHECK(it && it->font(0).strikeOut() && it->toolTip(0).contains("Expert mode"));
            QTreeWidgetItem* on = tree ? tree->topLevelItem(1) : nullptr;
            CHECK(on && !on->data(0, Qt::CheckStateRole).isValid() && !on->font(0).strikeOut());
            DisplayConfig::setExpert(true);
        }
        CHECK(ToolbarBuilder::saveUserConfig(ToolbarBuilder::defaultConfig()));
        Window::reloadAllToolbars();
        settle();

        // a click button: one button on the bar, an action for each mouse button (LMB, RMB, MMB)
        {
            QDir(work.path()).mkpath("rightDir");
            QDir(work.path()).mkpath("middleDir");
            const QString rightDir = QDir::cleanPath(work.path() + "/rightDir");
            const QString middleDir = QDir::cleanPath(work.path() + "/middleDir");
            QJsonObject rightEntry{{"click", "right"}, {"shortcut", "Ctrl+Alt+F9"}}, middleEntry{{"click", "middle"}, {"label", "To Middle"}};
            ToolbarEditor::storeCommand(rightEntry, "nav.goto " + QDir::toNativeSeparators(rightDir));
            ToolbarEditor::storeCommand(middleEntry, "nav.goto " + QDir::toNativeSeparators(middleDir));
            QJsonObject cfg = ToolbarBuilder::defaultConfig();
            QJsonArray bars = cfg.value("toolbars").toArray();
            for (int b = 0; b < bars.size(); ++b) {
                QJsonObject bar = bars[b].toObject();
                if (bar.value("id") != "buttons") continue;
                QJsonArray items = bar.value("items").toArray();
                items[3] = QJsonObject{{"type", "clicks"},
                                       {"items", QJsonArray{QJsonObject{{"command", "nav.home"}}, rightEntry, middleEntry}}};
                bar["items"] = items;
                bars[b] = bar;
            }
            cfg["toolbars"] = bars;
            CHECK(ToolbarBuilder::saveUserConfig(cfg));
            Window::reloadAllToolbars();
            settle();
            QToolButton* btn = nullptr;
            QToolBar* buttonsBar = nullptr;
            for (QToolBar* tb : window->findChildren<QToolBar*>())
                if (tb->objectName() == "buttons") {
                    buttonsBar = tb;
                    for (QAction* a : tb->actions())
                        if (a->property("cfgPath").toString() == "3/0") btn = qobject_cast<QToolButton*>(tb->widgetForAction(a));
                }
            CHECK(btn && btn->toolTip().contains("Right-click:") && btn->toolTip().contains("Middle-click: To Middle"));
            // the hover info (Alt held) over it: what each mouse button does, with the command
            {
                const QString info = BarMenu::describe("buttons", "3/0");
                CHECK(info.contains("Left-click: ") && info.contains("Right-click: ") && info.contains("Middle-click: To Middle")
                      && info.contains("nav.goto") && BarMenu::describe("buttons", "3").contains("Right-click: "));
            }
            if (btn) {
                QTest::mouseClick(btn, Qt::RightButton);
                settle();
                CHECK(window->source() && QDir::cleanPath(window->source()->path()) == rightDir);
                QTest::mouseClick(btn, Qt::MiddleButton);
                settle();
                CHECK(window->source() && QDir::cleanPath(window->source()->path()) == middleDir);
                QTest::mousePress(btn, Qt::RightButton);   // let go outside the button: nothing runs
                QTest::mouseRelease(btn, Qt::RightButton, {}, QPoint(-20, -20));
                settle();
                CHECK(QDir::cleanPath(window->source()->path()) == middleDir);
                // a drop on the bar counts it as one entry (its actions are tagged "3/0", ...)
                QRect line;
                CHECK(buttonsBar && BarMenu::dropIndex(buttonsBar, btn->geometry().topLeft() + QPoint(1, btn->height() / 2), &line) == 3);
            }
            // copied on the bar (Ctrl+drop): with its actions, without their keys
            CHECK(BarMenu::moveItem("buttons", "3", "buttons", 4, true));
            settle();
            {
                QJsonArray items;
                for (const QJsonValue& v : ToolbarBuilder::loadConfig().value("toolbars").toArray())
                    if (v.toObject().value("id") == "buttons") items = v.toObject().value("items").toArray();
                const QJsonObject copy = items.at(4).toObject();
                CHECK(copy.value("type") == "clicks" && copy.value("items").toArray().size() == 3
                      && !copy.value("items").toArray().at(1).toObject().contains("shortcut"));
                CHECK(items.at(3).toObject().value("items").toArray().at(1).toObject().value("shortcut") == "Ctrl+Alt+F9");
            }
            {   // the editor: a container like a menu, its actions marked LMB / RMB / MMB, the mouse button to choose
                ToolbarEditor ed(window);
                auto* tree = ed.findChild<QTreeWidget*>("itemTree");
                auto* click = ed.findChild<QComboBox*>("clickButton");
                CHECK(tree && click && ed.selectItem("buttons", "3"));
                QTreeWidgetItem* box = tree ? tree->currentItem() : nullptr;
                CHECK(box && box->text(1).contains("(3-click button)") && box->childCount() == 3);
                CHECK(box && box->child(0)->text(1).startsWith("LMB ") && box->child(1)->text(1).startsWith("RMB ")
                      && box->child(2)->text(1) == "MMB To Middle");
                CHECK(ed.selectItem("buttons", "3/1") && click && !click->isHidden() && click->currentData() == "right");
                if (click) click->setCurrentIndex(click->findData("middle"));
                CHECK(box && box->child(1)->text(1).startsWith("MMB "));
                QJsonObject stored;
                for (const QJsonValue& v : ed.currentConfig().value("toolbars").toArray())
                    if (v.toObject().value("id") == "buttons") stored = v.toObject().value("items").toArray().at(3).toObject();
                CHECK(stored.value("type") == "clicks" && stored.value("items").toArray().at(1).toObject().value("click") == "middle");
                CHECK(ed.selectItem("buttons", "2") && click && click->isHidden());   // a plain button: no such field
                // Ctrl+drop in the tree clones: with its actions, their keys left behind
                auto* itemTree = qobject_cast<ItemTree*>(tree);
                CHECK(itemTree && box && !box->child(1)->text(2).isEmpty());
                if (itemTree && box) {
                    QTreeWidgetItem* copy = itemTree->cloneTo(box, nullptr, 0);
                    CHECK(copy && copy != box && copy->childCount() == 3 && tree->currentItem() == copy);
                    CHECK(copy && copy->child(1)->text(2).isEmpty() && !copy->child(1)->data(0, Qt::UserRole).toMap().contains("shortcut"));
                    CHECK(copy && copy->child(1)->text(1).startsWith("MMB ") && copy->text(1).contains("(3-click button)"));
                    CHECK(!box->child(1)->text(2).isEmpty());   // the original keeps its key
                }
                // + Click Button, then commands into it: the first is the left click, the next the right
                QPushButton* add = nullptr;
                for (QPushButton* b : ed.findChildren<QPushButton*>()) if (b->text() == "+ 3-Click Button") add = b;
                auto* list = ed.findChild<QTreeWidget*>("commandList");
                QTreeWidgetItem* up = nullptr;
                for (int i = 0; list && i < list->topLevelItemCount(); ++i)
                    if (list->topLevelItem(i)->data(0, Qt::UserRole) == "nav.up") up = list->topLevelItem(i);
                CHECK(add && up);
                if (add && up) {
                    add->click();
                    QTreeWidgetItem* made = tree->currentItem();
                    CHECK(made && made->text(1) == "3-click button");
                    emit list->itemDoubleClicked(up, 0);
                    emit list->itemDoubleClicked(up, 0);
                    CHECK(made && made->childCount() == 2 && made->child(0)->text(1).startsWith("LMB ")
                          && made->child(1)->text(1).startsWith("RMB ") && made->text(1).contains("(3-click button)"));
                }
                // dragging over the list: a clear mark where it would go (a line between items, a frame around
                // a 3-click button it would go into), gone when the drag leaves
                ed.show();
                settle();
                QTreeWidgetItem* made = tree->currentItem();
                while (made && made->parent()) made = made->parent();
                QTreeWidgetItem* plainItem = nullptr;
                for (int i = 0; i < tree->topLevelItemCount(); ++i)
                    if (!(tree->topLevelItem(i)->flags() & Qt::ItemIsDropEnabled)) { plainItem = tree->topLevelItem(i); break; }
                CHECK(itemTree && made && plainItem && ToolbarBuilder::isClickButton(QJsonObject::fromVariantMap(made->data(0, Qt::UserRole).toMap())));
                if (itemTree && made && plainItem) {
                    QMimeData mime;
                    mime.setData(CommandList::mimeFormat(), "nav.up");
                    auto dragTo = [&](const QPoint& at) {
                        QDragEnterEvent enter(dragPos(at), Qt::CopyAction, &mime, Qt::LeftButton, {});
                        QApplication::sendEvent(tree->viewport(), &enter);
                        QDragMoveEvent move(dragPos(at), Qt::CopyAction, &mime, Qt::LeftButton, {});
                        QApplication::sendEvent(tree->viewport(), &move);
                    };
                    const QRect plainRect = tree->visualItemRect(plainItem);
                    dragTo(QPoint(40, plainRect.top() + 1));   // the upper edge of a plain button: above it
                    CHECK(!itemTree->dropMark().isEmpty() && !itemTree->dropMarkOnto()
                          && qAbs(itemTree->dropMark().center().y() - plainRect.top()) <= 2
                          && itemTree->dropMark().width() == tree->viewport()->width());
                    const QRect madeRect = tree->visualItemRect(made);
                    dragTo(QPoint(40, madeRect.center().y()));   // the middle of a 3-click button: into it
                    CHECK(itemTree->dropMarkOnto() && itemTree->dropMark().contains(madeRect.center()));
                    QDragLeaveEvent leave;
                    QApplication::sendEvent(tree->viewport(), &leave);
                    CHECK(itemTree->dropMark().isEmpty());
                }
            }
            window->source()->goTo(work.path());
            CHECK(ToolbarBuilder::saveUserConfig(ToolbarBuilder::defaultConfig()));
            Window::reloadAllToolbars();
            settle();
        }

        // a key for a context menu entry (Tabs > Duplicate): set in the editor, works in the window
        {
            ToolbarEditor ed(window);
            auto* page = ed.contextMenuPage();
            auto* tree = ed.findChild<QTreeWidget*>("contextItemTree");
            auto* keyEdit = ed.findChild<QKeySequenceEdit*>("contextShortcut");
            CHECK(page && tree && keyEdit && page->selectMenu("tab"));
            int dup = -1;
            for (int i = 0; tree && i < tree->topLevelItemCount(); ++i)
                if (tree->topLevelItem(i)->data(0, Qt::UserRole).toMap().value("command") == "tab.duplicate") dup = i;
            CHECK(dup >= 0 && page->selectEntry("tab", QString::number(dup)));
            if (keyEdit) keyEdit->setKeySequence(QKeySequence("Ctrl+Alt+D"));
            CHECK(tree && tree->currentItem()->data(0, Qt::UserRole).toMap().value("shortcut") == "Ctrl+Alt+D");
            CHECK(ed.currentConfig().value("contextMenus").toObject().value("tab").toObject().value("items").toArray()
                      .at(dup).toObject().value("shortcut") == "Ctrl+Alt+D");
            // listed on the Shortcuts tab, where it clashes like any other key
            CHECK(ToolbarEditor::keyUsers(ed.currentConfig(), "Ctrl+Alt+D").size() == 1);
            CHECK(ed.save());
        }
        settle();
        QAction* dupKey = nullptr;
        for (QAction* a : window->actions())
            if (a->shortcut() == QKeySequence("Ctrl+Alt+D")) dupKey = a;
        CHECK(dupKey);
        const int tabsBefore = window->tabs()->count();
        if (dupKey) dupKey->trigger();
        settle();
        CHECK(window->tabs()->count() == tabsBefore + 1);
        QMenu* tm = ContextMenu::buildForTab(window, window->currentTab(), nullptr);
        bool shown = false;
        for (QAction* a : tm->actions()) shown |= a->objectName() == "tab.duplicate" && a->text().contains('\t');
        CHECK(shown);   // the menu shows the key
        delete tm;
        {   // switched off on the Shortcuts tab: the key does nothing, the entry stays
            ToolbarEditor ed(window);
            ed.findChild<QTabWidget*>("editorTabs")->setCurrentIndex(1);
            auto* table = ed.shortcutTable();
            QTreeWidgetItem* row = nullptr;
            for (int i = 0; i < table->topLevelItemCount(); ++i)
                if (table->topLevelItem(i)->text(0) == QKeySequence("Ctrl+Alt+D").toString(QKeySequence::NativeText))
                    row = table->topLevelItem(i);
            CHECK(row && row->text(3).startsWith("Context menu"));
            ed.setShortcutEnabled(row, false);
            settle();
            CHECK(ToolbarEditor::keyUsers(ed.currentConfig(), "Ctrl+Alt+D").isEmpty());
            CHECK(ed.save());
        }
        settle();
        dupKey = nullptr;
        for (QAction* a : window->actions())
            if (a->shortcut() == QKeySequence("Ctrl+Alt+D")) dupKey = a;
        CHECK(!dupKey);
        CHECK(ToolbarBuilder::saveUserConfig(ToolbarBuilder::defaultConfig()));
        Window::reloadAllToolbars();
        settle();

        // environment variables in commands: filled in when the command runs; one not set stays as typed
        {
            qputenv("DM_TEST_DIR", QDir::toNativeSeparators(work.path()).toLocal8Bit());
#ifdef Q_OS_WIN
            const QString var = "%DM_TEST_DIR%", unset = "%DM_NOT_SET_X%";
#else
            const QString var = "$DM_TEST_DIR", unset = "${DM_NOT_SET_X}";
#endif
            CHECK(CommandRegistry::expandEnvironment("a " + var + " " + unset + " 50%")
                  == "a " + QDir::toNativeSeparators(work.path()) + " " + unset + " 50%");
            window->runCommand("nav.goto " + var, {});
            settle();
            CHECK(QDir(window->source()->path()) == QDir(work.path()));
            window->runCommand(QStringLiteral("nav.goto"), {{"path", QDir::homePath()}});
            settle();
        }

        // a typed path that does not open stays in the path field (to be corrected), until a folder opens
        {
            FilePane* p = window->source();
            auto* edit = p->findChild<QLineEdit*>("pathEdit");
            CHECK(edit);
            if (edit) {
                const QString before = p->path();
                const QString bad = QDir::toNativeSeparators(work.path() + "/does-not-exist");
                p->editPath();
                edit->setText(bad);
                emit edit->returnPressed();
                settle();
                CHECK(p->path() == before && p->editingPath() && edit->text() == bad);
                p->showPathButtons();   // leaving the field (focus elsewhere) keeps it too
                CHECK(p->editingPath() && edit->text() == bad);
                auto* banner = p->findChild<QLabel*>("remoteBanner");
                CHECK(banner && banner->isVisible() && banner->text().contains("not found"));
                edit->setText(QDir::toNativeSeparators(work.path()));
                emit edit->returnPressed();
                settle();
                CHECK(!p->editingPath() && QDir(p->path()) == QDir(work.path()));
            }
        }

#ifdef Q_OS_WIN
        // a WSL folder: Qt's file model cannot show it, so it is refused with a message, not shown empty
        // (only where WSL has a distribution)
        {
            QString wsl;
            for (const QString& d : {"Debian", "Ubuntu", "kali-linux", "openSUSE-Leap-15.6"})
                if (QFileInfo("//wsl.localhost/" + d).isDir()) { wsl = "\\\\wsl.localhost\\" + d; break; }
            if (!wsl.isEmpty()) {
                FilePane* p = window->source();
                auto* edit = p->findChild<QLineEdit*>("pathEdit");
                auto* banner = p->findChild<QLabel*>("remoteBanner");
                const QString before = p->path();
                p->editPath();
                edit->setText(wsl);
                emit edit->returnPressed();
                for (int i = 0; i < 100 && !(banner->isVisible() && banner->text().contains("can't be shown")); ++i) settle();
                CHECK(banner->isVisible() && banner->text().contains("can't be shown"));
                CHECK(p->path() == before && edit->text() == wsl);
                auto* action = p->findChild<QToolButton*>("bannerAction");   // not clicked: it would map a drive here
                CHECK(action && action->isVisible() && action->text() == "Open as Drive");
                CHECK(action && banner->geometry().right() < action->geometry().left());   // beside the text, not on it
                edit->setText(QDir::toNativeSeparators(before));
                emit edit->returnPressed();
                settle();
            } else {
                std::printf("(no WSL distribution: WSL check skipped)\n");
            }
        }
#endif

        // the message above the list ("... cannot be reached") can be closed
        {
            auto* banner = window->source()->findChild<QLabel*>("remoteBanner");
            auto* close = window->source()->findChild<QToolButton*>("bannerClose");
            CHECK(banner && close);
            if (banner && close) {
                QWidget* box = close->parentWidget();   // the bar: the text, then its buttons
                box->show();
                close->show();
                settle();
                CHECK(banner->isVisible() && banner->geometry().right() < close->geometry().left());   // beside the text
                close->click();
                CHECK(!banner->isVisible() && box->isHidden());
            }
        }

        // the session: every open window with both sides' folders and dual pane, back in new windows, the
        // SOURCE window again the SOURCE window
        {
            window->setDual(true);
            window->newTab(work.path(), 1);
            Window* other = Window::openNew(QDir::tempPath());   // activated last: the SOURCE window
            settle();
            QList<Window*> open;
            for (Window* w : Window::all()) if (w->isVisible()) open << w;
            CHECK(Window::sourceWindow() == other);
            other->source()->openFilterBar("*.tmp");   // a pinned filter and the recent filters come back too
            other->source()->setFilterPinned(true);
            FilePane::setFilterHistory({"*.tmp", "old"});
            Layouts::saveSession();
            FilePane::setFilterHistory({});
            const QJsonArray saved = UtilsJson::read(Layouts::sessionFile()).value("windows").toArray();
            CHECK(saved.size() == open.size());
            CHECK(!saved.isEmpty() && QDir(saved.last().toObject().value("tabs")[0]["path"].toString()) == QDir(QDir::tempPath()));
            const QList<Window*> before = Window::all();
            Window* w2 = Window::openNew(QDir::homePath());
            CHECK(Layouts::restoreSession(w2) == open.size());
            settle();
            QList<Window*> made;
            for (Window* w : Window::all()) if (!before.contains(w)) made << w;
            CHECK(made.size() == open.size());
            Window* src = Window::sourceWindow();
            CHECK(made.contains(src) && src->source() && QDir(src->source()->path()) == QDir(QDir::tempPath()));
            CHECK(src->source()->filterPinned() && src->source()->filterText() == "*.tmp");
            CHECK(FilePane::filterHistory() == (QStringList{"*.tmp", "old"}));
            Window* copy = nullptr;   // the copy of window: dual, the work folder on the right
            for (Window* w : made)
                if (w->isDual() && w->currentTab(1) && QDir(w->currentTab(1)->pane()->path()) == QDir(work.path())) copy = w;
            CHECK(copy && copy->tabs(1)->count() == window->tabs(1)->count() && copy->tabs(0)->count() == window->tabs(0)->count());
            // a session of earlier versions: one window, its entries at the top
            UtilsJson::write(Layouts::sessionFile(), Layouts::capture(window, true));
            Window* w3 = Window::openNew(QDir::homePath());
            CHECK(Layouts::restoreSession(w3) == 1 && w3->isDual());
            for (Window* w : made) w->close();
            w3->close();
            other->close();
            settle();
            // closing one of several windows leaves the session alone (the last one open saves it)
            UtilsJson::write(Layouts::sessionFile(), QJsonObject{{"windows", QJsonArray()}});
            Window* extra = Window::openNew(QDir::tempPath());
            settle();
            extra->close();
            settle();
            CHECK(UtilsJson::read(Layouts::sessionFile()).value("windows").toArray().isEmpty());
            window->setDual(false);
        }

        DisplayConfig dc;
        DisplayConfig::FileType t;
        t.name = "XYZ";
        t.patterns = {"*.xyz"};
        t.mouse["double"] = DisplayConfig::Action{"nav.up", {}};
        dc.fileTypes = {t};
        CHECK(dc.fileAction("a.xyz", "double").command == "nav.up");
        dc.fileTypes[0].enabled = false;   // kept, but no file is of this type
        CHECK(dc.fileAction("a.xyz", "double").command != "nav.up");
        const QJsonObject j = dc.toJson();
        CHECK(j.value("fileTypes").toArray().at(0).toObject().value("disabled").toBool());
        CHECK(DisplayConfig::fromJson(j).fileTypes == dc.fileTypes);
    }

    // Actions to another toolbar: dropped onto it in the toolbar list (ContainerList), with Ctrl as copies;
    // commands from the command list too. The same list and tree for the context menus.
    {
        ToolbarEditor ed(window);
        ed.show();
        QApplication::processEvents();
        auto* bars = ed.findChild<ContainerList*>("barList");
        auto* tree = ed.findChild<QTreeWidget*>("itemTree");
        CHECK(bars && tree && bars->count() >= 3);
        auto items = [&](int row) { return ed.currentConfig().value("toolbars").toArray().at(row).toObject().value("items").toArray(); };
        auto ids = [&](int row) {
            QStringList out;
            for (const QJsonValue& v : items(row)) out << v.toObject().value("command").toString();
            return out;
        };
        bars->setCurrentRow(1);
        QTreeWidgetItem* pick = nullptr;
        for (int i = 0; i < tree->topLevelItemCount() && !pick; ++i) {
            QTreeWidgetItem* it = tree->topLevelItem(i);
            if (ItemTree::mayRemove(it) && !QJsonObject::fromVariantMap(it->data(0, Qt::UserRole).toMap()).value("command").toString().isEmpty()) pick = it;
        }
        CHECK(pick);
        const QString cmd = QJsonObject::fromVariantMap(pick->data(0, Qt::UserRole).toMap()).value("command").toString();
        const QStringList before1 = ids(1), before2 = ids(2);
        tree->setCurrentItem(pick);
        CHECK(bars->moveTo(1, false) == 0);                  // the toolbar it is on already
        CHECK(bars->moveTo(2, false) == 1);
        CHECK(bars->currentRow() == 2 && ids(2) == before2 + QStringList{cmd} && ids(1).size() == before1.size() - 1);
        CHECK(tree->currentItem() == tree->topLevelItem(tree->topLevelItemCount() - 1) && tree->currentItem()->isSelected());
        CHECK(bars->moveTo(1, true) == 1);                    // Ctrl: a copy, without keys
        CHECK(bars->currentRow() == 1 && ids(1).last() == cmd && ids(2).last() == cmd);
        CHECK(!items(1).last().toObject().contains("shortcut"));
        // a command dropped onto a toolbar in the list: at its end; the toolbar is marked while dragged over
        QMimeData md;
        md.setData(CommandList::mimeFormat(), "nav.home");
        const QPoint at = bars->visualItemRect(bars->item(2)).center();
        QDragEnterEvent enter(at, Qt::CopyAction | Qt::MoveAction, &md, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bars->viewport(), &enter);   // Qt sends the rest only to the widget that took this
        CHECK(enter.isAccepted());
        QDragMoveEvent move(at, Qt::CopyAction | Qt::MoveAction, &md, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bars->viewport(), &move);
        CHECK(move.isAccepted() && bars->dropRow() == 2);
        QDropEvent drop(QPointF(at), Qt::CopyAction | Qt::MoveAction, &md, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bars->viewport(), &drop);
        CHECK(bars->dropRow() == -1 && bars->currentRow() == 2 && ids(2).last() == "nav.home");
        QMimeData other;
        other.setText("x");
        QDragEnterEvent strange(at, Qt::CopyAction, &other, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bars->viewport(), &strange);
        CHECK(!strange.isAccepted() && bars->dropRow() == -1);   // neither buttons nor a command

        // the Context Menus tab: the same list and tree
        ContextMenuPage* page = ed.contextMenuPage();
        auto* menus = page->findChild<ContainerList*>("contextMenuList");
        auto* ctree = page->findChild<ItemTree*>("contextItemTree");
        CHECK(menus && ctree && menus->count() >= 2);
        auto entries = [&](int row) {
            const QString id = ContextMenu::menuIds().value(row);
            QStringList out;
            for (const QJsonValue& v : page->menus().value(id).toObject().value("items").toArray())
                out << v.toObject().value("command").toString();
            return out;
        };
        menus->setCurrentRow(0);
        QTreeWidgetItem* entry = nullptr;
        for (int i = 0; i < ctree->topLevelItemCount() && !entry; ++i)
            if (ItemTree::mayRemove(ctree->topLevelItem(i)) && !ItemTree::entryOf(ctree->topLevelItem(i)).value("command").toString().isEmpty())
                entry = ctree->topLevelItem(i);
        CHECK(entry);
        const QString entryCmd = ItemTree::entryOf(entry).value("command").toString();
        const QStringList m0 = entries(0), m1 = entries(1);
        ctree->setCurrentItem(entry);
        CHECK(menus->moveTo(1, false) == 1);
        CHECK(menus->currentRow() == 1 && entries(1) == m1 + QStringList{entryCmd} && entries(0).size() == m0.size() - 1);
        CHECK(ItemTree::entryOf(ctree->currentItem()).value("command").toString() == entryCmd);
        menus->addTo(0, "nav.home");
        CHECK(menus->currentRow() == 0 && entries(0).last() == "nav.home");
    }

    return testResult(failures, "all editor tests passed");
}
