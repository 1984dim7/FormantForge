#include "LicenseManager.hpp"
#include "LicenseVerify.hpp"
#include <juce_events/juce_events.h>

#ifndef FORMANT_REQUIRE_LICENSE
#define FORMANT_REQUIRE_LICENSE 0
#endif

#ifndef FORMANT_LICENSE_PUBKEY
#define FORMANT_LICENSE_PUBKEY ""
#endif

#ifndef FORMANT_CHECKOUT_URL
#define FORMANT_CHECKOUT_URL "https://formantforge.ormant-orge.workers.dev/#pricing"
#endif

namespace ff::plugin {

namespace {

#if !JUCE_IOS
juce::File getLicenseFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Altview Audio")
        .getChildFile("FormantForge")
        .getChildFile("license.json");
}

juce::String maskKey(const juce::String& key) {
    const juce::String trimmed = key.trim();
    if (trimmed.length() <= 6) return "****";
    return "FF1-****" + trimmed.substring(trimmed.length() - 6);
}

struct CheckedKey {
    bool valid = false;
    juce::String email;
    juce::String error;
};

// Offline: the key carries its own signed payload, so no server is ever asked.
CheckedKey checkKey(const juce::String& key) {
    CheckedKey out;
    const auto r = verifyLicenseKey(key.toStdString(), FORMANT_LICENSE_PUBKEY);
    if (!r.valid) {
        out.error = juce::String(r.error);
        return out;
    }
    const juce::var payload = juce::JSON::parse(juce::String::fromUTF8(r.payloadJson.c_str()));
    if (!payload.isObject() || payload["p"].toString() != "ffdesk" || static_cast<int>(payload["v"]) != 1) {
        out.error = "This license key is for a different product.";
        return out;
    }
    out.valid = true;
    out.email = payload["e"].toString();
    return out;
}

juce::String loadStoredKey() {
    const juce::File file = getLicenseFile();
    if (!file.existsAsFile()) return {};
    const juce::var parsed = juce::JSON::parse(file.loadFileAsString());
    return parsed.isObject() ? parsed["licenseKey"].toString().trim() : juce::String();
}

bool saveStoredKey(const juce::String& key) {
    const juce::File file = getLicenseFile();
    file.getParentDirectory().createDirectory();
    auto* obj = new juce::DynamicObject();
    obj->setProperty("licenseKey", key);
    obj->setProperty("activatedAt", juce::Time::getCurrentTime().toISO8601(true));
    return file.replaceWithText(juce::JSON::toString(juce::var(obj), true));
}
#endif

} // namespace

bool LicenseManager::isRequired() {
#if JUCE_IOS
    return false;
#else
    return FORMANT_REQUIRE_LICENSE != 0;
#endif
}

LicenseStatus LicenseManager::getStatus() {
    LicenseStatus st;
    st.required = isRequired();
#if JUCE_IOS
    st.licensed = true;
    return st;
#else
    st.checkoutUrl = juce::String(FORMANT_CHECKOUT_URL);
    const juce::String stored = loadStoredKey();
    // Re-checked on every read, so an edited license.json does not unlock anything.
    const CheckedKey checked = stored.isNotEmpty() ? checkKey(stored) : CheckedKey{};
    st.licensed = !st.required || checked.valid;
    if (checked.valid) {
        st.email = checked.email;
        st.keyMasked = maskKey(stored);
    }
    return st;
#endif
}

void LicenseManager::activateAsync(const juce::String& licenseKey, std::function<void(LicenseStatus)> callback) {
#if JUCE_IOS
    juce::ignoreUnused(licenseKey);
    juce::MessageManager::callAsync([cb = std::move(callback)]() { cb(getStatus()); });
#else
    juce::String cleanKey = licenseKey.removeCharacters(" \t\r\n");
    juce::Thread::launch([movedKey = std::move(cleanKey), workerCb = std::move(callback)]() mutable {
        LicenseStatus outStatus;
        if (movedKey.isEmpty()) {
            outStatus = getStatus();
            outStatus.error = "Please enter a license key.";
        } else {
            const CheckedKey checked = checkKey(movedKey);
            if (checked.valid && saveStoredKey(movedKey)) {
                outStatus = getStatus();
            } else {
                outStatus = getStatus();
                outStatus.error = checked.valid ? "Could not save the license file." : checked.error;
            }
        }
        juce::MessageManager::callAsync([doneCb = std::move(workerCb), finalStatus = std::move(outStatus)]() {
            doneCb(finalStatus);
        });
    });
#endif
}

void LicenseManager::deactivateAsync(std::function<void(LicenseStatus)> callback) {
#if JUCE_IOS
    juce::MessageManager::callAsync([cb = std::move(callback)]() { cb(getStatus()); });
#else
    juce::Thread::launch([workerCb = std::move(callback)]() mutable {
        getLicenseFile().deleteFile();
        LicenseStatus outStatus = getStatus();
        juce::MessageManager::callAsync([doneCb = std::move(workerCb), finalStatus = std::move(outStatus)]() {
            doneCb(finalStatus);
        });
    });
#endif
}

} // namespace ff::plugin
