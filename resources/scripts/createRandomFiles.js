// @name Make Test Files
// @icon document-new
// Creates many files of random size in a new subfolder of the source folder.
const count = Number(window.input("How many files?", "4000"));
if (!count) throw "cancelled";
const maxKb = Number(window.input("Largest file in KB (smallest is 1 KB)?", "64"));
if (!maxKb) throw "cancelled";

const dir = window.source.path + "/testfiles-" + Date.now();
window.mkdir(dir);
const block = "0123456789abcdef".repeat(64);   // 1 KB of text
let failed = 0;
for (let i = 0; i < count; ++i) {
    const kb = 1 + Math.floor(Math.random() * maxKb);
    const name = dir + "/file" + String(i).padStart(5, "0") + ".txt";
    if (!window.writeText(name, block.repeat(kb))) ++failed;
}
window.message(count - failed + " files made in " + dir + (failed ? ", " + failed + " failed" : ""));
window.goTo(dir);