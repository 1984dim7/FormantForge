#pragma once

// The table and the ratchet used by the accuracy tests of the measurement tools (test_modal_analysis.cpp,
// test_measure_pipeline.cpp). Same rules as test_fem_accuracy.cpp:
//   record(name, exact, measured, capPct)   error in percent against an exact answer, enforced up to capPct (the error
//                                           measured when the case was recorded plus a margin). The table prints
//                                           "tighten cap" when the error is above numerical noise (0.01%) but has fallen
//                                           below a third of the cap.
//   atMost / atLeast                        a statistic with a one-sided limit
//   expectTrue                              a property that must hold
// Lower a cap when the code improves; never raise one to make a regression pass.

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace fftest {

struct Row {
    std::string name;
    double exact = 0.0;
    double measured = 0.0;
    double errPct = 0.0;
    double capPct = 0.0;
    bool regression = false;
};

inline std::vector<Row>& rows() {
    static std::vector<Row> r;
    return r;
}

inline void record(const std::string& name, double exact, double measured, double capPct) {
    Row r;
    r.name = name;
    r.exact = exact;
    r.measured = measured;
    r.errPct = (exact != 0.0 && std::isfinite(measured)) ? 100.0 * (measured / exact - 1.0) : (std::isfinite(measured) ? 100.0 * measured : 1.0e9);
    r.capPct = capPct;
    r.regression = !(std::abs(r.errPct) <= capPct);
    rows().push_back(r);
}

inline void atMost(const std::string& name, double value, double limit) {
    Row r;
    r.name = name;
    r.exact = limit;
    r.measured = value;
    r.errPct = 100.0 * (value / limit - 1.0);
    r.regression = !(value <= limit);
    rows().push_back(r);
}

inline void atLeast(const std::string& name, double value, double limit) {
    Row r;
    r.name = name;
    r.exact = limit;
    r.measured = value;
    r.errPct = 100.0 * (value / limit - 1.0);
    r.regression = !(value >= limit);
    rows().push_back(r);
}

inline void expectTrue(const std::string& name, bool holds) {
    Row r;
    r.name = name;
    r.exact = 1.0;
    r.measured = holds ? 1.0 : 0.0;
    r.errPct = holds ? 0.0 : 100.0;
    r.regression = !holds;
    rows().push_back(r);
}

// Prints the table; returns 0 when no case is over its cap, 1 otherwise.
inline int report() {
    int regressions = 0;
    std::printf("\n%-66s %14s %14s %9s %8s\n", "case", "exact", "measured", "err %", "cap %");
    for (const auto& r : rows()) {
        const char* note = r.regression ? "REGRESSION" : (r.capPct > 0.0 && std::abs(r.errPct) >= 0.01 && std::abs(r.errPct) < r.capPct / 3.0 ? "tighten cap" : "ok");
        std::printf("%-66s %14.6g %14.6g %+9.4f %8.4f  %s\n", r.name.c_str(), r.exact, r.measured, r.errPct, r.capPct, note);
        if (r.regression) ++regressions;
    }
    std::printf("\n%zu cases, %d over their cap\n", rows().size(), regressions);
    return regressions == 0 ? 0 : 1;
}

} // namespace fftest
