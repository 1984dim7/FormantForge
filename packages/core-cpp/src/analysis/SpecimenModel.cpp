#include "formant/analysis/SpecimenModel.hpp"

#include "formant/analysis/MiniJson.hpp"
#include "formant/fem/SparseFemSolver.hpp"
#include "formant/geometry/ParametricBuilders.hpp"
#include "formant/schema/ParamRegistry.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace ff::analysis {

namespace {

std::string lowerCase(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool materialIdFromName(const std::string& name, MaterialId& id) {
    struct Entry {
        const char* key;
        MaterialId id;
    };
    static const Entry table[] = {
        {"aluminium", MaterialId::Aluminum6061}, {"aluminum", MaterialId::Aluminum6061},
        {"aluminium-6061", MaterialId::Aluminum6061}, {"aluminum-6061", MaterialId::Aluminum6061},
        {"steel", MaterialId::SpringSteel},      {"spring-steel", MaterialId::SpringSteel},
        {"spruce", MaterialId::SitkaSpruce},     {"sitka-spruce", MaterialId::SitkaSpruce},
        {"bronze", MaterialId::CastBronze},      {"cast-bronze", MaterialId::CastBronze},
        {"rosewood", MaterialId::Rosewood},      {"grenadilla", MaterialId::GrenadillaWood},
        {"glass", MaterialId::OpticalCrystal},   {"crystal", MaterialId::OpticalCrystal},
        {"titanium", MaterialId::TitaniumGrade5}, {"gold", MaterialId::PureGold24K},
        {"obsidian", MaterialId::VolcanicObsidian}, {"diamond", MaterialId::SingleCrystalDiamond},
        {"ice", MaterialId::GlacialIce},         {"custom", MaterialId::CustomMaterial},
        {"cedar", MaterialId::WesternRedCedar},  {"western-red-cedar", MaterialId::WesternRedCedar},
        {"maple", MaterialId::FlamedMaple},      {"flamed-maple", MaterialId::FlamedMaple},
        {"bamboo", MaterialId::MosoBamboo},      {"moso-bamboo", MaterialId::MosoBamboo},
        {"brass", MaterialId::CartridgeBrass},   {"cartridge-brass", MaterialId::CartridgeBrass},
        {"copper", MaterialId::PureCopper},      {"porcelain", MaterialId::FinePorcelain},
        {"ceramic", MaterialId::FinePorcelain},  {"carbon", MaterialId::CarbonFiber},
        {"carbon-fiber", MaterialId::CarbonFiber}, {"cast-iron", MaterialId::CastIron},
        {"acrylic", MaterialId::OpticalAcrylic},
        {"beryllium", MaterialId::PureBeryllium}, {"tungsten", MaterialId::PureTungsten},
        {"wolfram", MaterialId::PureTungsten},   {"metallic-glass", MaterialId::BulkMetallicGlass},
        {"vitreloy", MaterialId::BulkMetallicGlass}, {"paulownia", MaterialId::PaulowniaKiri},
        {"kiri", MaterialId::PaulowniaKiri},     {"lead-crystal", MaterialId::LeadCrystalGlass},
        {"lead", MaterialId::PureLead},          {"sanukite", MaterialId::Sanukite},
        {"meteorite", MaterialId::MuonionalustaIron}, {"silicon", MaterialId::SingleCrystalSilicon},
        {"rawhide", MaterialId::StretchedRawhide}, {"ivory", MaterialId::MammothIvory},
        {"bismuth", MaterialId::BismuthCrystal}, {"auxetic", MaterialId::AuxeticMetamaterial},
        {"aerogel", MaterialId::SilicaAerogel},  {"elastomer", MaterialId::AcousticElastomer},
        {"graphite", MaterialId::PyrolyticGraphite}, {"nitinol", MaterialId::NitinolNiTi},
        {"uranium-glass", MaterialId::UraniumGlass},
    };
    const std::string n = lowerCase(name);
    for (const auto& e : table) {
        if (n == e.key) {
            id = e.id;
            return true;
        }
    }
    return false;
}

struct Solved {
    std::vector<PredictedMode> modes;
    int elements = 0;
    int dofs = 0;
    double ms = 0.0;
    double strikeX = 0.0;
    double strikeZ = 0.0;
};

double trilinear(const AcousticModeData& m, const SpecimenDivisions& d, double L, double W, double T, double x, double y,
                 double z, int comp) {
    auto vid = [&](int ix, int iy, int iz) { return (ix * (d.ny + 1) + iy) * (d.nz + 1) + iz; };
    const double fx = std::clamp((x / L + 0.5) * d.nx, 0.0, d.nx - 1e-9);
    const double fy = std::clamp((y / T + 0.5) * d.ny, 0.0, d.ny - 1e-9);
    const double fz = std::clamp((z / W + 0.5) * d.nz, 0.0, d.nz - 1e-9);
    const int ix = static_cast<int>(fx), iy = static_cast<int>(fy), iz = static_cast<int>(fz);
    const double tx = fx - ix, ty = fy - iy, tz = fz - iz;
    double sum = 0.0;
    for (int cx = 0; cx < 2; ++cx) {
        for (int cy = 0; cy < 2; ++cy) {
            for (int cz = 0; cz < 2; ++cz) {
                const double w = (cx ? tx : 1.0 - tx) * (cy ? ty : 1.0 - ty) * (cz ? tz : 1.0 - tz);
                const Vec3f& u = m.vertexDisp3D[static_cast<size_t>(vid(ix + cx, iy + cy, iz + cz))];
                sum += w * (comp == 0 ? u.x : comp == 1 ? u.y : u.z);
            }
        }
    }
    return sum;
}

double bilinearNormal(const AcousticModeData& m, const SpecimenDivisions& d, double L, double W, double x, double z) {
    auto vid = [&](int ix, int iz) { return ix * (d.nz + 1) + iz; };
    const double fx = std::clamp((x / L + 0.5) * d.nx, 0.0, d.nx - 1e-9);
    const double fz = std::clamp((z / W + 0.5) * d.nz, 0.0, d.nz - 1e-9);
    const int ix = static_cast<int>(fx), iz = static_cast<int>(fz);
    const double tx = fx - ix, tz = fz - iz;
    double sum = 0.0;
    for (int cx = 0; cx < 2; ++cx) {
        for (int cz = 0; cz < 2; ++cz) {
            const double w = (cx ? tx : 1.0 - tx) * (cz ? tz : 1.0 - tz);
            sum += w * m.vertexNormalDisp[static_cast<size_t>(vid(ix + cx, iz + cz))];
        }
    }
    return sum;
}

int signChanges(const std::vector<double>& v) {
    double peak = 0.0;
    for (double a : v) peak = std::max(peak, std::abs(a));
    if (peak <= 0.0) return 0;
    int changes = 0;
    int last = 0;
    for (double a : v) {
        if (std::abs(a) < 0.05 * peak) continue;
        const int s = a > 0.0 ? 1 : -1;
        if (last != 0 && s != last) ++changes;
        last = s;
    }
    return changes;
}

// What kind of motion a bar mode is, from its shape: the displacement averaged over each cross-section along the bar
// (x, y, z components) and the twist about the bar's axis.
void classifyBarMode(const AcousticModeData& m, const SpecimenDivisions& d, double W, double T, std::string& kind, int& order) {
    auto vid = [&](int ix, int iy, int iz) { return (ix * (d.ny + 1) + iy) * (d.nz + 1) + iz; };
    std::vector<double> mx(static_cast<size_t>(d.nx + 1)), my(mx.size()), mz(mx.size()), th(mx.size());
    for (int ix = 0; ix <= d.nx; ++ix) {
        double sx = 0.0, sy = 0.0, sz = 0.0, num = 0.0, den = 0.0;
        const int count = (d.ny + 1) * (d.nz + 1);
        for (int iy = 0; iy <= d.ny; ++iy) {
            for (int iz = 0; iz <= d.nz; ++iz) {
                const Vec3f& u = m.vertexDisp3D[static_cast<size_t>(vid(ix, iy, iz))];
                const double y = (static_cast<double>(iy) / d.ny - 0.5) * T;
                const double z = (static_cast<double>(iz) / d.nz - 0.5) * W;
                sx += u.x;
                sy += u.y;
                sz += u.z;
                num += u.y * z - u.z * y;
                den += y * y + z * z;
            }
        }
        const size_t k = static_cast<size_t>(ix);
        mx[k] = sx / count;
        my[k] = sy / count;
        mz[k] = sz / count;
        th[k] = den > 0.0 ? num / den : 0.0;
    }
    const double r2 = (W * W + T * T) / 12.0;
    double nx2 = 0.0, ny2 = 0.0, nz2 = 0.0, nt2 = 0.0;
    for (size_t k = 0; k < mx.size(); ++k) {
        nx2 += mx[k] * mx[k];
        ny2 += my[k] * my[k];
        nz2 += mz[k] * mz[k];
        nt2 += th[k] * th[k] * r2;
    }
    const double total = nx2 + ny2 + nz2 + nt2;
    if (total <= 0.0) {
        kind = "mixed";
        order = 0;
        return;
    }
    const double best = std::max({nx2, ny2, nz2, nt2});
    if (best < 0.6 * total) {
        kind = "mixed";
        order = 0;
    } else if (best == ny2) {
        kind = "bend-thickness";
        order = std::max(1, signChanges(my) - 1);
    } else if (best == nz2) {
        kind = "bend-width";
        order = std::max(1, signChanges(mz) - 1);
    } else if (best == nt2) {
        kind = "torsion";
        order = std::max(1, signChanges(th));
    } else {
        kind = "axial";
        order = std::max(1, signChanges(mx));
    }
}

Solved solveOnce(const SpecimenSpec& s, double L, double W, double T, double density, double youngsScale,
                 const SpecimenDivisions& div, const PredictOptions& opt, bool classify) {
    const bool bar = (s.shape == "bar");
    MeshData mesh = bar ? buildSpecimenBar(L, W, T, div.nx, div.ny, div.nz) : buildSpecimenPlate(L, W, T, div.nx, div.nz);

    InstrumentSpec is;
    is.lengthM = L;
    is.widthM = W;
    is.thicknessM = T;
    is.ribCount = 0;
    is.ribs.clear();
    is.cavity.enabled = false;
    is.stringNetwork.enabled = false;
    is.statisticalTailModes = 0;
    is.minFreqHz = 1.0;
    is.maxFreqHz = 1.3 * opt.maxFreqHz;
    is.maxFemModes = std::clamp(opt.maxModes + 8, 8, 120);
    is.usePhysicalDamping = opt.physicalDamping;
    is.material = s.material;
    is.material.densityKgM3 = density;
    is.material.youngsModulusPa = s.material.youngsModulusPa * youngsScale;

    const ModalSnapshot snap = SparseFemSolver::solve(mesh, is);

    Solved out;
    out.elements = bar ? static_cast<int>(mesh.hexes.size()) : static_cast<int>(mesh.shellTriangles.size());
    out.dofs = snap.dofCount;
    out.ms = snap.solveTimeMs;
    out.strikeX = (s.strikeU - 0.5) * L;
    out.strikeZ = (s.strikeV - 0.5) * W;
    const double sensorX = (s.sensorU - 0.5) * L;
    const double sensorZ = (s.sensorV - 0.5) * W;

    double best = 0.0;
    std::vector<double> response;
    for (const auto& m : snap.modes) {
        if (m.isCavityMode || m.isStatisticalTail) continue;
        if (m.frequencyHz > opt.maxFreqHz) continue;
        if (static_cast<int>(out.modes.size()) >= opt.maxModes) break;
        PredictedMode pm;
        pm.frequencyHz = m.frequencyHz;
        pm.sigma = m.dampingRate;
        double e;
        if (bar) {
            // The bar is struck on its top face, along the thickness direction.
            e = std::abs(trilinear(m, div, L, W, T, out.strikeX, 0.5 * T, out.strikeZ, 1)) * m.eigenvectorScale;
            if (s.hasSensor) {
                e *= std::abs(trilinear(m, div, L, W, T, sensorX, 0.5 * T, sensorZ, 1)) * m.eigenvectorScale;
            }
            if (classify) classifyBarMode(m, div, W, T, pm.kind, pm.order);
        } else {
            e = std::abs(bilinearNormal(m, div, L, W, out.strikeX, out.strikeZ)) * m.eigenvectorScale;
            if (s.hasSensor) {
                e *= std::abs(bilinearNormal(m, div, L, W, sensorX, sensorZ)) * m.eigenvectorScale;
            }
            pm.kind = "plate";
        }
        response.push_back(e);
        best = std::max(best, e);
        pm.response = e;
        out.modes.push_back(pm);
    }
    for (size_t i = 0; i < out.modes.size(); ++i) {
        out.modes[i].excitationDb = best > 0.0 ? 20.0 * std::log10(std::max(response[i], 1e-12 * best) / best) : -200.0;
        out.modes[i].excited = out.modes[i].excitationDb >= kExcitationThresholdDb;
    }
    return out;
}

} // namespace

double specimenDensity(const SpecimenSpec& spec) {
    const double volume = spec.lengthM * spec.widthM * spec.thicknessM;
    if (spec.massKg > 0.0 && volume > 0.0) return spec.massKg / volume;
    return spec.material.densityKgM3;
}

bool parseSpecimenJson(const std::string& text, SpecimenSpec& out, std::string& error) {
    JsonValue root;
    if (!parseJson(text, root, error)) return false;
    if (!root.isObject()) {
        error = "the specimen file must be a JSON object { ... }";
        return false;
    }
    out = SpecimenSpec{};
    out.name = root.stringOr("name", "specimen");
    out.notes = root.stringOr("notes", "");
    out.shape = lowerCase(root.stringOr("shape", "bar"));
    if (out.shape != "bar" && out.shape != "plate") {
        error = "\"shape\" must be \"bar\" or \"plate\" (got \"" + out.shape + "\")";
        return false;
    }
    auto need = [&](const char* key, double scale, double& dest) {
        const JsonValue* v = root.find(key);
        if (!v || !v->isNumber() || !(v->number > 0.0)) {
            error = std::string("\"") + key + "\" is missing or not a positive number";
            return false;
        }
        dest = v->number * scale;
        return true;
    };
    if (!need("length_mm", 1e-3, out.lengthM) || !need("width_mm", 1e-3, out.widthM) || !need("thickness_mm", 1e-3, out.thicknessM)) {
        return false;
    }
    if (const JsonValue* m = root.find("mass_g")) {
        if (m->isNumber() && m->number > 0.0) out.massKg = m->number * 1e-3;
        else if (m->type != JsonValue::Type::Null) {
            error = "\"mass_g\" must be a positive number (or leave it out)";
            return false;
        }
    }

    // material: a preset name, or an object { "preset": ..., overrides }
    MaterialParams mat = getMaterialPreset(MaterialId::Aluminum6061);
    bool haveMaterial = false;
    const JsonValue* mv = root.find("material");
    const JsonValue* overrides = nullptr;
    if (mv && mv->isString()) {
        MaterialId id;
        if (!materialIdFromName(mv->string, id)) {
            error = "unknown material \"" + mv->string + "\" (try aluminium, steel, spruce, bronze, rosewood, grenadilla, glass, titanium, custom)";
            return false;
        }
        mat = getMaterialPreset(id);
        haveMaterial = true;
    } else if (mv && mv->isObject()) {
        overrides = mv;
        const std::string preset = mv->stringOr("preset", "custom");
        MaterialId id;
        if (!materialIdFromName(preset, id)) {
            error = "unknown material preset \"" + preset + "\"";
            return false;
        }
        mat = getMaterialPreset(id);
        haveMaterial = true;
    }
    if (!haveMaterial) {
        error = "\"material\" is missing: give a preset name such as \"aluminium\" or an object with youngs_modulus_GPa, density_kg_m3, poisson_ratio";
        return false;
    }
    // The custom preset carries no numbers of its own (it is the engine's default, a spruce-like wood): a file that says
    // "custom" has to say what the material is, or the comparison would silently use a wood.
    {
        MaterialId chosen = MaterialId::CustomMaterial;
        const std::string presetName = mv->isString() ? mv->string : (mv->isObject() ? mv->stringOr("preset", "custom") : "");
        if (materialIdFromName(presetName, chosen) && chosen == MaterialId::CustomMaterial) {
            const JsonValue* e = overrides ? overrides->find("youngs_modulus_GPa") : nullptr;
            const JsonValue* d = overrides ? overrides->find("density_kg_m3") : nullptr;
            if (!e || (!d && !(out.massKg > 0.0))) {
                error = "material \"custom\" needs youngs_modulus_GPa, and density_kg_m3 unless mass_g is given";
                return false;
            }
        }
    }
    if (overrides) {
        if (const JsonValue* v = overrides->find("youngs_modulus_GPa")) {
            if (!v->isNumber() || !(v->number > 0.0)) {
                error = "\"youngs_modulus_GPa\" must be a positive number";
                return false;
            }
            mat.youngsModulusPa = v->number * 1e9;
        }
        if (const JsonValue* v = overrides->find("density_kg_m3")) {
            if (!v->isNumber() || !(v->number > 0.0)) {
                error = "\"density_kg_m3\" must be a positive number";
                return false;
            }
            mat.densityKgM3 = v->number;
        }
        mat.poissonRatio = overrides->numberOr("poisson_ratio", mat.poissonRatio);
        mat.transverseRatio = overrides->numberOr("transverse_ratio", mat.transverseRatio);
        mat.grainAngleDeg = overrides->numberOr("grain_angle_deg", mat.grainAngleDeg);
        mat.rayleighAlpha = overrides->numberOr("rayleigh_alpha", mat.rayleighAlpha);
        mat.rayleighBeta = overrides->numberOr("rayleigh_beta", mat.rayleighBeta);
        mat.thermalExpansionPerK = overrides->numberOr("thermal_expansion_per_K", mat.thermalExpansionPerK);
        mat.thermalConductivityWmK = overrides->numberOr("thermal_conductivity_W_mK", mat.thermalConductivityWmK);
        mat.specificHeatJKgK = overrides->numberOr("specific_heat_J_kgK", mat.specificHeatJKgK);
        mat.intrinsicLossFactor = overrides->numberOr("intrinsic_loss_factor", mat.intrinsicLossFactor);
    }
    if (!(mat.poissonRatio > -0.95 && mat.poissonRatio < 0.5)) {
        error = "\"poisson_ratio\" must be between -0.95 and 0.5";
        return false;
    }
    if (!(mat.transverseRatio > 0.0 && mat.transverseRatio <= 1.0)) {
        error = "\"transverse_ratio\" (E across the grain / E along it) must be in (0, 1]";
        return false;
    }
    out.material = mat;

    if (const JsonValue* st = root.find("strike")) {
        out.strikeU = std::clamp(st->numberOr("along_length", out.strikeU), 0.0, 1.0);
        out.strikeV = std::clamp(st->numberOr("across_width", out.strikeV), 0.0, 1.0);
    }
    if (const JsonValue* sn = root.find("sensor")) {
        out.hasSensor = true;
        out.sensorU = std::clamp(sn->numberOr("along_length", out.sensorU), 0.0, 1.0);
        out.sensorV = std::clamp(sn->numberOr("across_width", out.sensorV), 0.0, 1.0);
    }
    if (const JsonValue* u = root.find("uncertainty")) {
        out.uLengthM = u->numberOr("length_mm", out.uLengthM * 1e3) * 1e-3;
        out.uWidthM = u->numberOr("width_mm", out.uWidthM * 1e3) * 1e-3;
        out.uThicknessM = u->numberOr("thickness_mm", out.uThicknessM * 1e3) * 1e-3;
        out.uMassKg = u->numberOr("mass_g", out.uMassKg * 1e3) * 1e-3;
        out.uDensityRel = u->numberOr("density_percent", out.uDensityRel * 100.0) * 0.01;
    }
    return true;
}

bool predictSpecimen(const SpecimenSpec& spec, const PredictOptions& opt, SpecimenPrediction& out, std::string& error) {
    out = SpecimenPrediction{};
    if (!(spec.lengthM > 0.0 && spec.widthM > 0.0 && spec.thicknessM > 0.0)) {
        error = "the dimensions must be positive";
        return false;
    }
    const bool bar = (spec.shape == "bar");
    const double L = spec.lengthM, W = spec.widthM, T = spec.thicknessM;
    const double rho = specimenDensity(spec);
    out.densityKgM3 = rho;
    out.modelMassKg = rho * L * W * T;
    if (bar && W > 2.0 * L) out.notes.push_back("the bar is wider than twice its length: it behaves like a plate, use shape \"plate\"");
    if (!bar && T > 0.1 * std::min(L, W)) out.notes.push_back("the plate is thicker than a tenth of its width: the thin-plate shell element loses accuracy");
    if (bar && T > 0.25 * L) out.notes.push_back("the bar is thick compared with its length: the higher bending modes depend strongly on shear");
    if (bar && spec.massKg > 0.0) {
        const double fromPreset = spec.material.densityKgM3;
        out.notes.push_back("density from the measured mass: " + std::to_string(static_cast<int>(std::lround(rho))) +
                            " kg/m3 (the material says " + std::to_string(static_cast<int>(std::lround(fromPreset))) + ")");
    }

    const int refine = std::clamp(opt.refine, 1, 3);
    const SpecimenDivisions divFine = bar ? suggestSpecimenBarDivisions(L, W, T, refine) : suggestSpecimenPlateDivisions(L, W, T, refine);
    const SpecimenDivisions divBase = bar ? suggestSpecimenBarDivisions(L, W, T, 1) : suggestSpecimenPlateDivisions(L, W, T, 1);

    Solved fine = solveOnce(spec, L, W, T, rho, opt.youngsScale, divFine, opt, true);
    if (fine.modes.empty()) {
        error = "the FEM solve returned no modes";
        return false;
    }
    out.elements = fine.elements;
    out.dofs = fine.dofs;
    out.solveMs = fine.ms;
    out.strikeX = fine.strikeX;
    out.strikeZ = fine.strikeZ;
    out.modes = fine.modes;

    const bool needBase = (opt.checkConvergence && refine != 1) || opt.sensitivity;
    Solved base;
    if (needBase) base = (refine == 1) ? fine : solveOnce(spec, L, W, T, rho, opt.youngsScale, divBase, opt, false);

    if (opt.checkConvergence && refine != 1) {
        const size_t n = std::min(base.modes.size(), out.modes.size());
        for (size_t i = 0; i < n; ++i) {
            out.modes[i].discretizationPct = 100.0 * (base.modes[i].frequencyHz / out.modes[i].frequencyHz - 1.0);
        }
        if (base.modes.size() != out.modes.size()) out.notes.push_back("the default and refined meshes found different numbers of modes below the upper frequency limit");
    }

    if (opt.sensitivity) {
        const double step = 1.01;
        const double lnStep = std::log(step);
        const bool massKnown = bar ? (spec.massKg > 0.0) : (spec.massKg > 0.0);
        auto exponents = [&](double l, double w, double t, double d) {
            const Solved p = solveOnce(spec, l, w, t, d, opt.youngsScale, divBase, opt, false);
            std::vector<double> s(base.modes.size(), 0.0);
            for (size_t i = 0; i < s.size() && i < p.modes.size(); ++i) s[i] = std::log(p.modes[i].frequencyHz / base.modes[i].frequencyHz) / lnStep;
            return s;
        };
        // With a measured mass the density follows the dimensions, as it does for the real object.
        auto densityFor = [&](double l, double w, double t) { return massKnown ? spec.massKg / (l * w * t) : rho; };
        const std::vector<double> sL = exponents(L * step, W, T, densityFor(L * step, W, T));
        const std::vector<double> sW = exponents(L, W * step, T, densityFor(L, W * step, T));
        const std::vector<double> sT = exponents(L, W, T * step, densityFor(L, W, T * step));
        const std::vector<double> sR = exponents(L, W, T, rho * step);
        const double uL = spec.uLengthM / L, uW = spec.uWidthM / W, uT = spec.uThicknessM / T;
        const double uR = massKnown ? spec.uMassKg / spec.massKg : spec.uDensityRel;
        const size_t n = std::min(out.modes.size(), base.modes.size());
        for (size_t i = 0; i < n; ++i) {
            const double v = std::pow(sL[i] * uL, 2) + std::pow(sW[i] * uW, 2) + std::pow(sT[i] * uT, 2) + std::pow(sR[i] * uR, 2);
            out.modes[i].inputUncertaintyPct = 100.0 * std::sqrt(v);
        }
        if (!base.modes.empty()) {
            // Report the exponents at fixed density (mass changes too when a dimension does), the textbook form.
            const std::vector<double> fl = exponents(L * step, W, T, rho);
            const std::vector<double> fw = exponents(L, W * step, T, rho);
            const std::vector<double> ft = exponents(L, W, T * step, rho);
            out.exponents = {{"length", fl[0]}, {"width", fw[0]}, {"thickness", ft[0]}, {"density", sR[0]}, {"youngs modulus", 0.5}};
        }
    }
    return true;
}

std::vector<SyntheticMode> idealTapModes(const SpecimenPrediction& prediction, double sampleRate) {
    std::vector<SyntheticMode> modes;
    double top = 0.0;
    for (const auto& m : prediction.modes) {
        if (m.frequencyHz > 0.45 * sampleRate) continue;
        const double amp = std::pow(10.0, std::max(m.excitationDb, -80.0) / 20.0) / (1.0 + std::pow(m.frequencyHz / 4000.0, 2.0));
        top = std::max(top, amp);
        modes.push_back({m.frequencyHz, m.sigma, amp, 0.7 * static_cast<double>(modes.size())});
    }
    for (auto& m : modes) m.amplitude *= 0.3 / std::max(top, 1e-12);
    return modes;
}

} // namespace ff::analysis
