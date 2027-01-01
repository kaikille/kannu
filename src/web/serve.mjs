// Serves the page on this computer alone, for a try before anything is online:
//
//   node src/web/serve.mjs
//
// It builds Kannu's copy of marmot-ts first where it is missing. A browser keeps what a page saved
// by its address, so the port stays the same from one start to the next.
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import { createServer } from 'node:http';
import path from 'node:path';

const HERE = import.meta.dirname;
const LIBRARY = path.join(HERE, 'build', 'marmot.js');
const PORT = 4820;
const TYPES = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.txt': 'text/plain; charset=utf-8',
  '.png': 'image/png',
};

// The files that make up the page. Nothing else of this folder is ever served or published.
export const FILES = [
  ...fs.readdirSync(HERE).filter((name) => /^[a-z-]+\.(html|js|css|png)$/.test(name)),
  'build/marmot.js',
  'build/marmot-licences.txt',
];

// The headers are those of any plain file server, since GitHub Pages lets a site set none of its own.
export function serve(port) {
  const server = createServer((request, response) => {
    const name = request.url.split(/[?#]/)[0].slice(1) || 'index.html';
    if (!FILES.includes(name)) return response.writeHead(404).end();
    const body = fs.readFileSync(path.join(HERE, name));
    return response
      .writeHead(200, { 'content-type': TYPES[path.extname(name)], 'cache-control': 'no-store' })
      .end(request.method === 'HEAD' ? undefined : body);
  });
  return new Promise((resolve, reject) => {
    server.once('error', reject);
    server.listen(port, '127.0.0.1', () => resolve(server));
  });
}

if (process.argv[1] === import.meta.filename) {
  if (!fs.existsSync(LIBRARY)) {
    console.log("Building Kannu's copy of marmot-ts, once.");
    execFileSync(process.execPath, [path.join(HERE, 'marmot-ts', 'build.mjs')], { stdio: 'inherit' });
  }
  await serve(PORT).then(
    () => console.log(`Open http://localhost:${PORT}/ in a browser on this computer. Ctrl+C stops it.`),
    (error) => {
      console.error(error.code === 'EADDRINUSE' ? `Something else on this computer uses port ${PORT}, perhaps this page already.` : error.message);
      process.exitCode = 1;
    },
  );
}
