#!/usr/bin/env node
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { importSigningKey, signLicense } from '../../site-worker/src/license.js';

const DEFAULT_KEY_FILE = path.join(
  os.homedir(),
  'Library',
  'Application Support',
  'FormantForge-release',
  'license-signing-key.jwk',
);

// On macOS, JUCE's juce::File::userApplicationDataDirectory resolves to ~/Library.
const DEFAULT_LICENSE_FILE = path.join(
  os.homedir(),
  'Library',
  'Altview Audio',
  'FormantForge',
  'license.json',
);

function printUsage() {
  console.log(`Usage: node tools/release/issue_owner_key.mjs [options]

Signs a local owner license key using your release P-256 private JWK so you can
test the exact release-gated build (FORMANT_REQUIRE_LICENSE=ON) unlocked or locked.

Options:
  --install              Sign an owner key and write it to macOS license.json
  --print                Print a signed FF1-... key to stdout (default if no action flag)
  --remove               Delete macOS license.json (returns build to locked Trial mode)
  --status               Show current license.json status without reading the private key
  --email <addr>         Email embedded in payload (default: owner@altviewaudio.com)
  --key-file <path>      Override private JWK path
  --license-file <path>  Override license.json path
  --help, -h             Show this help`);
}

function maskKey(key) {
  const trimmed = String(key || '').trim();
  if (trimmed.length <= 6) return '****';
  return `FF1-****${trimmed.slice(-6)}`;
}

function parseArgs(argv) {
  const opts = {
    install: false,
    print: false,
    remove: false,
    status: false,
    email: 'owner@altviewaudio.com',
    keyFile: DEFAULT_KEY_FILE,
    licenseFile: DEFAULT_LICENSE_FILE,
  };

  for (let i = 0; i < argv.length; i += 1) {
    const arg = argv[i];
    if (arg === '--install') opts.install = true;
    else if (arg === '--print') opts.print = true;
    else if (arg === '--remove') opts.remove = true;
    else if (arg === '--status') opts.status = true;
    else if (arg === '--help' || arg === '-h') {
      printUsage();
      process.exit(0);
    } else if (arg === '--email') {
      opts.email = argv[++i] || '';
      if (!opts.email) throw new Error('--email requires a value');
    } else if (arg === '--key-file') {
      opts.keyFile = argv[++i] || '';
      if (!opts.keyFile) throw new Error('--key-file requires a value');
    } else if (arg === '--license-file') {
      opts.licenseFile = argv[++i] || '';
      if (!opts.licenseFile) throw new Error('--license-file requires a value');
    } else {
      throw new Error(`Unknown option: ${arg}`);
    }
  }

  if (!opts.install && !opts.print && !opts.remove && !opts.status) {
    opts.print = true;
  }
  return opts;
}

function handleStatus(licenseFile) {
  if (!fs.existsSync(licenseFile)) {
    console.log(`Status: locked / no license file at ${licenseFile}`);
    return;
  }
  let parsed;
  try {
    parsed = JSON.parse(fs.readFileSync(licenseFile, 'utf8'));
  } catch (err) {
    console.log(`Status: unreadable license file at ${licenseFile} (${err.message})`);
    return;
  }
  const key = parsed?.licenseKey || '';
  const activatedAt = parsed?.activatedAt || 'unknown';
  console.log(`Status: installed at ${licenseFile}`);
  console.log(`Key: ${maskKey(key)}  Activated: ${activatedAt}`);
}

function handleRemove(licenseFile) {
  if (!fs.existsSync(licenseFile)) {
    console.log(`No license file found at ${licenseFile} (already in locked Trial mode).`);
    return;
  }
  fs.unlinkSync(licenseFile);
  console.log(`Removed ${licenseFile}. FormantForge is back in locked Trial mode.`);
}

async function generateOwnerKey(keyFile, email) {
  if (!fs.existsSync(keyFile)) {
    throw new Error(
      `Signing key not found at ${keyFile}. Run with --key-file <path> or ensure your FormantForge-release JWK is present.`,
    );
  }
  const rawJwk = fs.readFileSync(keyFile, 'utf8');
  const signingKey = await importSigningKey(rawJwk);
  return signLicense(signingKey, {
    v: 1,
    p: 'ffdesk',
    e: email,
    o: 'owner-local',
    t: Math.floor(Date.now() / 1000),
  });
}

async function main() {
  const opts = parseArgs(process.argv.slice(2));

  if (opts.status) {
    handleStatus(opts.licenseFile);
    return;
  }
  if (opts.remove) {
    handleRemove(opts.licenseFile);
    return;
  }

  const key = await generateOwnerKey(opts.keyFile, opts.email);

  if (opts.install) {
    fs.mkdirSync(path.dirname(opts.licenseFile), { recursive: true });
    const record = {
      licenseKey: key,
      activatedAt: new Date().toISOString(),
    };
    fs.writeFileSync(opts.licenseFile, `${JSON.stringify(record, null, 2)}\n`, { mode: 0o600 });
    fs.chmodSync(opts.licenseFile, 0o600);
    console.log(`Installed owner license (${maskKey(key)}) to ${opts.licenseFile}`);
  }

  if (opts.print) {
    console.log(key);
  }
}

main().catch((err) => {
  console.error(`Error: ${err.message}`);
  process.exit(1);
});
