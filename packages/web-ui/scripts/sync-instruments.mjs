// Syncs repo-root instruments/*.ffinst.json into public/instruments and writes manifest.json.
import { copyFileSync, existsSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const srcDir = join(here, '../../../instruments');
const dstDir = join(here, '../public/instruments');

if (!existsSync(srcDir)) {
  console.warn(`[sync-instruments] ${srcDir} not found; keeping existing public/instruments`);
  process.exit(0);
}
mkdirSync(dstDir, { recursive: true });

const files = readdirSync(srcDir).filter((f) => f.endsWith('.ffinst.json')).sort();
for (const old of readdirSync(dstDir)) {
  if (old.endsWith('.ffinst.json') && !files.includes(old)) rmSync(join(dstDir, old));
}

const instruments = [];
for (const f of files) {
  copyFileSync(join(srcDir, f), join(dstDir, f));
  let name = f.replace(/\.ffinst\.json$/, '');
  let slug = name;
  try {
    const j = JSON.parse(readFileSync(join(srcDir, f), 'utf8'));
    if (typeof j.name === 'string') name = j.name;
    if (typeof j.slug === 'string') slug = j.slug;
  } catch (e) {
    console.warn(`[sync-instruments] ${f}: invalid JSON (${e.message}); listing by filename`);
  }
  instruments.push({ file: f, slug, name });
}
writeFileSync(join(dstDir, 'manifest.json'), JSON.stringify({ version: 1, instruments }, null, 2) + '\n');
console.log(`[sync-instruments] ${instruments.length} instruments -> public/instruments/manifest.json`);
