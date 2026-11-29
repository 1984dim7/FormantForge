/**
 * Where the shared Web UI is running. Used only for layout/affordance decisions
 * (safe areas, touch targets, hiding desktop-only controls) — never for audio logic,
 * which stays behind `FormantBridge`.
 *
 * - `ios`:     iPhone / iPad (JUCE Standalone or AUv3 WKWebView, or mobile Safari)
 * - `desktop`: macOS / Windows / Linux (JUCE WebBrowserComponent or desktop browser)
 */
export type HostPlatform = 'ios' | 'desktop';

export function detectHostPlatform(): HostPlatform {
  if (typeof navigator === 'undefined') return 'desktop';
  const ua = navigator.userAgent || '';
  if (/iPhone|iPad|iPod/.test(ua)) return 'ios';
  // iPadOS 13+ reports a desktop Mac UA; touch points give it away.
  if (/Macintosh/.test(ua) && navigator.maxTouchPoints > 1) return 'ios';
  return 'desktop';
}

/** Expose the platform to CSS as `html[data-platform="ios"]`. */
export function applyHostPlatform(platform: HostPlatform = detectHostPlatform()): HostPlatform {
  if (typeof document !== 'undefined') {
    document.documentElement.dataset.platform = platform;
  }
  return platform;
}
