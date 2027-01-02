// Builds Kannu's own copy of marmot-ts into one file for a page, `src/web/build/marmot.js`.
// `src/docs/web.md`, under The copy of marmot-ts, says how the copy is kept.
//
//   node build.mjs          fetches the pinned sources, applies Kannu's change and builds
//   node build.mjs --test   also checks the types and runs the tests of both, about 2 minutes
//   node build.mjs --save   writes what was edited in the build folder back beside this file
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import fs from "node:fs";
import { createRequire } from "node:module";
import path from "node:path";
import { pathToFileURL } from "node:url";
import { gzipSync } from "node:zlib";

// Git checks a fetched commit against its hash, and the lock file of marmot-ts holds one for every
// package.
const SOURCES = [
  {
    // v0.10.0
    folder: ".",
    url: "https://github.com/marmot-protocol/marmot-ts.git",
    commit: "000879ef66cef102af6c689d3e93ad31bcb06350",
  },
  {
    folder: "ts-mls",
    url: "https://github.com/hzrd149/ts-mls.git",
    commit: "186a0a7accd760f161eba2ccb03bae6d01b44ff8",
  },
];
const PNPM = {
  url: "https://registry.npmjs.org/pnpm/-/pnpm-10.34.10.tgz",
  sha512: "0/VP2B0ZRYbSINWus5ieYnqjzQrYomFiuuKkpuCkF41emQVtjTP2MDSwYz2pQsf1n4Q7q6Nxapg3qCbJqqAeSg==",
};
// The rule on licences is in src/CLAUDE.md. The Unlicense asks for nothing at all.
const ALLOWED = ["MIT", "Apache-2.0", "BSD-2-Clause", "BSD-3-Clause", "ISC", "0BSD", "Unlicense"];

const HERE = import.meta.dirname;
const BUILD = path.join(HERE, "..", "build");
const COPY = path.join(BUILD, "marmot-ts");
// Kannu's change to each checkout, and what of the checkout it may touch.
const PATCHES = [
  { file: path.join(HERE, "kannu.patch"), folder: COPY, paths: ["src", "docs", "CHANGELOG.md"] },
  { file: path.join(HERE, "ts-mls.patch"), folder: path.join(COPY, "ts-mls"), paths: ["src", "test"] },
];
const ADDED = path.join(HERE, "added");
// What the last run applied, so that a change pulled from the repository replaces it and an edit
// made in the build folder is never lost.
const APPLIED = path.join(BUILD, "applied.json");

const run = (command, args, options = {}) =>
  execFileSync(command, args, { cwd: COPY, encoding: "utf8", maxBuffer: 2 ** 28, ...options });
const git = (...args) => run("git", args);

// Everything pnpm keeps goes in the build folder too.
const home = path.join(BUILD, "pnpm-home");
const environment = {
  ...process.env,
  CI: "1",
  PNPM_HOME: home,
  XDG_DATA_HOME: path.join(home, "data"),
  XDG_CACHE_HOME: path.join(home, "cache"),
  XDG_STATE_HOME: path.join(home, "state"),
  XDG_CONFIG_HOME: path.join(home, "config"),
  npm_config_store_dir: path.join(home, "store"),
};
const pnpm = (...args) =>
  run(process.execPath, [path.join(BUILD, "pnpm", "package", "bin", "pnpm.cjs"), ...args], {
    env: environment,
    stdio: "inherit",
  });

function filesUnder(folder) {
  if (!fs.existsSync(folder)) return [];
  return fs
    .readdirSync(folder, { recursive: true, withFileTypes: true })
    .filter((entry) => entry.isFile())
    .map((entry) => path.relative(folder, path.join(entry.parentPath, entry.name)))
    .sort();
}

// A change is the patch to each checkout's own files, and the files that marmot-ts does not have.
const readAll = (folder, names) =>
  Object.fromEntries(names.map((name) => [name, fs.readFileSync(path.join(folder, name), "utf8")]));
const savedChange = () => ({
  patches: PATCHES.map(({ file }) => fs.readFileSync(file, "utf8")),
  added: readAll(ADDED, filesUnder(ADDED)),
});
const currentChange = () => ({
  patches: PATCHES.map(({ folder, paths }) =>
    git("-C", folder, "diff", "--no-color", "--no-ext-diff", "--abbrev=12", "HEAD", "--", ...paths),
  ),
  added: readAll(COPY, git("ls-files", "--others", "--exclude-standard", "src").split("\n").filter(Boolean).sort()),
});
const isSame = (one, other) => JSON.stringify(one) === JSON.stringify(other);

