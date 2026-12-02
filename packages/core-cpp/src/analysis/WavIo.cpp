#include "formant/analysis/WavIo.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>

namespace ff::analysis {

namespace {

uint16_t rd16(const unsigned char* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t rd32(const unsigned char* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

void wr16(std::string& s, uint16_t v) {
    s.push_back(static_cast<char>(v & 0xFF));
    s.push_back(static_cast<char>((v >> 8) & 0xFF));
}
void wr32(std::string& s, uint32_t v) {
    for (int i = 0; i < 4; ++i) s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

const char* kConvertHint =
    "convert it first: afconvert -f WAVE -d LEI16 input.m4a output.wav (macOS), or export WAV from the recorder app";

} // namespace

bool readWavFile(const std::string& path, WavAudio& out, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open " + path;
        return false;
    }
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto* d = reinterpret_cast<const unsigned char*>(bytes.data());
    const size_t size = bytes.size();
    if (size < 12 || std::memcmp(d, "RIFF", 4) != 0 || std::memcmp(d + 8, "WAVE", 4) != 0) {
        error = path + " is not a RIFF/WAVE file; " + kConvertHint;
        return false;
    }

    uint16_t format = 0, channels = 0, bits = 0, blockAlign = 0;
    uint32_t sampleRate = 0;
    bool haveFmt = false;
    size_t dataPos = 0, dataLen = 0;
    bool haveData = false;

    size_t pos = 12;
    while (pos + 8 <= size) {
        const unsigned char* ck = d + pos;
        size_t len = rd32(ck + 4);
        const size_t body = pos + 8;
        if (std::memcmp(ck, "fmt ", 4) == 0) {
            if (len < 16 || body + 16 > size) {
                error = "damaged fmt chunk in " + path;
                return false;
            }
            format = rd16(d + body);
            channels = rd16(d + body + 2);
            sampleRate = rd32(d + body + 4);
            blockAlign = rd16(d + body + 12);
            bits = rd16(d + body + 14);
            if (format == 0xFFFE && len >= 26 && body + 26 <= size) format = rd16(d + body + 24);  // sub-format GUID
            haveFmt = true;
        } else if (std::memcmp(ck, "data", 4) == 0) {
            dataPos = body;
            // Streaming recorders leave 0 or 0xFFFFFFFF here; take whatever is left in the file.
            if (len == 0 || len == 0xFFFFFFFFu || body + len > size) len = size - body;
            dataLen = len;
            haveData = true;
            break;
        }
        pos = body + len + (len & 1);
    }

    if (!haveFmt || !haveData) {
        error = "no fmt/data chunk in " + path;
        return false;
    }
    if (format != 1 && format != 3) {
        error = "unsupported WAV encoding (format tag " + std::to_string(format) + ") in " + path + "; " + kConvertHint;
        return false;
    }
    if (channels < 1 || sampleRate == 0 || bits == 0) {
        error = "invalid WAV header in " + path;
        return false;
    }
    const bool isFloat = (format == 3);
    if (isFloat ? (bits != 32 && bits != 64) : (bits != 8 && bits != 16 && bits != 24 && bits != 32)) {
        error = "unsupported sample size " + std::to_string(bits) + " bit in " + path;
        return false;
    }
    const size_t bytesPerSample = bits / 8;
    if (blockAlign != bytesPerSample * channels) blockAlign = static_cast<uint16_t>(bytesPerSample * channels);
    const size_t nFrames = dataLen / blockAlign;

    out = WavAudio{};
    out.sampleRate = static_cast<int>(sampleRate);
    out.bitsPerSample = bits;
    out.isFloat = isFloat;
    out.channels.assign(channels, std::vector<double>(nFrames, 0.0));

    for (size_t f = 0; f < nFrames; ++f) {
        for (size_t c = 0; c < channels; ++c) {
            const unsigned char* p = d + dataPos + f * blockAlign + c * bytesPerSample;
            double v = 0.0;
            if (isFloat) {
                if (bits == 32) {
                    uint32_t u = rd32(p);
                    float fl;
                    std::memcpy(&fl, &u, 4);
                    v = fl;
                } else {
                    uint64_t u = static_cast<uint64_t>(rd32(p)) | (static_cast<uint64_t>(rd32(p + 4)) << 32);
                    std::memcpy(&v, &u, 8);
                }
            } else if (bits == 8) {
                v = (static_cast<double>(p[0]) - 128.0) / 128.0;
            } else if (bits == 16) {
                v = static_cast<int16_t>(rd16(p)) / 32768.0;
            } else if (bits == 24) {
                int32_t s = static_cast<int32_t>(p[0] | (p[1] << 8) | (p[2] << 16));
                if (s & 0x800000) s |= ~0xFFFFFF;
                v = s / 8388608.0;
            } else {
                v = static_cast<int32_t>(rd32(p)) / 2147483648.0;
            }
            if (!std::isfinite(v)) v = 0.0;
            out.channels[c][f] = v;
        }
    }
    return true;
}

std::vector<double> monoFromWav(const WavAudio& wav, int channel) {
    if (wav.channels.empty()) return {};
    if (channel >= 0 && static_cast<size_t>(channel) < wav.channels.size()) return wav.channels[static_cast<size_t>(channel)];
    std::vector<double> m(wav.frames(), 0.0);
    for (const auto& ch : wav.channels) {
        for (size_t i = 0; i < m.size(); ++i) m[i] += ch[i];
    }
    const double inv = 1.0 / static_cast<double>(wav.channels.size());
    for (double& v : m) v *= inv;
    return m;
}

double clippedFraction(const std::vector<double>& samples) {
    if (samples.empty()) return 0.0;
    size_t n = 0;
    for (double v : samples) {
        if (std::abs(v) >= 0.999) ++n;
    }
    return static_cast<double>(n) / static_cast<double>(samples.size());
}

bool writeWavMono(const std::string& path, const std::vector<double>& samples, int sampleRate, int bitsPerSample,
                  std::string& error) {
    if (bitsPerSample != 16 && bitsPerSample != 24 && bitsPerSample != 32) {
        error = "writeWavMono: bitsPerSample must be 16, 24 or 32";
        return false;
    }
    const bool isFloat = (bitsPerSample == 32);
    const uint32_t bytesPer = static_cast<uint32_t>(bitsPerSample / 8);
    const uint32_t dataBytes = static_cast<uint32_t>(samples.size()) * bytesPer;

    std::string s;
    s.reserve(44 + dataBytes);
    s += "RIFF";
    wr32(s, 36 + dataBytes);
    s += "WAVE";
    s += "fmt ";
    wr32(s, 16);
    wr16(s, isFloat ? 3 : 1);
    wr16(s, 1);
    wr32(s, static_cast<uint32_t>(sampleRate));
    wr32(s, static_cast<uint32_t>(sampleRate) * bytesPer);
    wr16(s, static_cast<uint16_t>(bytesPer));
    wr16(s, static_cast<uint16_t>(bitsPerSample));
    s += "data";
    wr32(s, dataBytes);
    for (double v : samples) {
        if (isFloat) {
            const float fl = static_cast<float>(v);
            uint32_t u;
            std::memcpy(&u, &fl, 4);
            wr32(s, u);
        } else if (bitsPerSample == 16) {
            const double c = std::clamp(v, -1.0, 1.0);
            const int32_t q = static_cast<int32_t>(std::lrint(c * 32767.0));
            wr16(s, static_cast<uint16_t>(static_cast<int16_t>(q)));
        } else {
            const double c = std::clamp(v, -1.0, 1.0);
            const int32_t q = static_cast<int32_t>(std::lrint(c * 8388607.0));
            s.push_back(static_cast<char>(q & 0xFF));
            s.push_back(static_cast<char>((q >> 8) & 0xFF));
            s.push_back(static_cast<char>((q >> 16) & 0xFF));
        }
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        error = "cannot write " + path;
        return false;
    }
    out.write(s.data(), static_cast<std::streamsize>(s.size()));
    if (!out.good()) {
        error = "write failed for " + path;
        return false;
    }
    return true;
}

} // namespace ff::analysis
