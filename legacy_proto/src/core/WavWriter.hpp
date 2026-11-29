#pragma once

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>

namespace ff {

class WavWriter {
public:
    static bool writeStereo16(const std::string& path,
                              const std::vector<float>& left,
                              const std::vector<float>& right,
                              int sampleRate = 48000) {
        size_t numSamples = std::min(left.size(), right.size());
        std::ofstream out(path, std::ios::binary);
        if (!out) return false;

        uint16_t numChannels = 2;
        uint16_t bitsPerSample = 16;
        uint32_t byteRate = static_cast<uint32_t>(sampleRate) * numChannels * (bitsPerSample / 8);
        uint16_t blockAlign = numChannels * (bitsPerSample / 8);
        uint32_t dataSize = static_cast<uint32_t>(numSamples * numChannels * (bitsPerSample / 8));
        uint32_t chunkSize = 36 + dataSize;

        out.write("RIFF", 4);
        writeU32(out, chunkSize);
        out.write("WAVE", 4);

        out.write("fmt ", 4);
        writeU32(out, 16); // PCM chunk size
        writeU16(out, 1);  // PCM format
        writeU16(out, numChannels);
        writeU32(out, static_cast<uint32_t>(sampleRate));
        writeU32(out, byteRate);
        writeU16(out, blockAlign);
        writeU16(out, bitsPerSample);

        out.write("data", 4);
        writeU32(out, dataSize);

        for (size_t i = 0; i < numSamples; ++i) {
            float l = std::clamp(left[i], -1.0f, 1.0f);
            float r = std::clamp(right[i], -1.0f, 1.0f);
            int16_t li = static_cast<int16_t>(std::lrint(l * 32767.0f));
            int16_t ri = static_cast<int16_t>(std::lrint(r * 32767.0f));
            writeI16(out, li);
            writeI16(out, ri);
        }
        return out.good();
    }

private:
    static void writeU32(std::ofstream& o, uint32_t v) {
        char b[4] = {
            static_cast<char>(v & 0xFF),
            static_cast<char>((v >> 8) & 0xFF),
            static_cast<char>((v >> 16) & 0xFF),
            static_cast<char>((v >> 24) & 0xFF)
        };
        o.write(b, 4);
    }
    static void writeU16(std::ofstream& o, uint16_t v) {
        char b[2] = {
            static_cast<char>(v & 0xFF),
            static_cast<char>((v >> 8) & 0xFF)
        };
        o.write(b, 2);
    }
    static void writeI16(std::ofstream& o, int16_t v) {
        writeU16(o, static_cast<uint16_t>(v));
    }
};

} // namespace ff
