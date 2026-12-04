#include "formant/common/Types.hpp"
#include "formant/dsp/AudioEngine.hpp"
#include "formant/fem/SparseFemSolver.hpp"
#include "formant/geometry/ParametricBuilders.hpp"
#include "formant/schema/JsonSpecIo.hpp"
#include "formant/schema/ParamRegistry.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>
#include <memory>

using namespace ff;

static bool writeStereoWav(const std::string& path,
                           const std::vector<float>& L,
                           const std::vector<float>& R,
                           int sampleRate) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    uint32_t numSamples = static_cast<uint32_t>(std::min(L.size(), R.size()));
    uint32_t dataBytes = numSamples * 2 * sizeof(int16_t);
    uint32_t chunkSize = 36 + dataBytes;
    uint16_t audioFormat = 1, channels = 2, bits = 16, blockAlign = 4;
    uint32_t sr = static_cast<uint32_t>(sampleRate), byteRate = sr * blockAlign, sub1 = 16;

    out.write("RIFF", 4);
    out.write(reinterpret_cast<const char*>(&chunkSize), 4);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    out.write(reinterpret_cast<const char*>(&sub1), 4);
    out.write(reinterpret_cast<const char*>(&audioFormat), 2);
    out.write(reinterpret_cast<const char*>(&channels), 2);
    out.write(reinterpret_cast<const char*>(&sr), 4);
    out.write(reinterpret_cast<const char*>(&byteRate), 4);
    out.write(reinterpret_cast<const char*>(&blockAlign), 2);
    out.write(reinterpret_cast<const char*>(&bits), 2);
    out.write("data", 4);
    out.write(reinterpret_cast<const char*>(&dataBytes), 4);

    for (uint32_t i = 0; i < numSamples; ++i) {
        auto toI16 = [](float x) -> int16_t {
            float c = std::clamp(x, -1.0f, 1.0f);
            return static_cast<int16_t>(std::lrint(c * 32767.0f));
        };
        int16_t sL = toI16(L[i]), sR = toI16(R[i]);
        out.write(reinterpret_cast<const char*>(&sL), 2);
        out.write(reinterpret_cast<const char*>(&sR), 2);
    }
    return out.good();
}

