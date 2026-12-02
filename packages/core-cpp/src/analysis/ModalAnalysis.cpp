#include "formant/analysis/ModalAnalysis.hpp"

#include <Eigen/Dense>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <numeric>

namespace ff::analysis {

namespace {

using cd = std::complex<double>;
constexpr double kPi = 3.14159265358979323846;

size_t nextPow2(size_t n) {
    size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}

void fftInPlace(std::vector<cd>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    std::vector<cd> tw(n / 2);
    for (size_t k = 0; k < n / 2; ++k) tw[k] = std::polar(1.0, -2.0 * kPi * static_cast<double>(k) / static_cast<double>(n));
    for (size_t len = 2; len <= n; len <<= 1) {
        const size_t half = len / 2, step = n / len;
        for (size_t i = 0; i < n; i += len) {
            for (size_t j = 0; j < half; ++j) {
                const cd u = a[i + j];
                const cd v = a[i + j + half] * tw[j * step];
                a[i + j] = u + v;
                a[i + j + half] = u - v;
            }
        }
    }
}

// Blackman-Harris window of length len.
double blackmanHarris(size_t i, size_t len) {
    const double x = 2.0 * kPi * static_cast<double>(i) / static_cast<double>(std::max<size_t>(len - 1, 1));
    return 0.35875 - 0.48829 * std::cos(x) + 0.14128 * std::cos(2.0 * x) - 0.01168 * std::cos(3.0 * x);
}

// Gain of a Hann window on an exponentially decaying amplitude: a frame of length W reads A(centre) * G(sigma W).
double hannDecayGain(double sigmaW) {
    if (sigmaW < 1e-6) return 1.0;
    const double h = 0.5 * sigmaW;
    return (std::sinh(h) / h) / (1.0 + (sigmaW / (2.0 * kPi)) * (sigmaW / (2.0 * kPi)));
}

double percentile(std::vector<double> v, double q) {
    if (v.empty()) return 0.0;
    const size_t k = std::min(v.size() - 1, static_cast<size_t>(q * static_cast<double>(v.size())));
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.end());
    return v[k];
}

double wrapPi(double a) {
    while (a > kPi) a -= 2.0 * kPi;
    while (a <= -kPi) a += 2.0 * kPi;
    return a;
}

// Sliding Hann-windowed transform of sig at one frequency. X[j] is the complex amplitude of a frame that starts at
// j * hop; tc[j] is the frame centre in seconds from the start of sig. amp = 2 |X| / sum(h) is the sinusoid amplitude.
struct FrameSeries {
    std::vector<cd> X;
    std::vector<double> tc;
    std::vector<double> amp;
};

FrameSeries slidingTransform(const double* sig, size_t len, double fHz, double fs, size_t Wn, size_t hop) {
    FrameSeries fr;
    if (Wn < 8 || len < Wn) return fr;
    std::vector<double> h(Wn);
    double hs = 0.0;
    for (size_t n = 0; n < Wn; ++n) {
        h[n] = 0.5 - 0.5 * std::cos(2.0 * kPi * (static_cast<double>(n) + 0.5) / static_cast<double>(Wn));
        hs += h[n];
    }
    std::vector<cd> z(len);
    const double w = 2.0 * kPi * fHz / fs;
    const cd step = std::polar(1.0, -w);
    cd ph(1.0, 0.0);
    for (size_t m = 0; m < len; ++m) {
        if (m % 2048 == 0) ph = std::polar(1.0, -w * static_cast<double>(m));
        z[m] = sig[m] * ph;
        ph *= step;
    }
    for (size_t start = 0; start + Wn <= len; start += hop) {
        cd acc(0.0, 0.0);
        for (size_t n = 0; n < Wn; ++n) acc += h[n] * z[start + n];
        fr.X.push_back(acc);
        fr.tc.push_back((static_cast<double>(start) + 0.5 * static_cast<double>(Wn)) / fs);
        fr.amp.push_back(2.0 * std::abs(acc) / hs);
    }
    return fr;
}

std::string joinNotes(const std::vector<std::string>& notes) {
    std::string s;
    for (const auto& n : notes) {
        if (!s.empty()) s += "; ";
        s += n;
    }
    return s;
}

} // namespace

