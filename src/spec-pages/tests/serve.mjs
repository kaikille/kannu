// Serves a folder of made pages at http://127.0.0.1:4817/kannu/specs/ as GitHub Pages does, and
// clicks.html at http://127.0.0.1:4817/clicks.html, which clicks through them.
// Usage: node src/spec-pages/tests/serve.mjs <folder of pages>
import { createServer } from 'node:http';
import { readFile, stat } from 'node:fs/promises';
import { extname, join, normalize } from 'node:path';

const SITE = '/kannu/specs';
const TYPES = { '.html': 'text/html; charset=utf-8', '.css': 'text/css', '.js': 'text/javascript', '.png': 'image/png' };
const [pages] = process.argv.slice(2);

function place(path) {
  if (path === '/clicks.html') return join(import.meta.dirname, path);
  return path === SITE || path.startsWith(`${SITE}/`) ? join(pages, path.slice(SITE.length)) : null;
}

createServer(async (request, response) => {
  const path = normalize(decodeURIComponent(new URL(request.url, 'http://localhost').pathname));
  try {
    let file = place(path);
    if ((await stat(file)).isDirectory()) {
      if (!path.endsWith('/')) {
        response.writeHead(301, { location: `${path}/` }).end();
        return;
      }
      file = join(file, 'index.html');
    }
    const type = TYPES[extname(file)] ?? 'application/octet-stream';
    response.writeHead(200, { 'content-type': type, 'cache-control': 'no-store' }).end(await readFile(file));
  } catch {
    response.writeHead(404).end('Not found');
  }
}).listen(4817, '127.0.0.1', () => console.log(`http://127.0.0.1:4817${SITE}/`));
