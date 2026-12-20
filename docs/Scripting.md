# Scripts: what they can use

Scripts are JavaScript files (run by Qt's JavaScript engine, QJSEngine) in the scripts folder of the
configuration folder. Open it with Settings > Open Scripts Folder... or with the small button beside the
command field of the Command Editor. Every `*.js` file there is a command `script.<file name>`, found in
Customize Toolbars > Scripts, for toolbars, menus, keys, mouse buttons and file types. After adding or
removing a file: Settings > Reload Scripts.

Builds without the Qt Qml module have no scripting: the script commands then say so.

## The script file

```js
// @name Compare with the other side
// @icon edit-copy
const mine = window.source.focused, theirs = window.dest ? window.dest.focused : "";
if (!mine || !theirs) window.alert("Select a file on both sides.");
else window.exec("C:/Program Files/WinMerge/WinMergeU.exe", [mine, theirs]);
```

- `// @name ...` and `// @icon ...` in the first lines: the command's name and icon (a theme icon name).
- A script runs for the window it was started from.
- A script runs in the background: Directory Maestro keeps working while it runs, and several scripts can run
  at the same time. Its file work (`writeText`, `readText`, `list`, ...) and programs it waits for
  (`execWait`) run in the background too. What touches the window (selecting, going to a folder, the status
  bar, dialogs, `run`) is done by the window while the script waits for it. If the window is closed first,
  those calls do nothing.
- There is no time limit. Settings > Stop Scripts stops every script that is running (for example one in an
  endless loop); it ends where it is, without an error message. Scripts still running when Directory
  Maestro quits are stopped too.
- Tools > Log, tab Output, notes when a script starts and ends: `hello.js: started`, then
  `hello.js: finished after 0.4 s`, `hello.js: stopped after 12.0 s` (orange) or the error (red).
- An error stops the script and is shown with the file, line and message.
- Scripts run with your rights: only put scripts there that you trust.

## What a script sees

| Name | What it is |
|---|---|
| `window` | The functions below, for the window the script runs in. |
| `args` | The command's arguments, e.g. `script.backup to=D:\Backup` gives `args.to`. Selection codes work here too: `paths={Fd!}` gives the files selected in the destination. |
| `console` | `log`, `info`, `debug`, `warn`, `error`: lines in Tools > Log, tab Output. |

What something is reads without parentheses (`window.selected`, `window.dest.path`); what it does is a
function with parentheses (`window.select(...)`, `window.refresh()`). Functions that need a value, such as
`exists(path)`, stay functions even when they only read.

Paths come out with the system's separators. Paths going in may use either separator, and a relative path
is taken in the source folder.

## The two sides: window.source and window.dest

`window.source` is the side you work in. `window.dest` is the destination: the other side in dual-pane,
else the last used other window (as for Copy to Destination); `null` when there is none. Both are looked up
afresh each time they are read.

```js
const theirs = window.dest.selected;       // what is selected on the other side
window.source.select(["a.txt", "b.txt"]);  // select on this side
window.copy(window.selected, window.dest);
```

Each side has:

| Name | What it is or does |
|---|---|
| `path` | Its folder. |
| `selected` | The selected items (full paths). |
| `focused` | The item with the focus (`""` if none). |
| `select(namesOrPaths)` | Selects these items (names are taken in its folder) and focuses the first; returns how many were found. |
| `goTo(path)` | Opens a folder there; `false` if it is no folder. |
| `refresh()` | Reads its folder again. |

A side given where a path is expected stands for its folder: `window.copy(paths, window.dest)` copies into
the destination's folder, and `"in " + window.source` gives the folder as text.

| On `window` | What it is or does |
|---|---|
| `isDual` | Whether the window shows two sides. |
| `selected`, `focused` | The same as `window.source.selected`, `window.source.focused`. |
| `select(...)`, `goTo(...)`, `refresh()` | The same as on `window.source`. |

## Doing things in the window

| Function | What it does |
|---|---|
| `run(id, args)` | Runs any command, e.g. `run("view.sortBy", {column: "size"})`. `false` for an unknown command. |
| `newTab(path)` | Opens a folder in a new tab. |

## Talking to the user

| Function | What it does |
|---|---|
| `message(text)` | Shows text in the status bar. |
| `alert(text)` | A message box. |
| `confirm(text)` | A Yes/No question; `true` for Yes. |
| `input(prompt, text)` | Asks for a line of text; `null` when cancelled. |
| `output(text, level)` | A line in Tools > Log, tab Output; level `"warning"` (orange) or `"error"` (red). |
| `showOutput()` | Opens Tools > Log on the Output tab. |
| `clearOutput()` | Empties the Output tab. |

## Files and folders

| Function | What it does |
|---|---|
| `exists(path)`, `isDir(path)` | `true` or `false`. |
| `info(path)` | `{name, path, size, modified, isDir}` (`modified` as ISO date); `null` if it does not exist. |
| `list(dir)` | The names in a folder, hidden ones too. |
| `readText(path)` | The file's text; `null` if it cannot be read. |
| `writeText(path, text)` | Writes the text (UTF-8); `true` when it worked. |
| `mkdir(path)` | Makes the folder, with the folders above it. |
| `rename(path, newName)` | A new name in the same folder, or a new path; `false` if that name is taken. |
| `copy(paths, destDir)`, `move(paths, destDir)` | Copies or moves, through the job queue (as F5 / F6). |
| `trash(paths)` | Moves to the trash, through the job queue. |
| `batchRename(paths, options)` | As the Batch Rename dialog: `{pattern, find, replace, regex, caseSensitive, case, start, step, digits}`. |

`copy`, `move` and `trash` return at once; the jobs run in the background.

## Programs

| Function | What it does |
|---|---|
| `exec(program, args)` | Starts a program in the source folder; does not wait. `true` when it started. |
| `execWait(program, args, timeoutMs)` | Starts it and waits (30 s by default): `{exitCode, stdout, stderr}`; `exitCode` is -1 if it did not start. |

## Examples

Copy the files selected in the source into the folder selected in the destination:

```js
const target = window.dest && window.dest.selected.find(p => window.isDir(p));
if (!target) window.alert("Select a folder on the other side.");
else window.copy(window.selected, target);
```

A small report in the Output tab:

```js
window.clearOutput();
for (const name of window.list(".")) {
    const i = window.info(name);
    if (!i.isDir) console.log(i.name, i.size, "bytes");
}
window.showOutput();
```
