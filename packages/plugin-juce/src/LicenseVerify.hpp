#pragma once

#include <string>

namespace ff::plugin {

/**
 * Offline license key check. No JUCE, no network: macOS Security framework only,
 * so a test binary can link it on its own.
 *
 * Key format (issued by site-worker after a paid Stripe checkout):
 *   FF1-<base64url(payload JSON)>.<base64url(ECDSA P-256 / SHA-256 signature, raw r||s)>
 * The signature covers the ASCII bytes of the payload segment.
 */
struct LicenseVerifyResult {
    bool valid = false;
    std::string payloadJson; // set only when valid
    std::string error;
};

LicenseVerifyResult verifyLicenseKey(const std::string& key, const std::string& publicKeyBase64);

} // namespace ff::plugin
