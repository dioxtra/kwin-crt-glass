// Builds preview/index.html from template.html + the shader in src/crtshader.h,
// so the browser preview always runs the exact shader the KWin effect uses.
import { readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const header = readFileSync(join(here, "..", "src", "crtshader.h"), "utf8");
const shader = header.match(/R"GLSL\(([\s\S]*?)\)GLSL"/)[1];
const template = readFileSync(join(here, "template.html"), "utf8");
writeFileSync(join(here, "index.html"), template.replace("__SHADER__", () => shader.replace(/`/g, "\\`")));
console.log("preview/index.html written");
