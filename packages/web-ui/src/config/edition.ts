export const DEFAULT_CHECKOUT_URL: string =
  ((import.meta as unknown as { env?: Record<string, string | undefined> }).env?.VITE_CHECKOUT_URL) ||
  'https://dim7.jp/FormantForge/#pricing';

// Build editions (VITE_EDITION): 'trial' = public demo on the official site, 'friends' = the unlisted
// all-instruments build at dim7.jp/ff for friends (no trial locks or purchase prompts, and the
// ?edition=trial URL switch is ignored), unset = the plugin's own web UI.
export function isTrialMode(): boolean {
  const viteEnv = (import.meta as unknown as { env?: Record<string, string | undefined> }).env;
  if (viteEnv?.VITE_EDITION === 'friends') return false;
  if (viteEnv?.VITE_EDITION === 'trial') return true;
  if (typeof window !== 'undefined') {
    const params = new URLSearchParams(window.location.search);
    if (params.get('edition') === 'trial') return true;
  }
  return false;
}

export const TRIAL_ALLOWED_SLUGS = new Set<string>([
  'grand-spruce-piano',
  'dreadnought-acoustic-guitar',
  'bronze-cathedral-bell',
  'volcanic-obsidian-flute'
]);