function fetchSources() {
  for (const { folder, url, commit } of SOURCES) {
    const target = path.join(COPY, folder);
    const at = (...args) => execFileSync("git", ["-C", target, ...args], { encoding: "utf8" }).trim();
    if (!fs.existsSync(path.join(target, ".git"))) {
      fs.mkdirSync(target, { recursive: true });
      at("init", "--quiet");
    } else if (at("rev-parse", "HEAD") === commit) continue;
    console.log(`fetching ${url} at ${commit.slice(0, 8)}`);
    at("fetch", "--quiet", "--depth", "1", url, commit);
    at("switch", "--quiet", "--detach", commit);
  }
}

function applyChange() {
  const saved = savedChange();
  const current = currentChange();
  if (isSame(current, saved)) return;
  const nothing = { patches: PATCHES.map(() => ""), added: {} };
  const applied = fs.existsSync(APPLIED) ? JSON.parse(fs.readFileSync(APPLIED, "utf8")) : nothing;
  if (!isSame(current, nothing) && !isSame(current, applied))
    throw new Error(`${COPY} holds edits that the patches and added/ lack: --save writes them there`);
  for (const name of Object.keys(current.added)) fs.rmSync(path.join(COPY, name));
  for (const [index, { folder, paths }] of PATCHES.entries()) {
    git("-C", folder, "restore", "--source", "HEAD", "--staged", "--worktree", ...paths);
    if (saved.patches[index]) run("git", ["-C", folder, "apply", "-"], { input: saved.patches[index] });
  }
  for (const [name, text] of Object.entries(saved.added)) {
    fs.mkdirSync(path.dirname(path.join(COPY, name)), { recursive: true });
    fs.writeFileSync(path.join(COPY, name), text);
  }
  fs.writeFileSync(APPLIED, JSON.stringify(currentChange()));
}

function saveChange() {
  const { patches, added } = currentChange();
  for (const [index, { file }] of PATCHES.entries()) fs.writeFileSync(file, patches[index]);
  fs.rmSync(ADDED, { recursive: true, force: true });
  for (const [name, text] of Object.entries(added)) {
    fs.mkdirSync(path.dirname(path.join(ADDED, name)), { recursive: true });
    fs.writeFileSync(path.join(ADDED, name), text);
  }
  fs.writeFileSync(APPLIED, JSON.stringify({ patches, added }));
  console.log(`saved the patches and ${Object.keys(added).length} added files`);
}

async function installPackages() {
  const folder = path.join(BUILD, "pnpm");
  if (!fs.existsSync(folder)) {
    const response = await fetch(PNPM.url);
    if (!response.ok) throw new Error(`${PNPM.url} answered ${response.status}`);
    const archive = Buffer.from(await response.arrayBuffer());
    if (createHash("sha512").update(archive).digest("base64") !== PNPM.sha512)
      throw new Error("pnpm's archive is not the pinned one");
    fs.mkdirSync(folder);
    execFileSync("tar", ["-xzf", "-", "-C", folder], { input: archive });
  }
  // No package's own script runs.
  if (!fs.existsSync(path.join(COPY, "node_modules", ".modules.yaml")))
    pnpm("install", "--frozen-lockfile", "--ignore-scripts", "--filter", ".", "--filter", "ts-mls");
  // marmot-ts reads ts-mls as built, so a change to it takes a build of its own.
  const builtFrom = path.join(COPY, "ts-mls", "dist", "kannu.patch");
  const [, change] = currentChange().patches;
  if (fs.existsSync(builtFrom) && fs.readFileSync(builtFrom, "utf8") === change) return;
  pnpm("--filter", "ts-mls", "run", "build");
  fs.writeFileSync(builtFrom, change);
}

// The modules a package may load, by the folder it is installed in.
const besides = (name) => path.dirname(fs.realpathSync(path.join(COPY, "node_modules", name)));
const fromCopy = createRequire(path.join(COPY, "package.json"));
const esbuildOf = () => {
  const vite = createRequire(fromCopy.resolve("vitest/package.json"));
  return createRequire(vite.resolve("vite/package.json")).resolve("esbuild");
};

