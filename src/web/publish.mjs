// Publishes the web version: the page's files, as a pushed commit has them, go to the root of
// kaikille/kannu-web, which GitHub Pages serves at https://kannu.taitoakaikille.fi. Each publish needs
// Akira's yes, see src/CLAUDE.md.
//
//   node src/web/publish.mjs
//
// KANNU_WEB_SITE names another repository to push to, for a try.
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { FILES } from './serve.mjs';

const HERE = import.meta.dirname;
const SITE = process.env.KANNU_WEB_SITE ?? 'git@github.com:kaikille/kannu-web.git';
// The site's own files. Everything else there is the page's, and goes when the page no longer has it.
const KEPT = ['.nojekyll', 'CNAME', 'LICENSE', 'LICENSE-PROSE', 'README.md'];

const git = (folder, ...args) => execFileSync('git', ['-C', folder, ...args], { encoding: 'utf8' }).trim();

function publish() {
  const sources = [...FILES.filter((name) => !name.startsWith('build/')), 'marmot-ts'];
  if (git(HERE, 'status', '--porcelain', '--', ...sources)) throw new Error('the page has changes that are not committed');
  git(HERE, 'fetch', '--quiet', 'origin');
  const commit = git(HERE, 'rev-parse', '--short', 'HEAD');
  if (!git(HERE, 'branch', '--remotes', '--contains', 'HEAD')) throw new Error(`${commit} is not pushed`);
  execFileSync(process.execPath, [path.join(HERE, 'marmot-ts', 'build.mjs')], { stdio: 'inherit' });

  const site = fs.mkdtempSync(path.join(os.tmpdir(), 'kannu-web-site-'));
  try {
    git(HERE, 'clone', '--quiet', SITE, site);
    for (const name of git(site, 'ls-files').split('\n')) {
      if (!KEPT.includes(name)) fs.rmSync(path.join(site, name));
    }
    for (const name of FILES) {
      fs.mkdirSync(path.dirname(path.join(site, name)), { recursive: true });
      fs.copyFileSync(path.join(HERE, name), path.join(site, name));
    }
    git(site, 'add', '--all');
    if (!git(site, 'status', '--porcelain')) return `the site already has the page as of ${commit}`;
    const source = `https://github.com/kaikille/kannu/tree/${git(HERE, 'rev-parse', 'HEAD')}/src/web`;
    git(site, 'commit', '--quiet', '-m', `Publish the web version from kannu at ${commit}`, '-m', `The page's files and their source:\n${source}`);
    git(site, 'push', '--quiet', 'origin', 'HEAD');
    return `pushed ${git(site, 'rev-parse', '--short', 'HEAD')}, from kannu at ${commit}. GitHub serves it in about a minute`;
  } finally {
    fs.rmSync(site, { recursive: true, force: true });
  }
}

try {
  console.log(`publish: ${publish()}`);
} catch (error) {
  console.error(`publish: ${error.message}`);
  process.exitCode = 1;
}
