#include "LicenseManager.hpp"
#include <juce_events/juce_events.h>
#include <thread>

#ifndef FORMANT_REQUIRE_LICENSE
#define FORMANT_REQUIRE_LICENSE 0
#endif

#ifndef FORMANT_LEMON_STORE_ID
#define FORMANT_LEMON_STORE_ID ""
#endif

#ifndef FORMANT_CHECKOUT_URL
#define FORMANT_CHECKOUT_URL "https://altviewaudio.lemonsqueezy.com"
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
    if (trimmed.length() <= 4) return "****";
    return "****-" + trimmed.substring(trimmed.length() - 4);
}

struct StoredLicense {
    juce::String licenseKey;
    juce::String instanceId;
    juce::String email;
};

StoredLicense loadStoredLicense() {
    StoredLicense out;
    const juce::File file = getLicenseFile();
    if (!file.existsAsFile()) return out;
    const juce::var parsed = juce::JSON::parse(file.loadFileAsString());
    if (!parsed.isObject()) return out;
    out.licenseKey = parsed["licenseKey"].toString().trim();
    out.instanceId = parsed["instanceId"].toString().trim();
    out.email = parsed["email"].toString().trim();
    return out;
}

bool saveStoredLicense(const StoredLicense& lic) {
    const juce::File file = getLicenseFile();
    file.getParentDirectory().createDirectory();
    auto* obj = new juce::DynamicObject();
    obj->setProperty("licenseKey", lic.licenseKey);
    obj->setProperty("instanceId", lic.instanceId);
    obj->setProperty("email", lic.email);
    obj->setProperty("activatedAt", juce::Time::getCurrentTime().toISO8601(true));
    return file.replaceWithText(juce::JSON::toString(juce::var(obj), true));
}

juce::String urlEncodeParam(const juce::String& value) {
    return juce::URL::addEscapeChars(value, false);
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
    const StoredLicense stored = loadStoredLicense();
    const bool hasLocal = stored.licenseKey.isNotEmpty() && stored.instanceId.isNotEmpty();
    st.licensed = !st.required || hasLocal;
    if (hasLocal) {
        st.email = stored.email;
        st.keyMasked = maskKey(stored.licenseKey);
    }
    return st;
#endif
}

void LicenseManager::activateAsync(const juce::String& licenseKey, std::function<void(LicenseStatus)> callback) {
#if JUCE_IOS
    juce::MessageManager::callAsync([cb = std::move(callback)]() {
        cb(getStatus());
    });
    juce::ignoreUnused(licenseKey);
#else
    const juce::String cleanKey = licenseKey.trim();
    if (cleanKey.isEmpty()) {
        LicenseStatus err = getStatus();
        err.error = "Please enter a license key.";
        juce::MessageManager::callAsync([cb = std::move(callback), err]() { cb(err); });
        return;
    }

    std::thread([cleanKey, cb = std::move(callback)]() {
        LicenseStatus res = getStatus();
        const juce::String hostName = juce::SystemStats::getComputerName().isNotEmpty()
            ? juce::SystemStats::getComputerName()
            : "FormantForge-macOS";
        const juce::String body = "license_key=" + urlEncodeParam(cleanKey) +
                                  "&instance_name=" + urlEncodeParam(hostName);

        juce::URL endpoint("https://api.lemonsqueezy.com/v1/licenses/activate");
        endpoint = endpoint.withPOSTData(body);

        int statusCode = 0;
        const auto opts = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inPostData)
            .withExtraHeaders("Accept: application/json\r\nContent-Type: application/x-www-form-urlencoded")
            .withConnectionTimeoutMs(10000)
            .withStatusCode(&statusCode);

        std::unique_ptr<juce::InputStream> stream = endpoint.createInputStream(opts);
        const juce::String responseText = stream ? stream->readEntireStreamAsString() : juce::String();
        const juce::var json = juce::JSON::parse(responseText);

        if (!stream || !json.isObject()) {
            res.error = "Could not reach Lemon Squeezy activation server.";
            juce::MessageManager::callAsync([cb, res]() { cb(res); });
            return;
        }

        const bool activated = static_cast<bool>(json["activated"]);
        const juce::var meta = json["meta"];
        const juce::var instance = json["instance"];
        const juce::String instanceId = instance.isObject() ? instance["id"].toString().trim() : juce::String();
        const juce::String expectedStore = juce::String(FORMANT_LEMON_STORE_ID).trim();
        const juce::String actualStore = meta.isObject() ? meta["store_id"].toString().trim() : juce::String();

        if (activated && instanceId.isNotEmpty() && (expectedStore.isEmpty() || actualStore == expectedStore)) {
            StoredLicense stored;
            stored.licenseKey = cleanKey;
            stored.instanceId = instanceId;
            if (meta.isObject()) stored.email = meta["customer_email"].toString().trim();
            saveStoredLicense(stored);
            res = getStatus();
            res.licensed = true;
            res.error = "";
        } else {
            juce::String errMsg = json["error"].toString().trim();
            if (errMsg.isEmpty() && expectedStore.isNotEmpty() && actualStore != expectedStore) {
                errMsg = "License key belongs to a different product store.";
            }
            if (errMsg.isEmpty()) {
                errMsg = "Activation failed (HTTP " + juce::String(statusCode) + ").";
            }
            res.error = errMsg;
        }

        juce::MessageManager::callAsync([cb, res]() { cb(res); });
    }).detach();
#endif
}

void LicenseManager::deactivateAsync(std::function<void(LicenseStatus)> callback) {
#if JUCE_IOS
    juce::MessageManager::callAsync([cb = std::move(callback)]() {
        cb(getStatus());
    });
#else
    const StoredLicense stored = loadStoredLicense();
    std::thread([stored, cb = std::move(callback)]() {
        if (stored.licenseKey.isNotEmpty() && stored.instanceId.isNotEmpty()) {
            const juce::String body = "license_key=" + urlEncodeParam(stored.licenseKey) +
                                      "&instance_id=" + urlEncodeParam(stored.instanceId);
            juce::URL endpoint("https://api.lemonsqueezy.com/v1/licenses/deactivate");
            endpoint = endpoint.withPOSTData(body);
            const auto opts = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inPostData)
                .withExtraHeaders("Accept: application/json\r\nContent-Type: application/x-www-form-urlencoded")
                .withConnectionTimeoutMs(10000);
            auto stream = endpoint.createInputStream(opts);
            juce::ignoreUnused(stream);
        }
        getLicenseFile().deleteFile();
        LicenseStatus res = getStatus();
        juce::MessageManager::callAsync([cb, res]() { cb(res); });
    }).detach();
#endif
}

} // namespace ff::plugin
