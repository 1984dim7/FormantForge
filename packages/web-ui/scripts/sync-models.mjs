// Scans public/models/*.glb and optional models.config.json to generate public/models/manifest.json.
import { existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const modelsDir = join(here, '../public/models');
mkdirSync(modelsDir, { recursive: true });

let overrides = {};
const configPath = join(modelsDir, 'models.config.json');
if (existsSync(configPath)) {
  try {
    const parsed = JSON.parse(readFileSync(configPath, 'utf8'));
    if (parsed && typeof parsed === 'object') {
      overrides = parsed;
    }
  } catch (err) {
    console.warn(`[sync-models] Invalid models.config.json: ${err.message}`);
  }
}

const files = readdirSync(modelsDir)
  .filter((f) => f.toLowerCase().endsWith('.glb'))
  .sort();

const models = {};
for (const f of files) {
  const slug = f.replace(/\.glb$/i, '');
  const ov = overrides[slug] && typeof overrides[slug] === 'object' ? overrides[slug] : {};
  models[slug] = {
    file: `models/${f}`,
    ...ov
  };
}

writeFileSync(join(modelsDir, 'manifest.json'), JSON.stringify({ version: 1, models }, null, 2) + '\n');
console.log(`[sync-models] ${files.length} glb models -> public/models/manifest.json`);
