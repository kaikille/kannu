import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { readdirSync } from 'node:fs';
import { join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

const PAGE_DIR = fileURLToPath(new URL('..', import.meta.url));

// main.js and engine.js need a browser to run, so the other tests never load them.
test('every module of the page parses', () => {
  const modules = readdirSync(PAGE_DIR).filter((name) => name.endsWith('.js'));
  assert.ok(modules.includes('main.js'));
  for (const name of modules) {
    const checked = spawnSync(process.execPath, ['--check', join(PAGE_DIR, name)], { encoding: 'utf8' });
    assert.equal(checked.status, 0, `${name}: ${checked.stderr}`);
  }
});