// Radix-2 Cooley-Tukey FFT on power-of-2 size
static void fft(std::vector<std::complex<double>>& a) {
    size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        double ang = -kTwoPi / static_cast<double>(len);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (size_t j = 0; j < len / 2; ++j) {
                auto u = a[i + j];
                auto v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}

static void analyzePreset(const FactoryPreset& preset, const std::string& outDir) {
    constexpr int kSampleRate = 48000;
    constexpr int kTotalFrames = kSampleRate * 2; // 2.0s render
    constexpr int kBlock = 128;

    MeshData mesh = buildParametricInstrumentMesh(preset.spec);
    ModalSnapshot snap = SparseFemSolver::solve(mesh, preset.spec);

    auto engineOwner = std::make_unique<dsp::AudioEngine>(); // ~1.15 MB: too big for Windows' 1 MB stack
    dsp::AudioEngine& engine = *engineOwner;
    engine.prepare(kSampleRate);
    engine.loadModalSnapshot(mesh, snap, preset.spec);
    engine.setSynthParams(preset.synth);

    std::vector<float> bufL(kTotalFrames, 0.0f);
    std::vector<float> bufR(kTotalFrames, 0.0f);

    engine.noteOn(60, 0.90f);
    if (preset.synth.excitation == ExcitationType::Bow) {
        // Hold bow for 1.2s then release
    }

    auto t0 = std::chrono::steady_clock::now();
    const bool sustained = (preset.synth.excitation == ExcitationType::Bow ||
                            preset.synth.excitation == ExcitationType::AirJet ||
                            preset.synth.excitation == ExcitationType::SingleReed);
    for (int pos = 0; pos < kTotalFrames; pos += kBlock) {
        if (pos == kSampleRate && sustained) {
            engine.noteOff(60);
        }
        int n = std::min(kBlock, kTotalFrames - pos);
        engine.processBlock(&bufL[pos], &bufR[pos], n);
    }
    auto t1 = std::chrono::steady_clock::now();
    double renderMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    double rtFactor = 2000.0 / std::max(renderMs, 0.01);

    float peak = 0.0f;
    double dc = 0.0;
    bool hasNan = false;
    for (int i = 0; i < kTotalFrames; ++i) {
        if (!std::isfinite(bufL[i]) || !std::isfinite(bufR[i])) {
            hasNan = true;
            continue;
        }
        float m = 0.5f * (bufL[i] + bufR[i]);
        dc += m;
        peak = std::max(peak, std::max(std::abs(bufL[i]), std::abs(bufR[i])));
    }
    dc /= static_cast<double>(kTotalFrames);
    double peakDb = 20.0 * std::log10(std::max(static_cast<double>(peak), 1e-9));

    // Spectral centroid & top peaks on first 16384 samples
    constexpr size_t kN = 16384;
    std::vector<std::complex<double>> spec(kN, {0.0, 0.0});
    for (size_t i = 0; i < kN; ++i) {
        double win = 0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(i) / static_cast<double>(kN - 1)));
        spec[i] = {0.5 * (bufL[i] + bufR[i]) * win, 0.0};
    }
    fft(spec);

    double magSum = 0.0, weightedFreq = 0.0;
    struct BinPeak { double freq; double mag; };
    std::vector<BinPeak> bins;
    for (size_t k = 2; k < kN / 2; ++k) {
        double freq = static_cast<double>(k) * kSampleRate / static_cast<double>(kN);
        double mag = std::abs(spec[k]);
        magSum += mag;
        weightedFreq += freq * mag;
        if (k > 2 && k + 1 < kN / 2) {
            if (mag > std::abs(spec[k - 1]) && mag > std::abs(spec[k + 1])) {
                bins.push_back({freq, mag});
            }
        }
    }
    std::sort(bins.begin(), bins.end(), [](const BinPeak& a, const BinPeak& b) { return a.mag > b.mag; });
    double centroid = magSum > 1e-12 ? (weightedFreq / magSum) : 0.0;

    std::filesystem::create_directories(outDir);
    std::string wavPath = outDir + "/" + preset.slug + ".wav";
    writeStereoWav(wavPath, bufL, bufR, kSampleRate);

    double f0 = snap.modes.empty() ? 0.0 : snap.modes[0].frequencyHz;
    std::cout << "  {\n"
              << "    \"slug\": \"" << preset.slug << "\",\n"
              << "    \"name\": \"" << preset.name << "\",\n"
              << "    \"solveTimeMs\": " << snap.solveTimeMs << ",\n"
              << "    \"dofCount\": " << snap.dofCount << ",\n"
              << "    \"modeCount\": " << snap.modes.size() << ",\n"
              << "    \"femFundamentalHz\": " << f0 << ",\n"
              << "    \"helmholtzHz\": " << snap.helmholtzFreqHz << ",\n"
              << "    \"spectralCentroidHz\": " << centroid << ",\n"
              << "    \"topPeaksHz\": [";
    for (size_t i = 0; i < std::min<size_t>(5, bins.size()); ++i) {
        std::cout << (i > 0 ? ", " : "") << bins[i].freq;
    }
    std::cout << "],\n"
              << "    \"peakDb\": " << peakDb << ",\n"
              << "    \"dcOffset\": " << dc << ",\n"
              << "    \"hasNanOrInf\": " << (hasNan ? "true" : "false") << ",\n"
              << "    \"realtimeFactor\": " << rtFactor << ",\n"
              << "    \"wavPath\": \"" << wavPath << "\"\n"
              << "  }";
}

int main(int argc, char** argv) {
    bool allPresets = true;
    int singleIdx = 0;
    std::string specFile;
    std::string outDir = "build/renders";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--preset" && i + 1 < argc) {
            allPresets = false;
            singleIdx = std::stoi(argv[++i]);
        } else if (arg == "--spec" && i + 1 < argc) {
            allPresets = false;
            specFile = argv[++i];
        } else if (arg == "--out-dir" && i + 1 < argc) {
            outDir = argv[++i];
        }
    }

    if (!specFile.empty()) {
        std::ifstream ifs(specFile);
        if (!ifs) {
            std::cerr << "Failed to open spec file: " << specFile << "\n";
            return 1;
        }
        std::string json((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        FactoryPreset customPreset;
        std::string err;
        if (!parseInstrumentJson(json, customPreset, err)) {
            std::cerr << "Invalid .ffinst.json (" << specFile << "): " << err << "\n";
            return 1;
        }
        std::cout << "[\n";
        analyzePreset(customPreset, outDir);
        std::cout << "\n]\n";
        return 0;
    }

    auto presets = getFactoryPresets();
    std::cout << "[\n";
    if (allPresets) {
        for (size_t i = 0; i < presets.size(); ++i) {
            analyzePreset(presets[i], outDir);
            std::cout << (i + 1 < presets.size() ? ",\n" : "\n");
        }
    } else {
        analyzePreset(getFactoryPresetByIndex(singleIdx), outDir);
        std::cout << "\n";
    }
    std::cout << "]\n";
    return 0;
}
