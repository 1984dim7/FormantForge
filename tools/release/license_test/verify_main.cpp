// Tiny CLI around the app's offline verifier: verify_main <pubkey_b64> <key>
// Prints the payload and exits 0 when valid, prints the error and exits 1 otherwise.
#include "../../../packages/plugin-juce/src/LicenseVerify.hpp"
#include <cstdio>
int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const auto r = ff::plugin::verifyLicenseKey(argv[2], argv[1]);
    std::puts(r.valid ? r.payloadJson.c_str() : r.error.c_str());
    return r.valid ? 0 : 1;
}
