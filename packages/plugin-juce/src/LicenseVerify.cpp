#include "LicenseVerify.hpp"

#include <cstdint>
#include <cstring>
#include <vector>

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#endif

namespace ff::plugin {

namespace {

bool base64Decode(const std::string& in, std::vector<uint8_t>& out, bool urlSafe) {
    out.clear();
    uint32_t acc = 0;
    int bits = 0;
    for (char c : in) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == (urlSafe ? '-' : '+')) v = 62;
        else if (c == (urlSafe ? '_' : '/')) v = 63;
        else if (c == '=') break;
        else if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
        else return false;
        acc = (acc << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((acc >> bits) & 0xFF));
        }
    }
    return true;
}

#if defined(__APPLE__)
// One DER INTEGER from a 32-byte big-endian unsigned value.
void appendDerInteger(std::vector<uint8_t>& der, const uint8_t* p, size_t n) {
    size_t i = 0;
    while (i + 1 < n && p[i] == 0) ++i;
    const bool pad = (p[i] & 0x80) != 0;
    der.push_back(0x02);
    der.push_back(static_cast<uint8_t>(n - i + (pad ? 1 : 0)));
    if (pad) der.push_back(0x00);
    der.insert(der.end(), p + i, p + n);
}

// WebCrypto signs ECDSA as raw r||s; Security.framework wants X9.62 DER.
std::vector<uint8_t> rawSignatureToDer(const std::vector<uint8_t>& raw) {
    std::vector<uint8_t> body;
    appendDerInteger(body, raw.data(), 32);
    appendDerInteger(body, raw.data() + 32, 32);
    std::vector<uint8_t> der{0x30, static_cast<uint8_t>(body.size())};
    der.insert(der.end(), body.begin(), body.end());
    return der;
}
#endif

} // namespace