// The package a bundled file belongs to: its folder, name, version and licence texts.
function packageOf(file) {
  for (let folder = path.dirname(file); folder !== path.dirname(folder); folder = path.dirname(folder)) {
    const about = path.join(folder, "package.json");
    if (fs.existsSync(about)) {
      const { name, version, license } = JSON.parse(fs.readFileSync(about, "utf8"));
      if (name && version) {
        const texts = fs.readdirSync(folder).filter((entry) => /^(licen[cs]e|notice)/i.test(entry));
        return { folder, name, version, license, texts };
      }
    }
  }
  throw new Error(`${file} belongs to no package`);
}

function licences(files) {
  const packages = new Map();
  for (const file of files) {
    if (file.startsWith("no-node:") || path.resolve(COPY, file).startsWith(HERE)) continue;
    const found = packageOf(path.resolve(COPY, file));
    packages.set(`${found.name} ${found.version}`, found);
  }
  const parts = [];
  for (const [name, found] of [...packages].sort(([one], [other]) => (one < other ? -1 : 1))) {
    if (!ALLOWED.includes(found.license)) throw new Error(`${name} is under ${found.license}`);
    const texts = found.texts.map((text) => fs.readFileSync(path.join(found.folder, text), "utf8").trim());
    parts.push([`${name}, ${found.license}`, ...texts].join("\n\n"));
  }
  const rule = `\n\n${"-".repeat(72)}\n\n`;
  return `The programs of others in marmot.js, and their licences.${rule}${parts.join(rule)}\n`;
}

// HPKE asks Node for its cryptography where a page has none, which is never: the page needs https.
const noNode = {
  name: "no-node",
  setup(build) {
    build.onResolve({ filter: /^node:crypto$/ }, () => ({ path: "crypto", namespace: "no-node" }));
    build.onLoad({ filter: /.*/, namespace: "no-node" }, () => ({
      contents: "export const webcrypto = undefined;",
    }));
  },
};

async function bundle(entry, name) {
  const { build } = await import(pathToFileURL(esbuildOf()));
  const outfile = path.join(BUILD, name);
  const { metafile } = await build({
    absWorkingDir: COPY,
    entryPoints: [path.join(HERE, entry)],
    outfile,
    bundle: true,
    minify: true,
    format: "esm",
    platform: "browser",
    target: "es2022",
    alias: { "marmot-ts": path.join(COPY, "src") },
    nodePaths: [path.join(COPY, "node_modules"), besides("applesauce-core")],
    plugins: [noNode],
    metafile: true,
    legalComments: "none",
    banner: { js: "// Kannu's copy of marmot-ts and what it is built on. Licences: marmot-licences.txt" },
    logLevel: "warning",
  });
  const left = Object.values(metafile.outputs).flatMap((output) => output.imports);
  if (left.length) throw new Error(`the bundle still loads ${left.map((one) => one.path)}`);
  const bytes = fs.readFileSync(outfile);
  const hash = createHash("sha256").update(bytes).digest("hex");
  console.log(`${name}: ${bytes.length} bytes, ${gzipSync(bytes).length} compressed, SHA-256 ${hash}`);
  return Object.keys(metafile.inputs);
}

function test() {
  // marmot-ts's own command line and its release scripts are left out: their packages are not here.
  const types = { extends: "./tsconfig.tests.json", include: ["src/**/*.ts"] };
  fs.writeFileSync(path.join(COPY, "tsconfig.kannu.json"), JSON.stringify(types));
  pnpm("exec", "tsc", "-p", "tsconfig.kannu.json");
  // The page's store stands the tests that marmot-ts has for a database.
  const include = ["src/**/*.test.ts", "../../tests/store.conformance.ts"];
  const settings = { environment: "node", include, testTimeout: 20000, reporters: ["dot"] };
  fs.writeFileSync(
    path.join(COPY, "vitest.kannu.config.mjs"),
    `import marmot from "./vitest.config.ts";\nexport default { ...marmot, test: ${JSON.stringify(settings)} };\n`,
  );
  pnpm("exec", "vitest", "run", "--config", "vitest.kannu.config.mjs");
  pnpm("--filter", "ts-mls", "exec", "vitest", "run", "--reporter", "dot");
}

const [option] = process.argv.slice(2);
if (option === "--save") saveChange();
else if (option !== undefined && option !== "--test") throw new Error(`no such option: ${option}`);
else {
  fs.mkdirSync(COPY, { recursive: true });
  fetchSources();
  applyChange();
  await installPackages();
  const files = await bundle("page.js", "marmot.js");
  fs.writeFileSync(path.join(BUILD, "marmot-licences.txt"), licences(files));
  await bundle("crafting.js", "marmot-crafting.js");
  if (option === "--test") test();
}
