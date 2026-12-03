export const DEFAULT_CHECKOUT_URL: string =
  ((import.meta as unknown as { env?: Record<string, string | undefined> }).env?.VITE_CHECKOUT_URL) ||
  'https://formantforge.ormant-orge.workers.dev/#pricing';

export function isTrialMode(): boolean {
  const viteEnv = (import.meta as unknown as { env?: Record<string, string | undefined> }).env;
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