LicenseVerifyResult verifyLicenseKey(const std::string& keyIn, const std::string& publicKeyBase64) {
    LicenseVerifyResult res;

    std::string key;
    for (char c : keyIn) {
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t') key.push_back(c);
    }
    if (key.rfind("FF1-", 0) != 0) {
        res.error = "This is not a FormantForge license key (it should start with FF1-).";
        return res;
    }
    const size_t dot = key.find('.', 4);
    if (dot == std::string::npos) {
        res.error = "The license key is incomplete. Copy the whole key from your purchase page.";
        return res;
    }
    const std::string payloadSeg = key.substr(4, dot - 4);
    std::vector<uint8_t> payload, sig, pub;
    if (!base64Decode(payloadSeg, payload, true) || !base64Decode(key.substr(dot + 1), sig, true) || sig.size() != 64) {
        res.error = "The license key is damaged. Copy the whole key from your purchase page.";
        return res;
    }
    if (!base64Decode(publicKeyBase64, pub, false) || pub.size() != 65 || pub[0] != 0x04) {
        res.error = "This build has no license public key.";
        return res;
    }

#if defined(__APPLE__)
    const void* keys[] = {kSecAttrKeyType, kSecAttrKeyClass};
    const void* vals[] = {kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeyClassPublic};
    CFDictionaryRef attrs = CFDictionaryCreate(nullptr, keys, vals, 2,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDataRef pubData = CFDataCreate(nullptr, pub.data(), static_cast<CFIndex>(pub.size()));
    SecKeyRef secKey = SecKeyCreateWithData(pubData, attrs, nullptr);

    const std::vector<uint8_t> der = rawSignatureToDer(sig);
    CFDataRef msg = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(payloadSeg.data()),
                                 static_cast<CFIndex>(payloadSeg.size()));
    CFDataRef sigData = CFDataCreate(nullptr, der.data(), static_cast<CFIndex>(der.size()));

    const bool ok = secKey != nullptr &&
        SecKeyVerifySignature(secKey, kSecKeyAlgorithmECDSASignatureMessageX962SHA256, msg, sigData, nullptr);

    CFRelease(sigData);
    CFRelease(msg);
    if (secKey) CFRelease(secKey);
    CFRelease(pubData);
    CFRelease(attrs);

    if (!ok) {
        res.error = "This license key is not valid.";
        return res;
    }
    res.valid = true;
    res.payloadJson.assign(payload.begin(), payload.end());
#elif defined(_WIN32)
    BCRYPT_ALG_HANDLE hHashAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    BCRYPT_ALG_HANDLE hSignAlg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    bool ok = false;

    do {
        // 1. Compute SHA-256 digest of payloadSeg (same signed bytes as macOS/WebCrypto)
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hHashAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) {
            break;
        }
        DWORD hashObjLen = 0;
        DWORD cbData = 0;
        if (!BCRYPT_SUCCESS(BCryptGetProperty(hHashAlg, BCRYPT_OBJECT_LENGTH,
                                              reinterpret_cast<PUCHAR>(&hashObjLen),
                                              static_cast<ULONG>(sizeof(hashObjLen)), &cbData, 0))) {
            break;
        }
        std::vector<uint8_t> hashObj(hashObjLen);
        if (!BCRYPT_SUCCESS(BCryptCreateHash(hHashAlg, &hHash, hashObj.data(), hashObjLen, nullptr, 0, 0))) {
            break;
        }
        if (!BCRYPT_SUCCESS(BCryptHashData(hHash,
                                           reinterpret_cast<PUCHAR>(const_cast<char*>(payloadSeg.data())),
                                           static_cast<ULONG>(payloadSeg.size()), 0))) {
            break;
        }
        uint8_t digest[32]{};
        if (!BCRYPT_SUCCESS(BCryptFinishHash(hHash, digest, static_cast<ULONG>(sizeof(digest)), 0))) {
            break;
        }

        // 2. Import 65-byte uncompressed SEC1 P-256 public key (0x04 || X(32) || Y(32))
        if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hSignAlg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0))) {
            break;
        }
        BCRYPT_ECCKEY_BLOB blobHeader{};
        blobHeader.dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
        blobHeader.cbKey = 32;

        // BCRYPT_ECCPUBLIC_BLOB: header, then X and Y (the SEC1 key without its 0x04 prefix).
        std::vector<uint8_t> keyBlob(sizeof(BCRYPT_ECCKEY_BLOB) + 64);
        std::memcpy(keyBlob.data(), &blobHeader, sizeof(BCRYPT_ECCKEY_BLOB));
        std::memcpy(keyBlob.data() + sizeof(BCRYPT_ECCKEY_BLOB), pub.data() + 1, 64);

        if (!BCRYPT_SUCCESS(BCryptImportKeyPair(hSignAlg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &hKey,
                                                keyBlob.data(), static_cast<ULONG>(keyBlob.size()), 0))) {
            break;
        }

        // 3. CNG takes the signature as raw r||s (IEEE P1363), the same form WebCrypto signs, so no DER step.
        const NTSTATUS verifyStatus = BCryptVerifySignature(
            hKey,
            nullptr,
            digest,
            static_cast<ULONG>(sizeof(digest)),
            const_cast<PUCHAR>(sig.data()),
            static_cast<ULONG>(sig.size()),
            0);
        ok = BCRYPT_SUCCESS(verifyStatus);
    } while (false);

    if (hKey) BCryptDestroyKey(hKey);
    if (hSignAlg) BCryptCloseAlgorithmProvider(hSignAlg, 0);
    if (hHash) BCryptDestroyHash(hHash);
    if (hHashAlg) BCryptCloseAlgorithmProvider(hHashAlg, 0);

    if (!ok) {
        res.error = "This license key is not valid.";
        return res;
    }
    res.valid = true;
    res.payloadJson.assign(payload.begin(), payload.end());
#else
    res.error = "License keys cannot be verified on this platform.";
#endif
    return res;
}

} // namespace ff::plugin