bool fitEnergyDecay(const std::vector<double>& t, const std::vector<double>& E, DecayFit& out) {
    const size_t J = t.size();
    if (J < 5 || E.size() != J) return false;
    std::vector<double> tau(J);
    for (size_t j = 0; j < J; ++j) tau[j] = t[j] - t[0];
    if (!(tau[J - 1] > 0.0)) return false;

    const double tiny = 1e-300;
    double eMax = tiny;
    for (double v : E) eMax = std::max(eMax, v);
    const double aMin = std::log(tiny);
    const double aMax = std::log(eMax) + 14.0;
    double eFirst = 0.5 * (E[0] + E[1]);
    eFirst = std::max(eFirst, tiny);
    const size_t tailN = std::max<size_t>(2, J / 6);
    double tail = 0.0;
    for (size_t j = J - tailN; j < J; ++j) tail += E[j];
    tail = std::max(tail / static_cast<double>(tailN), tiny);

    // Starting point: log-linear regression over the frames well above the tail.
    const bool decayed = tail < 0.1 * eFirst;
    std::vector<double> xs, ys;
    for (size_t j = 0; j < J; ++j) {
        if (E[j] <= 0.0) continue;
        if (!decayed || E[j] > 4.0 * tail) {
            xs.push_back(tau[j]);
            ys.push_back(std::log(E[j]));
        }
    }
    double sigma0 = 1e-3, a0 = std::log(eFirst);
    if (xs.size() >= 3) {
        const double mx = std::accumulate(xs.begin(), xs.end(), 0.0) / static_cast<double>(xs.size());
        const double my = std::accumulate(ys.begin(), ys.end(), 0.0) / static_cast<double>(ys.size());
        double sxx = 0.0, sxy = 0.0;
        for (size_t i = 0; i < xs.size(); ++i) {
            sxx += (xs[i] - mx) * (xs[i] - mx);
            sxy += (xs[i] - mx) * (ys[i] - my);
        }
        if (sxx > 0.0) {
            const double slope = sxy / sxx;
            sigma0 = std::max(-0.5 * slope, 1e-3);
            a0 = my - slope * mx;
        }
    }
    a0 = std::clamp(a0, aMin, aMax);
    const double b0 = std::log(decayed ? tail : 1e-6 * eFirst);

    struct Par {
        double a, s, b;
    };
    Par p{a0, sigma0, b0};

    auto evaluate = [&](const Par& q, Eigen::VectorXd& r, Eigen::MatrixXd* Jac) {
        const double Nn = std::exp(q.b);
        for (size_t j = 0; j < J; ++j) {
            const double S = std::exp(q.a - 2.0 * q.s * tau[j]);
            const double m = S + Nn;
            r(static_cast<Eigen::Index>(j)) = (E[j] - m) / m;
            if (Jac) {
                const double k = -E[j] / (m * m);
                (*Jac)(static_cast<Eigen::Index>(j), 0) = k * S;
                (*Jac)(static_cast<Eigen::Index>(j), 1) = k * (-2.0 * tau[j] * S);
                (*Jac)(static_cast<Eigen::Index>(j), 2) = k * Nn;
            }
        }
    };

    Eigen::VectorXd r(static_cast<Eigen::Index>(J)), rNew(static_cast<Eigen::Index>(J));
    Eigen::MatrixXd Jac(static_cast<Eigen::Index>(J), 3);
    evaluate(p, r, &Jac);
    double cost = r.squaredNorm();
    double lambda = 1e-3;
    for (int it = 0; it < 200; ++it) {
        Eigen::Matrix3d A = Jac.transpose() * Jac;
        const Eigen::Vector3d g = Jac.transpose() * r;
        for (int d = 0; d < 3; ++d) A(d, d) += lambda * std::max(A(d, d), 1e-12);
        const Eigen::Vector3d delta = A.ldlt().solve(-g);
        Par q{std::clamp(p.a + delta(0), aMin, aMax),
              std::clamp(p.s + delta(1), 0.0, 1e5),
              std::clamp(p.b + delta(2), -300.0, 300.0)};
        evaluate(q, rNew, nullptr);
        const double newCost = rNew.squaredNorm();
        if (std::isfinite(newCost) && newCost < cost) {
            const double rel = (cost - newCost) / std::max(cost, 1e-30);
            p = q;
            evaluate(p, r, &Jac);
            cost = newCost;
            lambda = std::max(lambda / 3.0, 1e-9);
            if (rel < 1e-10 && delta.norm() < 1e-9) break;
        } else {
            lambda *= 4.0;
            if (lambda > 1e12) break;
        }
    }

    out = DecayFit{};
    out.sigma = p.s;
    out.power0 = std::exp(p.a);
    out.noisePower = std::exp(p.b);
    double sumSq = 0.0;
    int nSq = 0, above = 0;
    double lastSignal = 0.0;
    for (size_t j = 0; j < J; ++j) {
        const double S = std::exp(p.a - 2.0 * p.s * tau[j]);
        const double m = S + out.noisePower;
        if (S >= 10.0 * out.noisePower && E[j] > 0.0) {
            const double l = std::log(E[j] / m);
            sumSq += l * l;
            ++nSq;
        }
        if (S >= 4.0 * out.noisePower) {
            ++above;
            lastSignal = tau[j];
        }
    }
    out.rmsLog = nSq > 0 ? std::sqrt(sumSq / nSq) : 0.0;
    out.framesAboveNoise = above;
    out.dropDb = 8.685889638 * out.sigma * lastSignal;
    return true;
}

