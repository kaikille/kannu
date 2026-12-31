// The store held to marmot-ts's own tests for a database, which `build.mjs --test` runs.
import '../build/marmot-ts/node_modules/fake-indexeddb/auto/index.mjs';
import { runDatabaseConformance } from '../build/marmot-ts/src/client/storage/database/__tests__/conformance.ts';
import { Store } from '../store.js';

let count = 0;
const open = async () => (await Store.open({ name: `store ${count}` })).marmot;

runDatabaseConformance(
  "Kannu's store",
  () => {
    count += 1;
    return open();
  },
  open,
  { requireInspection: true },
);
