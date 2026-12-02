#pragma once

// Offline WAV reading and writing for the measurement tools (not used by the audio engine or the plugin).

#include <string>
#include <vector>

namespace ff::analysis {

struct WavAudio {
    int sampleRate = 0;
    int bitsPerSample = 0;
    bool isFloat = false;
    // One vector per channel, samples scaled so that full scale is +-1.
    std::vector<std::vector<double>> channels;

    size_t frames() const { return channels.empty() ? 0 : channels.front().size(); }
};

// Reads RIFF/WAVE with integer PCM (8, 16, 24, 32 bit) or IEEE float (32, 64 bit), also WAVE_FORMAT_EXTENSIBLE.
// Compressed files (m4a, mp3, ...) are rejected with a message that names the macOS conversion command.
bool readWavFile(const std::string& path, WavAudio& out, std::string& error);

// Mono signal from a recording: channel >= 0 picks that channel, channel < 0 averages all channels.
std::vector<double> monoFromWav(const WavAudio& wav, int channel);

// Fraction of samples at or beyond 99.9% of full scale in the given channel.
double clippedFraction(const std::vector<double>& samples);

// Writes a mono WAV. bitsPerSample: 16 or 24 (integer PCM, clipped to full scale) or 32 (IEEE float, not clipped).
bool writeWavMono(const std::string& path, const std::vector<double>& samples, int sampleRate, int bitsPerSample,
                  std::string& error);

} // namespace ff::analysis
