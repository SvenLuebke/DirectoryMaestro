// @name Hello Script
// @icon dialog-information
// An example. Every .js file in this folder is a command "script.<file name>" (Customize
// Toolbars > Scripts) for toolbars, keys, mouse buttons and file types.
// The object `qlister` has: source() dest() selected() focused() run(id, args) goTo(path)
// newTab(path) select(names) refresh() message(text) alert(text) confirm(text) input(prompt, text)
// exists(p) isDir(p) info(p) list(dir) readText(p) writeText(p, text) mkdir(p) rename(p, newName)
// copy(paths, dir) move(paths, dir) trash(paths) batchRename(paths, options) exec(program, args)
// execWait(program, args, timeoutMs). `args` holds the command's arguments; console.log() prints.

// @name Selection Report
window.clearOutput();
const sel = window.selected();
window.message(sel.length + " item(s) selected in " + window.source());
if (sel.length === 0) console.warn("Nothing selected in", window.source());
let total = 0;
for (const p of sel) {
    const i = window.info(p);
    total += i.size;
    window.output(i.name + "  " + i.size + " bytes");
}
window.output(sel.length + " item(s), " + total + " bytes");
window.showOutput();