bool analyzeImpact(const std::vector<double>& x, double fs, const ImpactAnalysisOptions& opt, ImpactAnalysis& out,
                   std::string& error) {
    out = ImpactAnalysis{};
    out.sampleRate = fs;
    out.noiseFloorDbfs = -300.0;
    const size_t n = x.size();
    if (fs < 8000.0) {
        error = "the sample rate is below 8 kHz";
        return false;
    }
    if (n < static_cast<size_t>(0.3 * fs)) {
        error = "the recording is shorter than 0.3 s";
        return false;
    }
    out.durationSec = static_cast<double>(n) / fs;

    double peak = 0.0;
    size_t clipped = 0;
    double mean = 0.0;
    for (double v : x) {
        peak = std::max(peak, std::abs(v));
        if (std::abs(v) >= 0.999) ++clipped;
        mean += v;
    }
    mean /= static_cast<double>(n);
    out.peakFullScale = peak;
    out.clippedFraction = static_cast<double>(clipped) / static_cast<double>(n);
    if (peak < 1e-6) {
        error = "the recording is silent";
        return false;
    }
    if (out.clippedFraction > 0.001) {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "the recording clips (%.2f%% of the samples are at full scale): lower the input level and hit again",
                      100.0 * out.clippedFraction);
        out.warnings.push_back(buf);
    }

    // ---- onset of the strike: start of the loud region that ends in the strongest millisecond ----
    const size_t block = std::max<size_t>(1, static_cast<size_t>(std::lround(0.001 * fs)));
    const size_t nb = n / block;
    std::vector<double> env(nb, 0.0);
    for (size_t b = 0; b < nb; ++b) {
        double s = 0.0;
        for (size_t i = 0; i < block; ++i) {
            const double v = x[b * block + i] - mean;
            s += v * v;
        }
        env[b] = std::sqrt(s / static_cast<double>(block));
    }
    const size_t bmax = static_cast<size_t>(std::max_element(env.begin(), env.end()) - env.begin());
    const double emax = env[bmax];
    const double thr = std::min(0.2 * emax, std::max(0.02 * emax, 3.0 * percentile(env, 0.10)));
    size_t b0 = bmax;
    while (b0 > 0 && env[b0 - 1] > thr) --b0;
    const size_t onset = b0 * block;
    out.onsetSec = static_cast<double>(onset) / fs;

    // ---- lead-in noise ----
    const size_t guard = 5 * block;
    const size_t pre = onset > guard ? onset - guard : 0;
    double noiseRms = -1.0;
    if (pre >= static_cast<size_t>(0.1 * fs)) {
        double m = 0.0;
        for (size_t i = 0; i < pre; ++i) m += x[i];
        m /= static_cast<double>(pre);
        double s = 0.0;
        for (size_t i = 0; i < pre; ++i) s += (x[i] - m) * (x[i] - m);
        noiseRms = std::sqrt(s / static_cast<double>(pre));
        out.noiseFloorDbfs = 20.0 * std::log10(std::max(noiseRms, 1e-12));
    } else {
        out.warnings.push_back(
            "there is no quiet lead-in before the strike (record 1 s of silence first): noise floor, hum check and the "
            "end of the ringing are estimated less reliably");
    }

    // ---- analysis segment ----
    const size_t t0 = onset + static_cast<size_t>(std::lround(opt.skipMs * 1e-3 * fs));
    size_t tEnd = std::min(n, t0 + static_cast<size_t>(std::lround(opt.maxSeconds * fs)));
    if (tEnd <= t0 || tEnd - t0 < static_cast<size_t>(0.25 * fs)) {
        error = "less than 0.25 s of recording after the strike";
        return false;
    }
    if (noiseRms > 0.0) {
        // Drop the part that is only noise: it adds noise to the spectrum without adding signal.
        const size_t blk = static_cast<size_t>(std::lround(0.02 * fs));
        size_t lastLoud = t0;
        for (size_t s = t0; s + blk <= tEnd; s += blk) {
            double e = 0.0;
            for (size_t i = 0; i < blk; ++i) e += x[s + i] * x[s + i];
            if (std::sqrt(e / static_cast<double>(blk)) > 2.5 * noiseRms) lastLoud = s + blk;
        }
        const size_t keep = std::min(tEnd, lastLoud + static_cast<size_t>(0.2 * fs));
        tEnd = std::max(keep, std::min(tEnd, t0 + static_cast<size_t>(0.3 * fs)));
    }
    out.analysisStartSec = static_cast<double>(t0) / fs;
    out.analysisEndSec = static_cast<double>(tEnd) / fs;
    const size_t len = tEnd - t0;
    const double segSeconds = static_cast<double>(len) / fs;

    // A second strike (hammer bounce) inside the segment makes the decays meaningless.
    {
        const size_t blk = static_cast<size_t>(std::lround(0.005 * fs));
        std::vector<double> e5;
        for (size_t s = t0; s + blk <= tEnd; s += blk) {
            double e = 0.0;
            for (size_t i = 0; i < blk; ++i) e += x[s + i] * x[s + i];
            e5.push_back(std::sqrt(e / static_cast<double>(blk)));
        }
        for (size_t j = 10; j < e5.size(); ++j) {
            double lo = std::numeric_limits<double>::max();
            for (size_t k = j - 8; k < j; ++k) lo = std::min(lo, e5[k]);
            if (lo > 4.0 * (noiseRms > 0.0 ? noiseRms : 1e-9) && e5[j] > 3.0 * lo) {
                out.warnings.push_back("the level jumps up " + std::to_string(static_cast<int>(out.analysisStartSec * 1000.0 + 5.0 * j)) +
                                       " ms after the start of the analysis: a second hit or a bounce? Hit once and let the hammer "
                                       "come off at once");
                break;
            }
        }
    }

    std::vector<double> seg(x.begin() + static_cast<std::ptrdiff_t>(t0), x.begin() + static_cast<std::ptrdiff_t>(tEnd));
    {
        double m = std::accumulate(seg.begin(), seg.end(), 0.0) / static_cast<double>(seg.size());
        for (double& v : seg) v -= m;
    }

    // ---- spectrum and peak picking ----
    const size_t N = std::max<size_t>(4096, nextPow2(len));
    std::vector<cd> buf(N, cd(0.0, 0.0));
    // Falling half of a Blackman-Harris window: the strike is at the start of the segment, so the energy of a decaying mode
    // sits there and a symmetric window would erase the fast-decaying ones. The abrupt start is the natural onset of the
    // ringing; the smooth end avoids a second discontinuity.
    for (size_t i = 0; i < len; ++i) buf[i] = seg[i] * blackmanHarris(len + i, 2 * len);
    fftInPlace(buf);
    const size_t half = N / 2;
    const double df = fs / static_cast<double>(N);
    out.binHz = df;
    std::vector<double> mag(half + 1);
    for (size_t k = 0; k <= half; ++k) mag[k] = std::abs(buf[k]);
    buf.clear();
    buf.shrink_to_fit();

    const double fmax = opt.maxFreqHz > 0.0 ? opt.maxFreqHz : std::min(0.45 * fs, 20000.0);
    const size_t kmin = std::max<size_t>(3, static_cast<size_t>(std::ceil(std::max(opt.minFreqHz, 1.0) / df)));
    const size_t kmax = std::min(half - 3, static_cast<size_t>(std::floor(std::min(fmax, 0.49 * fs) / df)));
    if (kmax <= kmin + 16) {
        error = "the frequency range is empty";
        return false;
    }

    // Local noise floor: median magnitude per ~250 Hz block, interpolated in dB.
    const size_t blockBins = std::max<size_t>(64, static_cast<size_t>(std::lround(250.0 / df)));
    std::vector<double> centreK, floorDb;
    for (size_t k0 = kmin; k0 <= kmax; k0 += blockBins) {
        const size_t k1 = std::min(kmax + 1, k0 + blockBins);
        std::vector<double> tmp(mag.begin() + static_cast<std::ptrdiff_t>(k0), mag.begin() + static_cast<std::ptrdiff_t>(k1));
        centreK.push_back(0.5 * static_cast<double>(k0 + k1));
        floorDb.push_back(20.0 * std::log10(std::max(percentile(tmp, 0.5), 1e-30)));
    }
    auto floorAt = [&](size_t k) {
        const double kk = static_cast<double>(k);
        if (centreK.size() == 1 || kk <= centreK.front()) return floorDb.front();
        if (kk >= centreK.back()) return floorDb.back();
        const size_t i = static_cast<size_t>(std::upper_bound(centreK.begin(), centreK.end(), kk) - centreK.begin());
        const double u = (kk - centreK[i - 1]) / (centreK[i] - centreK[i - 1]);
        return floorDb[i - 1] + u * (floorDb[i] - floorDb[i - 1]);
    };

    struct Cand {
        double f;
        double mag;
        double snrDb;
    };
    std::vector<Cand> cands;
    double globalMax = 0.0;
    for (size_t k = kmin; k <= kmax; ++k) globalMax = std::max(globalMax, mag[k]);
    for (size_t k = kmin + 1; k < kmax; ++k) {
        if (!(mag[k] > mag[k - 1] && mag[k] >= mag[k + 1])) continue;
        const double snr = 20.0 * std::log10(std::max(mag[k], 1e-30)) - floorAt(k);
        if (snr < opt.peakSnrDb) continue;
        // A real resonance falls away on both sides: walking outward the level drops by 6 dB before it ever rises above
        // the peak. Noise ripple on the skirt of a strong peak passes the test against the floor, but on the side that
        // faces the strong peak the skirt keeps rising, so it is rejected here.
        {
            const size_t reach = std::max<size_t>(24, static_cast<size_t>(40.0 / df));
            const double halfLevel = 0.5 * mag[k];
            bool fellLeft = false, fellRight = false, rose = false;
            for (size_t d = 1; d <= reach && k > d; ++d) {
                const double v = mag[k - d];
                if (v > mag[k]) {
                    rose = true;
                    break;
                }
                if (v < halfLevel) {
                    fellLeft = true;
                    break;
                }
            }
            for (size_t d = 1; !rose && d <= reach && k + d <= half; ++d) {
                const double v = mag[k + d];
                if (v > mag[k]) {
                    rose = true;
                    break;
                }
                if (v < halfLevel) {
                    fellRight = true;
                    break;
                }
            }
            if (rose || !fellLeft || !fellRight) continue;
        }
        const double a = std::log(std::max(mag[k - 1], 1e-30)), b = std::log(mag[k]), c = std::log(std::max(mag[k + 1], 1e-30));
        const double den = a - 2.0 * b + c;
        const double delta = den < 0.0 ? std::clamp(0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
        cands.push_back({(static_cast<double>(k) + delta) * df, std::exp(b - 0.25 * (a - c) * delta), snr});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& p, const Cand& q) { return p.mag > q.mag; });
    if (static_cast<int>(cands.size()) > opt.maxModes) cands.resize(static_cast<size_t>(opt.maxModes));
    std::sort(cands.begin(), cands.end(), [](const Cand& p, const Cand& q) { return p.f < q.f; });

    // Spectrum for plotting (max-hold).
    {
        const size_t points = 3000;
        const double span = static_cast<double>(kmax - kmin);
        const size_t per = std::max<size_t>(1, static_cast<size_t>(std::ceil(span / static_cast<double>(points))));
        out.spectrumStartHz = static_cast<double>(kmin) * df;
        out.spectrumStepHz = static_cast<double>(per) * df;
        for (size_t k = kmin; k <= kmax; k += per) {
            double m = 0.0;
            for (size_t i = k; i < std::min(k + per, kmax + 1); ++i) m = std::max(m, mag[i]);
            out.spectrumDb.push_back(static_cast<float>(20.0 * std::log10(std::max(m, 1e-30) / std::max(globalMax, 1e-30))));
        }
    }

    // ---- per mode: frequency refinement, decay, level ----
    const double maxWindow = segSeconds / 5.0;
    for (size_t i = 0; i < cands.size(); ++i) {
        MeasuredMode mode;
        mode.frequencyHz = cands[i].f;
        mode.peakSnrDb = cands[i].snrDb;
        std::vector<std::string> notes;

        double nearest = std::numeric_limits<double>::max();
        for (size_t j = 0; j < cands.size(); ++j) {
            if (j != i) nearest = std::min(nearest, std::abs(cands[j].f - cands[i].f));
        }
        double W = std::max({8.0 / cands[i].f, 7.0 / nearest, 0.02});
        bool crowded = false;
        if (W > maxWindow) {
            W = maxWindow;
            crowded = (7.0 / nearest > maxWindow);
        }
        mode.windowSec = W;
        const size_t Wn = static_cast<size_t>(std::lround(W * fs));
        const size_t hop = std::max<size_t>(1, Wn / 4);

        FrameSeries fr = slidingTransform(seg.data(), len, mode.frequencyHz, fs, Wn, hop);
        if (fr.amp.size() >= 5 && opt.fitDamping) {
            std::vector<double> E(fr.amp.size());
            for (size_t j = 0; j < E.size(); ++j) E[j] = fr.amp[j] * fr.amp[j];
            DecayFit fit;
            if (fitEnergyDecay(fr.tc, E, fit)) {
                mode.sigma = fit.sigma;
                mode.zeta = fit.sigma / (2.0 * kPi * mode.frequencyHz);
                mode.t60Sec = fit.sigma > 0.0 ? 6.907755279 / fit.sigma : std::numeric_limits<double>::infinity();
                mode.decayDropDb = fit.dropDb;
                mode.fitRmsLog = fit.rmsLog;
                mode.framesUsed = fit.framesAboveNoise;
                // A decay that is over within a frame or two cannot be told from a step: the fit runs away to a huge rate.
                const bool tooFast = !(fit.sigma * W < 6.0);
                mode.beating = fit.framesAboveNoise >= 3 && fit.rmsLog > 0.35;
                mode.decayWeak = fit.dropDb < 3.0;
                mode.decayValid = fit.framesAboveNoise >= 5 && !mode.beating && !tooFast;
                double maxFrameAmp = 0.0;
                for (double fa : fr.amp) maxFrameAmp = std::max(maxFrameAmp, fa);
                const double extrapolated = std::sqrt(fit.power0) * std::exp(fit.sigma * fr.tc[0]) / hannDecayGain(fit.sigma * W);
                const bool useExtrap = mode.decayValid && std::isfinite(extrapolated) &&
                                       extrapolated <= 10.0 * std::max(maxFrameAmp, fr.amp.front());
                mode.amplitude = useExtrap ? extrapolated : fr.amp.front();
                if (mode.beating) {
                    notes.push_back("energy does not fall as one exponential (close modes or noise): decay unreliable");
                } else if (tooFast) {
                    notes.push_back("decays within a frame or two (T60 under about a tenth of a second): frequency only");
                } else if (fit.framesAboveNoise < 5) {
                    notes.push_back("too few frames above the noise to fit a decay");
                } else if (mode.decayWeak) {
                    char buf[96];
                    std::snprintf(buf, sizeof(buf), "fell by only %.1f dB in the record: decay rate is rough", fit.dropDb);
                    notes.push_back(buf);
                }
                if (crowded) notes.push_back("another peak is closer than the window can separate");

                // Frequency from the phase advance of the frames while the mode is well above the noise.
                std::vector<double> tt, ph;
                double prev = 0.0, unwrapped = 0.0;
                for (size_t j = 0; j < fr.X.size(); ++j) {
                    const double S = fit.power0 * std::exp(-2.0 * fit.sigma * (fr.tc[j] - fr.tc[0]));
                    if (S < 10.0 * fit.noisePower) break;
                    const double a = std::arg(fr.X[j]);
                    if (j == 0) {
                        unwrapped = a;
                    } else {
                        unwrapped += wrapPi(a - prev);
                    }
                    prev = a;
                    tt.push_back(fr.tc[j]);
                    ph.push_back(unwrapped);
                }
                if (tt.size() >= 5 && !mode.beating) {
                    const double mt = std::accumulate(tt.begin(), tt.end(), 0.0) / static_cast<double>(tt.size());
                    const double mp = std::accumulate(ph.begin(), ph.end(), 0.0) / static_cast<double>(ph.size());
                    double sxx = 0.0, sxy = 0.0;
                    for (size_t j = 0; j < tt.size(); ++j) {
                        sxx += (tt[j] - mt) * (tt[j] - mt);
                        sxy += (tt[j] - mt) * (ph[j] - mp);
                    }
                    if (sxx > 0.0) {
                        const double fRef = mode.frequencyHz + sxy / sxx / (2.0 * kPi);
                        if (std::abs(fRef - mode.frequencyHz) < 1.5 * df) mode.frequencyHz = fRef;
                    }
                }
            } else {
                notes.push_back("too few frames for a decay fit");
            }
        } else if (opt.fitDamping) {
            notes.push_back("the recording is too short for a decay fit at this frequency resolution");
        }
        if (mode.amplitude <= 0.0 && !fr.amp.empty()) mode.amplitude = fr.amp.front();

        // Present before the strike? Same transform on the lead-in.
        if (pre > 0) {
            const size_t Wp = std::min(Wn, pre);
            if (static_cast<double>(Wp) / fs >= 4.0 / mode.frequencyHz && Wp >= 64) {
                FrameSeries fp = slidingTransform(x.data(), pre, mode.frequencyHz, fs, Wp, std::max<size_t>(1, Wp / 2));
                if (!fp.amp.empty()) {
                    double s = 0.0;
                    for (double a : fp.amp) s += a * a;
                    const double rmsPre = std::sqrt(s / static_cast<double>(fp.amp.size()));
                    if (mode.amplitude > 0.0 && rmsPre > 0.25 * mode.amplitude) {
                        mode.stationary = true;
                        notes.push_back("already present before the strike (hum or room noise), not the object");
                    }
                }
            }
        }
        mode.note = joinNotes(notes);
        out.modes.push_back(mode);
    }

    double strongest = 0.0;
    for (const auto& m : out.modes) {
        if (!m.stationary) strongest = std::max(strongest, m.amplitude);
    }
    if (strongest <= 0.0) {
        for (const auto& m : out.modes) strongest = std::max(strongest, m.amplitude);
    }
    for (auto& m : out.modes) {
        m.levelDb = strongest > 0.0 && m.amplitude > 0.0 ? 20.0 * std::log10(m.amplitude / strongest) : -200.0;
    }

    if (out.modes.empty()) {
        out.warnings.push_back("no spectral peak stands " + std::to_string(static_cast<int>(opt.peakSnrDb)) +
                               " dB above the noise: hit harder, move the microphone closer, or lower --snr");
    }
    // The longest-lived modes may not have decayed within the record.
    for (const auto& m : out.modes) {
        if (m.decayValid && m.decayWeak && !m.stationary) {
            out.warnings.push_back("at least one mode has not decayed by 3 dB before the record ends (" +
                                   std::to_string(static_cast<int>(m.frequencyHz)) + " Hz): record longer for its damping");
            break;
        }
    }
    return true;
}

} // namespace ff::analysis
