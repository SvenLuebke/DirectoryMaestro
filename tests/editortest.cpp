// Headless test of the toolbar editor: load/save roundtrip and effect on live toolbars.
#include "../src/CommandRegistry.h"
#include "../src/DisplayConfig.h"
#include "../src/Window.h"
#include "../src/ToolbarBuilder.h"
#include "../src/ToolbarEditor.h"
#include "../src/ContextMenu.h"
#include "../src/ContextMenuEditor.h"
#include "../src/ButtonEditDialog.h"
#include <QDialogButtonBox>
#include <QFile>
#include <QCheckBox>
#include <QComboBox>
#include <QMenu>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeySequenceEdit>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <functional>
#include <QLabel>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QSettings>
#include <QStandardPaths>
#include <QToolBar>
#include <QTreeWidget>
#include <cstdio>

static int failures = 0;
static void settle() { for (int i = 0; i < 5; ++i) QApplication::processEvents(); }   // deferred deletes and the like
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QApplication::setOrganizationName("dirmaestro-test");
    QApplication::setApplicationName("dirmaestro-test");
    // Test mode redirects config/settings to a separate location (works on every platform);
    // start from a clean slate so no earlier run can influence this one.
    QStandardPaths::setTestModeEnabled(true);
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

        auto* label = ed.findChild<QLineEdit*>("labelEdit");
        auto* shortcut = ed.findChild<QKeySequenceEdit*>();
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
        auto* cmd = ed.findChild<QPlainTextEdit*>("commandEdit");
        auto* hint = ed.findChild<QLabel*>("commandHint");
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
        ed.findChild<QKeySequenceEdit*>()->setKeySequence(QKeySequence(Qt::Key_F5));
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
                if (table->topLevelItem(i)->text(3) == "No button" && table->topLevelItem(i)->text(0) != f7) return table->topLevelItem(i);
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
        CHECK(keysFile.value("hotkeys").toArray().size() == 2
              && keysFile.value("hotkeys").toArray().first().toObject().value("shortcut") == "F7"
              && keysFile.value("hotkeys").toArray().last().toObject().value("shortcut") == "Ctrl+Alt+U");
        CHECK(ToolbarBuilder::loadConfig().value("hotkeys").toArray().size() == 2);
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
        // Delete: the key without a button goes; a button only loses its key
        table->setCurrentItem(keyRow());
        ed.findChild<QPushButton*>("shortcutRemove")->click();
        CHECK(!keyRow());
        table->setCurrentItem(rowOf("nav.refresh"));
        const int before = table->topLevelItemCount();
        ed.findChild<QPushButton*>("shortcutRemove")->click();
        CHECK(!rowOf("nav.refresh") && table->topLevelItemCount() == before - 1);
        CHECK(ed.currentConfig().value("hotkeys").toArray() == ToolbarBuilder::defaultConfig().value("hotkeys").toArray());   // F7 only
        CHECK(ed.save() && ToolbarBuilder::loadConfig().value("hotkeys").toArray().size() == 1);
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
        CHECK(page && page->menus() == builtIn);   // loading and reading back changes nothing
        CHECK(page && page->selectMenu("files") && !page->selectMenu("nope"));
        CHECK(tree && tree->topLevelItem(0)->data(0, Qt::UserRole).toMap().value("command") == "item.open");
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

        // Restore Defaults on this tab: the built-in menus again (saved with Apply)
        page->restoreDefaults();
        CHECK(page->menus() == builtIn);
        CHECK(ed.save() && ToolbarBuilder::loadConfig().value("contextMenus").toObject() == builtIn);
    }

    std::printf(failures ? "%d FAILURE(S)\n" : "all editor tests passed\n", failures);
    return failures ? 1 : 0;
}
