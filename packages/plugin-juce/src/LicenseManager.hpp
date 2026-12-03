#pragma once

#include <juce_core/juce_core.h>
#include <functional>

namespace ff::plugin {

struct LicenseStatus {
    bool required = false;
    bool licensed = true;
    juce::String email;
    juce::String keyMasked;
    juce::String checkoutUrl;
    juce::String error;

    juce::var toVar() const {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("required", required);
        obj->setProperty("licensed", licensed);
        obj->setProperty("email", email);
        obj->setProperty("keyMasked", keyMasked);
        obj->setProperty("checkoutUrl", checkoutUrl);
        obj->setProperty("error", error);
        return juce::var(obj);
    }
};

/**
 * UI-thread offline license check (signed keys, see LicenseVerify.hpp) and storage.
 * Never called from the real-time audio thread. On iOS, license activation via
 * external checkout is disabled and the app always reports unlocked status.
 */
class LicenseManager {
public:
    static bool isRequired();
    static LicenseStatus getStatus();
    static void activateAsync(const juce::String& licenseKey, std::function<void(LicenseStatus)> callback);
    static void deactivateAsync(std::function<void(LicenseStatus)> callback);
};

} // namespace ff::plugin
