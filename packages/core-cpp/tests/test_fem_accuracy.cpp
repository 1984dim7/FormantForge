// FEM accuracy benchmark (ratchet).
//
// Solves problems whose answer is known in closed form and compares the FEM core against them.
// test_physics_fem.cpp checks scaling laws with loose tolerances; this file measures ABSOLUTE accuracy.
//
// Each case carries two numbers:
//   capPct    enforced ceiling for |error| in percent. It is the error measured when the case was recorded
//             plus a margin, so the case only fails when accuracy gets worse (a regression).
//   targetPct where the engine should end up. A case above its target prints "known gap".
// When an element or mesh change lowers an error, lower capPct in the same change. The table prints
// "tighten cap" when the error has dropped below half of the cap.
// Caps were tightened on 2026-11-30 when the plate element was replaced (discrete-Kirchhoff bending with Timoshenko
// edge shear) and again when solids moved from P1 tetrahedra to bricks with incompatible modes. The cases that say
// "P1 tets only" keep the old element visible: they are what a mesh without bricks still gets.
//
// Reference solutions (isotropic aluminium-like material, SI units):
//   clamped square thin plate    f = lambda^2 / (2 pi a^2) * sqrt(D / (rho h)),  lambda^2 = 35.99 and 73.41
//                                (Leissa, "Vibration of Plates", clamped square plate)
//   beams, Euler-Bernoulli       f_n = (beta_n L)^2 / (2 pi L^2) * sqrt(E I / (rho A))
//   longitudinal bar mode        f = sqrt(E / rho) / (2 L)
//   thick cantilever strip       1-D Timoshenko beam finite elements, 300 elements (converged below 0.01%)
//   thin ring, in-plane bending  f_n = n (n^2 - 1) / (sqrt(n^2 + 1) 2 pi R^2) * t * sqrt(E / (12 rho))
//   constant-curvature states    closed-form bending energy of a plate element
//   plate with a rib glued under it  T-beam: EI = E (I_f + I_r + A_f A_r / (A_f + A_r) d^2), d = (t + h) / 2,
//                                with the flange area scaled by E_plate / E_rib (transformed section)
//   transversely isotropic solid  compliance matrix from E_L, E_T, nu, G_LT = sqrt(E_L E_T) / (2 (1 + nu)),
//                                G_TR = E_T / (2 (1 + nu)); the stiffness matrix must be its exact inverse
//
// Run: ctest --test-dir build/core-release -R fem_accuracy -V

#include "formant/fem/AcousticRadiation.hpp"
#include "formant/fem/HexElement.hpp"
#include "formant/fem/PhysicalDamping.hpp"
#include "formant/fem/ShellElement.hpp"
#include "formant/fem/SparseFemSolver.hpp"
#include "formant/fem/TetElement.hpp"
#include "formant/geometry/MeshTypes.hpp"
#include "formant/geometry/ParametricBuilders.hpp"
#include "formant/schema/InstrumentSpec.hpp"
#include "formant/schema/ParamRegistry.hpp"

#include <Eigen/Dense>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

using namespace ff;

namespace {

constexpr double kE = 70.0e9;    // Pa
constexpr double kNu = 0.30;
constexpr double kRho = 2700.0;  // kg/m^3

struct Row {
    std::string name;
    double exact = 0.0;
    double fem = 0.0;
    double errPct = 0.0;
    double capPct = 0.0;
    double targetPct = 0.0;
    bool regression = false;
};

std::vector<Row> g_rows;

void record(const std::string& name, double exact, double fem, double capPct, double targetPct) {
    Row r;
    r.name = name;
    r.exact = exact;
    r.fem = fem;
    r.errPct = (exact != 0.0 && std::isfinite(fem)) ? 100.0 * (fem / exact - 1.0) : 1.0e9;
    r.capPct = capPct;
    r.targetPct = targetPct;
    r.regression = !(std::abs(r.errPct) <= capPct);
    g_rows.push_back(r);
}

MaterialParams isotropicMaterial() {
    MaterialParams m;
    m.id = MaterialId::CustomMaterial;
    m.name = "isotropic benchmark material";
    m.youngsModulusPa = kE;
    m.poissonRatio = kNu;
    m.densityKgM3 = kRho;
    m.transverseRatio = 1.0;  // E_T = E_L -> isotropic
    m.grainAngleDeg = 0.0;
    m.rayleighAlpha = 0.0;
    m.rayleighBeta = 0.0;
    return m;
}

// Spruce-like orthotropic material (strong anisotropy, grain along x unless grainAngleDeg is set).
MaterialParams orthotropicMaterial() {
    MaterialParams m = isotropicMaterial();
    m.name = "orthotropic benchmark material";
    m.youngsModulusPa = 13.5e9;
    m.poissonRatio = 0.37;
    m.densityKgM3 = 430.0;
    m.transverseRatio = 0.078;
    return m;
}

InstrumentSpec baseSpec() {
    InstrumentSpec s;
    s.ribCount = 0;
    s.ribs.clear();
    s.cavity.enabled = false;
    s.stringNetwork.enabled = false;
    s.statisticalTailModes = 0;
    s.minFreqHz = 1.0;
    s.maxFreqHz = 30000.0;
    s.maxFemModes = 12;
    s.material = isotropicMaterial();
    return s;
}

// Frequencies of the FEM modes above minHz, ascending, at most maxN of them.
std::vector<double> lowestFreqs(const ModalSnapshot& snap, double minHz, size_t maxN) {
    std::vector<double> f;
    for (const auto& m : snap.modes) {
        if (m.isCavityMode || m.isStatisticalTail) continue;
        if (m.frequencyHz > minHz) f.push_back(m.frequencyHz);
    }
    std::sort(f.begin(), f.end());
    if (f.size() > maxN) f.resize(maxN);
    return f;
}

double firstFreq(const MeshData& mesh, const InstrumentSpec& spec) {
    const auto f = lowestFreqs(SparseFemSolver::solve(mesh, spec), 1.0, 1);
    return f.empty() ? std::nan("") : f[0];
}

// ---------------------------------------------------------------- reference formulas

// Clamped square plate: f = lambda2 * sqrt(D / (rho h)) / (2 pi a^2)
double clampedSquarePlateHz(double lambda2, double side, double thickness) {
    const double D = kE * thickness * thickness * thickness / (12.0 * (1.0 - kNu * kNu));
    return lambda2 * std::sqrt(D / (kRho * thickness)) / (2.0 * kPi * side * side);
}

// Euler-Bernoulli: f = (betaL)^2 / (2 pi L^2) * thickness * sqrt(E / (12 rho))
double beamHz(double betaL, double length, double thickness) {
    return betaL * betaL * thickness * std::sqrt(kE / (12.0 * kRho)) / (2.0 * kPi * length * length);
}

constexpr double kCantileverBeta1 = 1.8751041;
constexpr double kFreeFreeBeta1 = 4.7300407;

// Cantilever Timoshenko beam (shear coefficient 5/6): 2-node elements with linear w and rotation, one-point shear
// integration, consistent mass with rotary inertia. Shear strain gamma = w' + theta, same sign convention as the shells.
std::vector<double> timoshenkoCantileverHz(double E, double G, double rho, double width, double thickness,
                                           double length, int elements, int nModes) {
    const double A = width * thickness;
    const double I = width * thickness * thickness * thickness / 12.0;
    const double EI = E * I, kGA = 5.0 / 6.0 * G * A, rA = rho * A, rI = rho * I;
    const int nd = 2 * (elements + 1);
    Eigen::MatrixXd K = Eigen::MatrixXd::Zero(nd, nd), M = Eigen::MatrixXd::Zero(nd, nd);
    const double h = length / elements;
    for (int e = 0; e < elements; ++e) {
        Eigen::Matrix4d Ke = Eigen::Matrix4d::Zero(), Me = Eigen::Matrix4d::Zero();
        Ke(1, 1) += EI / h;
        Ke(1, 3) -= EI / h;
        Ke(3, 1) -= EI / h;
        Ke(3, 3) += EI / h;
        const Eigen::RowVector4d g(-1.0 / h, 0.5, 1.0 / h, 0.5);
        Ke += kGA * h * (g.transpose() * g);
        Me(0, 0) = Me(2, 2) = 2.0 * rA * h / 6.0;
        Me(0, 2) = Me(2, 0) = rA * h / 6.0;
        Me(1, 1) = Me(3, 3) = 2.0 * rI * h / 6.0;
        Me(1, 3) = Me(3, 1) = rI * h / 6.0;
        const int idx[4] = {2 * e, 2 * e + 1, 2 * e + 2, 2 * e + 3};
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                K(idx[i], idx[j]) += Ke(i, j);
                M(idx[i], idx[j]) += Me(i, j);
            }
        }
    }
    const int nf = nd - 2;  // clamped at node 0
    const Eigen::MatrixXd Kf = K.bottomRightCorner(nf, nf);
    const Eigen::MatrixXd Mf = M.bottomRightCorner(nf, nf);
    Eigen::GeneralizedSelfAdjointEigenSolver<Eigen::MatrixXd> es(Kf, Mf);
    std::vector<double> f;
    for (int i = 0; i < nModes; ++i) f.push_back(std::sqrt(std::max(es.eigenvalues()(i), 0.0)) / (2.0 * kPi));
    return f;
}

// ---------------------------------------------------------------- engine-default builders

InstrumentSpec plateSpec(double side, double thickness, int meshDensity) {
    InstrumentSpec s = baseSpec();
    s.bodyType = BodyGeneratorType::RectangularPlate;
    s.boundary = BoundaryCondition::ClampedRim;
    s.lengthM = side;
    s.widthM = side;
    s.thicknessM = thickness;
    s.archHeightM = 0.0;
    s.edgeTaperRatio = 1.0;
    s.meshDensity = meshDensity;
    return s;
}

InstrumentSpec barSpec(double length, double thickness, int meshDensity) {
    InstrumentSpec s = baseSpec();
    s.bodyType = BodyGeneratorType::ArchMarimbaBar;
    s.boundary = BoundaryCondition::FreeFree;
    s.lengthM = length;
    s.widthM = 0.03;
    s.thicknessM = thickness;
    s.undercutDepth = 0.0;  // uniform bar
    s.meshDensity = meshDensity;
    return s;
}

// ---------------------------------------------------------------- hand-built meshes (explicit refinement)

// Structured triangle plate in the X-Z plane, same split as buildGrandOrPlateShell. cantilever: clamp only the
// ix == 0 edge, otherwise clamp all four edges. The mesh can be rotated about the Y axis, and a centre rib
// (ribWidth x ribHeight) can run along the x direction.
MeshData buildPlateGrid(int nx, int nz, double lx, double lz, double t, bool cantilever, double rotDeg = 0.0,
                        double ribWidth = 0.0, double ribHeight = 0.0, double ribPlateThickness = 0.0,
                        double ribFlangeWidth = 0.0) {
    MeshData mesh;
    mesh.topology = MeshTopologyKind::ThinShellAndRibs;
    auto vid = [&](int ix, int iz) { return ix * (nz + 1) + iz; };
    mesh.vertices.resize(static_cast<size_t>((nx + 1) * (nz + 1)));
    mesh.uvCoords.resize(mesh.vertices.size());
    mesh.pinnedVertices.assign(mesh.vertices.size(), 0);
    const double cr = std::cos(rotDeg * kPi / 180.0), sr = std::sin(rotDeg * kPi / 180.0);
    for (int ix = 0; ix <= nx; ++ix) {
        for (int iz = 0; iz <= nz; ++iz) {
            const double u = static_cast<double>(ix) / nx;
            const double v = static_cast<double>(iz) / nz;
            const double x = (u - 0.5) * lx, z = (v - 0.5) * lz;
            mesh.vertices[static_cast<size_t>(vid(ix, iz))] = {x * cr - z * sr, 0.0, x * sr + z * cr};
            mesh.uvCoords[static_cast<size_t>(vid(ix, iz))] = {static_cast<float>(u), static_cast<float>(v)};
            const bool pin = cantilever ? (ix == 0) : (ix == 0 || ix == nx || iz == 0 || iz == nz);
            mesh.pinnedVertices[static_cast<size_t>(vid(ix, iz))] = pin ? 1 : 0;
        }
    }
    auto addTri = [&](int a, int b, int c) {
        mesh.shellTriangles.push_back({{a, b, c}, t});
        Vec3 n = (mesh.vertices[static_cast<size_t>(b)] - mesh.vertices[static_cast<size_t>(a)])
                     .cross(mesh.vertices[static_cast<size_t>(c)] - mesh.vertices[static_cast<size_t>(a)]);
        const double area = 0.5 * n.norm();
        if (n.y < 0.0) {
            std::swap(b, c);
            n = n * -1.0;
        }
        SurfaceTriangle st;
        st.v[0] = a;
        st.v[1] = b;
        st.v[2] = c;
        st.normal = n * (0.5 / area);
        st.area = area;
        mesh.surfaceTriangles.push_back(st);
    };
    for (int ix = 0; ix < nx; ++ix) {
        for (int iz = 0; iz < nz; ++iz) {
            const int a = vid(ix, iz), b = vid(ix + 1, iz), c = vid(ix + 1, iz + 1), d = vid(ix, iz + 1);
            addTri(a, c, b);
            addTri(a, d, c);
        }
    }
    if (ribHeight > 0.0) {
        for (int ix = 0; ix < nx; ++ix) {
            RibSegment rs;
            rs.v0 = vid(ix, nz / 2);
            rs.v1 = vid(ix + 1, nz / 2);
            rs.width = ribWidth;
            rs.height = ribHeight;
            rs.stiffnessScale = 1.0;
            rs.plateThickness = ribPlateThickness;
            rs.flangeWidth = ribFlangeWidth;
            mesh.ribSegments.push_back(rs);
        }
    }
    mesh.recomputeNormalsAndBounds();
    return mesh;
}

// Copies of the hex -> 6 tets split and boundary extraction used by buildArchMarimbaBar.
void addHexAs6Tets(MeshData& mesh, const std::array<int, 8>& c) {
    HexElementData hex;
    for (int i = 0; i < 8; ++i) hex.v[i] = c[static_cast<size_t>(i)];
    mesh.hexes.push_back(hex);
    static constexpr int kTets[6][4] = {{0, 1, 3, 7}, {0, 1, 7, 5}, {0, 4, 5, 7},
                                        {0, 4, 7, 6}, {0, 2, 6, 7}, {0, 2, 3, 7}};
    for (int t = 0; t < 6; ++t) {
        int a = c[kTets[t][0]], b = c[kTets[t][1]], d = c[kTets[t][2]], e = c[kTets[t][3]];
        const Vec3 ab = mesh.vertices[static_cast<size_t>(b)] - mesh.vertices[static_cast<size_t>(a)];
        const Vec3 ad = mesh.vertices[static_cast<size_t>(d)] - mesh.vertices[static_cast<size_t>(a)];
        const Vec3 ae = mesh.vertices[static_cast<size_t>(e)] - mesh.vertices[static_cast<size_t>(a)];
        const double vol6 = ab.cross(ad).dot(ae);
        if (std::abs(vol6) < 1e-16) continue;
        if (vol6 < 0.0) std::swap(b, d);
        mesh.tets.push_back({{a, b, d, e}});
    }
}

void extractBoundaryFaces(MeshData& mesh) {
    struct Key {
        int v[3];
        bool operator<(const Key& o) const {
            if (v[0] != o.v[0]) return v[0] < o.v[0];
            if (v[1] != o.v[1]) return v[1] < o.v[1];
            return v[2] < o.v[2];
        }
    };
    struct Ent {
        int v[3];
        int opp;
        int count = 0;
    };
    std::map<Key, Ent> faces;
    static constexpr int kF[4][4] = {{0, 2, 1, 3}, {0, 1, 3, 2}, {1, 2, 3, 0}, {0, 3, 2, 1}};
    for (const auto& tet : mesh.tets) {
        for (int f = 0; f < 4; ++f) {
            const int a = tet.v[kF[f][0]], b = tet.v[kF[f][1]], c = tet.v[kF[f][2]], opp = tet.v[kF[f][3]];
            int s[3] = {a, b, c};
            std::sort(s, s + 3);
            Ent& e = faces[Key{{s[0], s[1], s[2]}}];
            if (e.count == 0) {
                e.v[0] = a;
                e.v[1] = b;
                e.v[2] = c;
                e.opp = opp;
            }
            e.count++;
        }
    }
    mesh.surfaceTriangles.clear();
    for (const auto& kv : faces) {
        if (kv.second.count != 1) continue;
        int a = kv.second.v[0], b = kv.second.v[1], c = kv.second.v[2];
        const int opp = kv.second.opp;
        Vec3 n = (mesh.vertices[static_cast<size_t>(b)] - mesh.vertices[static_cast<size_t>(a)])
                     .cross(mesh.vertices[static_cast<size_t>(c)] - mesh.vertices[static_cast<size_t>(a)]);
        if (n.dot(mesh.vertices[static_cast<size_t>(opp)] - mesh.vertices[static_cast<size_t>(a)]) > 0.0) {
            std::swap(b, c);
            n = n * -1.0;
        }
        const double area = 0.5 * n.norm();
        if (area > 1e-14) {
            SurfaceTriangle st;
            st.v[0] = a;
            st.v[1] = b;
            st.v[2] = c;
            st.normal = n * (0.5 / area);
            st.area = area;
            mesh.surfaceTriangles.push_back(st);
        }
    }
}

// Free-free rectangular bar with explicit divisions (nx along the length, ny through the thickness, nz across). This is
// the library's specimen builder, so the measurement tools (formant_measure) are guarded by the same cases.
MeshData buildBar(int nx, int ny, int nz, double length, double width, double thickness) {
    return buildSpecimenBar(length, width, thickness, nx, ny, nz);
}


// Thin ring revolved like the bell: bit0 = circumferential, bit1 = height, bit2 = radial (left-handed bricks).
MeshData buildRing(int nTheta, double midRadius, double radialThickness, double height) {
    MeshData mesh;
    mesh.topology = MeshTopologyKind::SolidTet;
    auto vid = [&](int it, int ip, int ir) {
        const int tw = ((it % nTheta) + nTheta) % nTheta;
        return (tw * 2 + ip) * 2 + ir;
    };
    mesh.vertices.resize(static_cast<size_t>(nTheta) * 4);
    for (int it = 0; it < nTheta; ++it) {
        const double th = kTwoPi * it / nTheta;
        for (int ip = 0; ip < 2; ++ip) {
            for (int ir = 0; ir < 2; ++ir) {
                const double r = midRadius + (ir ? 0.5 : -0.5) * radialThickness;
                mesh.vertices[static_cast<size_t>(vid(it, ip, ir))] = {r * std::cos(th), (ip ? 0.5 : -0.5) * height,
                                                                       r * std::sin(th)};
            }
        }
    }
    for (int it = 0; it < nTheta; ++it) {
        addHexAs6Tets(mesh, {vid(it, 0, 0), vid(it + 1, 0, 0), vid(it, 1, 0), vid(it + 1, 1, 0), vid(it, 0, 1),
                             vid(it + 1, 0, 1), vid(it, 1, 1), vid(it + 1, 1, 1)});
    }
    extractBoundaryFaces(mesh);
    mesh.recomputeNormalsAndBounds();
    mesh.uvCoords.assign(mesh.vertices.size(), {0.5f, 0.5f});
    mesh.pinnedVertices.assign(mesh.vertices.size(), 0);
    return mesh;
}

InstrumentSpec bellSpec(int meshDensity) {
    InstrumentSpec s = baseSpec();
    s.bodyType = BodyGeneratorType::RevolvedBell;
    s.boundary = BoundaryCondition::BottomMount;
    s.lengthM = 0.46;
    s.widthM = 0.44;
    s.thicknessM = 0.024;
    s.material.youngsModulusPa = 1.05e11;  // bronze
    s.material.poissonRatio = 0.34;
    s.material.densityKgM3 = 8600.0;
    s.meshDensity = meshDensity;
    return s;
}

void printReport() {
    std::printf("\n[Accuracy] %-66s %11s %11s %9s %7s %7s  %s\n", "case", "exact", "FEM", "error", "cap", "target", "status");
    int gaps = 0, regressions = 0;
    for (const Row& r : g_rows) {
        const char* status = "ok";
        if (r.regression) {
            status = "REGRESSION";
            ++regressions;
        } else if (std::abs(r.errPct) > r.targetPct) {
            status = (std::abs(r.errPct) < 0.5 * r.capPct) ? "known gap, tighten cap" : "known gap";
            ++gaps;
        }
        std::printf("[Accuracy] %-66s %11.4g %11.4g %+8.3f%% %6.2f%% %6.2f%%  %s\n", r.name.c_str(), r.exact, r.fem,
                    r.errPct, r.capPct, r.targetPct, status);
    }
    std::printf("[Accuracy] %zu cases, %d known gaps vs target, %d regressions\n", g_rows.size(), gaps, regressions);
}

}  // namespace

int main() {
    // ----------------------------------------------------------------------------------------------
    // Thin shell: clamped square plate, 0.5 m x 0.5 m x 5 mm
    // ----------------------------------------------------------------------------------------------
    {
        const double a = 0.5, h = 0.005;
        const double f1 = clampedSquarePlateHz(35.99, a, h);
        const double f2 = clampedSquarePlateHz(73.41, a, h);

        {
            const InstrumentSpec s = plateSpec(a, h, 16);
            const auto f = lowestFreqs(SparseFemSolver::solve(buildParametricInstrumentMesh(s), s), 1.0, 2);
            record("plate clamped square, engine default mesh: f1", f1, f.size() > 0 ? f[0] : std::nan(""), 0.4, 2.0);
            record("plate clamped square, engine default mesh: f2/f1", f2 / f1,
                   f.size() > 1 ? f[1] / f[0] : std::nan(""), 0.3, 2.0);
        }
        struct MeshCap {
            int n;
            double capPct;
        };
        for (const MeshCap c : {MeshCap{32, 0.5}, MeshCap{64, 0.5}}) {
            const InstrumentSpec s = baseSpec();
            const double f = firstFreq(buildPlateGrid(c.n, c.n, a, a, h, false), s);
            record("plate clamped square, own mesh " + std::to_string(c.n) + "x" + std::to_string(c.n) + ": f1", f1, f,
                   c.capPct, 2.0);
        }
        // Scaling laws the sound must follow when the shape changes: f ~ t, f ~ 1/a^2.
        {
            const InstrumentSpec s1 = plateSpec(a, h, 16);
            const InstrumentSpec s2 = plateSpec(a, 2.0 * h, 16);
            const InstrumentSpec s3 = plateSpec(2.0 * a, h, 16);
            const double base = firstFreq(buildParametricInstrumentMesh(s1), s1);
            record("plate scaling, thickness x2: f1 ratio", 2.0,
                   firstFreq(buildParametricInstrumentMesh(s2), s2) / base, 1.0, 3.0);
            record("plate scaling, side x2: f1 ratio", 0.25, firstFreq(buildParametricInstrumentMesh(s3), s3) / base,
                   0.5, 3.0);
        }
    }

    // ----------------------------------------------------------------------------------------------
    // Thin shell: cantilever strip 0.5 m x 0.05 m x 5 mm, clamped at one end
    // ----------------------------------------------------------------------------------------------
    {
        const double L = 0.5, W = 0.05, h = 0.005;
        const double f1 = beamHz(kCantileverBeta1, L, h);
        struct StripCap {
            int nx;
            double capPct;
        };
        // The remaining +0.6% is the plate-versus-beam difference (a 5 cm wide plate strip is a little stiffer).
        for (const StripCap c : {StripCap{40, 1.5}, StripCap{160, 1.5}}) {
            const InstrumentSpec s = baseSpec();
            const int nz = std::max(4, c.nx / 10);
            const double f = firstFreq(buildPlateGrid(c.nx, nz, L, W, h, true), s);
            record("shell cantilever strip, nx=" + std::to_string(c.nx) + ": f1", f1, f, c.capPct, 2.0);
        }
    }

    // ----------------------------------------------------------------------------------------------
    // Plate element properties: patch tests, rotation invariance, ribs, thick plates
    // ----------------------------------------------------------------------------------------------
    {
        // Constant-curvature states on an irregular triangle carry exactly the closed-form bending energy,
        // and a rigid tilt carries none.
        const Vec3 pts[3] = {{0.02, 0.0, 0.01}, {0.31, 0.0, 0.05}, {0.12, 0.0, 0.27}};
        const double t = 0.005;
        Eigen::Matrix<double, 9, 9> K, M;
        assembleMindlinShellElement(pts, t, isotropicMaterial(), K, M);
        const double A = 0.5 * std::abs((pts[1].x - pts[0].x) * (pts[2].z - pts[0].z) -
                                        (pts[2].x - pts[0].x) * (pts[1].z - pts[0].z));
        const double D = kE * t * t * t / (12.0 * (1.0 - kNu * kNu));
        // shear strain gamma = grad(w) + theta, so a pure-bending state has theta = -grad(w)
        auto energy = [&](auto w, auto thx, auto thy) {
            Eigen::Matrix<double, 9, 1> d;
            for (int i = 0; i < 3; ++i) {
                d(3 * i) = w(pts[i].x, pts[i].z);
                d(3 * i + 1) = thx(pts[i].x, pts[i].z);
                d(3 * i + 2) = thy(pts[i].x, pts[i].z);
            }
            return 0.5 * d.dot(K * d);
        };
        record("shell patch test: kappa_xx = 1, energy ratio", 1.0,
               energy([](double x, double) { return 0.5 * x * x; }, [](double x, double) { return -x; },
                      [](double, double) { return 0.0; }) / (0.5 * D * A), 1e-6, 1e-6);
        record("shell patch test: kappa_yy = 1, energy ratio", 1.0,
               energy([](double, double z) { return 0.5 * z * z; }, [](double, double) { return 0.0; },
                      [](double, double z) { return -z; }) / (0.5 * D * A), 1e-6, 1e-6);
        record("shell patch test: twist, energy ratio", 1.0,
               energy([](double x, double z) { return x * z; }, [](double, double z) { return -z; },
                      [](double x, double) { return -x; }) / (D * (1.0 - kNu) * A), 1e-6, 1e-6);
        record("shell patch test: kappa_xx = kappa_yy = 1, energy ratio", 1.0,
               energy([](double x, double z) { return 0.5 * (x * x + z * z); }, [](double x, double) { return -x; },
                      [](double, double z) { return -z; }) / (D * (1.0 + kNu) * A), 1e-6, 1e-6);
        record("shell patch test: rigid tilt, spurious energy / (D A)", 1.0,
               1.0 + energy([](double x, double) { return 1.0 + 2.0 * x; }, [](double, double) { return -2.0; },
                            [](double, double) { return 0.0; }) / (D * A), 1e-6, 1e-6);
    }
    {
        // An isotropic plate cannot depend on the grain angle.
        const InstrumentSpec s0 = plateSpec(0.5, 0.005, 16);
        InstrumentSpec s1 = s0;
        s1.material.grainAngleDeg = 45.0;
        record("shell isotropic plate: grain 45 deg vs 0 deg, f1 ratio", 1.0,
               firstFreq(buildParametricInstrumentMesh(s1), s1) / firstFreq(buildParametricInstrumentMesh(s0), s0),
               0.01, 0.01);
    }
    {
        // Rotating the mesh and the grain together must not change an orthotropic plate.
        InstrumentSpec s = baseSpec();
        s.material = orthotropicMaterial();
        const double fRef = firstFreq(buildPlateGrid(16, 16, 0.5, 0.5, 0.0085, false), s);
        InstrumentSpec s30 = s;
        s30.material.grainAngleDeg = 30.0;
        record("shell orthotropic plate: mesh and grain rotated 30 deg, f1 ratio", 1.0,
               firstFreq(buildPlateGrid(16, 16, 0.5, 0.5, 0.0085, false, 30.0), s30) / fRef, 0.1, 0.1);
    }
    {
        // Cantilever strip with a centre rib against concentric composite beam theory.
        const double L = 0.5, W = 0.05, h = 0.005, rb = 0.014, rh = 0.018;
        const double EI = kE * (W * h * h * h + rb * rh * rh * rh) / 12.0;
        const double rA = kRho * (W * h + rb * rh);
        const double fExact = kCantileverBeta1 * kCantileverBeta1 / (2.0 * kPi * L * L) * std::sqrt(EI / rA);
        record("shell cantilever strip + centre rib: f1 vs composite beam", fExact,
               firstFreq(buildPlateGrid(40, 8, L, W, h, true, 0.0, rb, rh), baseSpec()), 0.5, 0.5);
    }
    {
        // Thick strip (t/L = 0.1): shear flexibility must follow Timoshenko beam theory. nu = 0.05 keeps the
        // plate strip equivalent to a beam.
        const double nu2 = 0.05;
        const auto ref = timoshenkoCantileverHz(kE, kE / (2.0 * (1.0 + nu2)), kRho, 0.1, 0.05, 0.5, 300, 2);
        InstrumentSpec s = baseSpec();
        s.material.poissonRatio = nu2;
        const auto f = lowestFreqs(SparseFemSolver::solve(buildPlateGrid(40, 6, 0.5, 0.1, 0.05, true), s), 1.0, 2);
        record("shell thick strip (t/L=0.1) vs Timoshenko beam: f1", ref[0], f.size() > 0 ? f[0] : std::nan(""), 0.3,
               0.3);
        record("shell thick strip (t/L=0.1) vs Timoshenko beam: f2", ref[1], f.size() > 1 ? f[1] : std::nan(""), 0.3,
               0.3);
    }

    {
        // A rib glued under the plate is a T-beam: the parallel-axis term makes it much stiffer than a rib centred on the
        // midsurface. The strip is as wide as the flange, so the composite section is exact.
        const double L = 0.5, W = 0.05, h = 0.005, rb = 0.014, rh = 0.018;
        const double d = 0.5 * (h + rh);
        const double Af = W * h, Ar = rb * rh;
        const double EI = kE * (W * h * h * h / 12.0 + rb * rh * rh * rh / 12.0 + Af * Ar / (Af + Ar) * d * d);
        const double rA = kRho * (Af + Ar);
        const double fExact = kCantileverBeta1 * kCantileverBeta1 / (2.0 * kPi * L * L) * std::sqrt(EI / rA);
        record("shell cantilever strip + rib glued under it (T-beam): f1", fExact,
               firstFreq(buildPlateGrid(40, 8, L, W, h, true, 0.0, rb, rh, h, W), baseSpec()), 0.3, 1.0);
    }
    {
        // Same T-beam, but a spruce-like plate whose grain runs across the strip: the plate is about 13 times softer
        // than the rib along the rib, so its flange counts for only E_T / E_L of its area (transformed section).
        const double L = 0.5, W = 0.05, h = 0.0085, rb = 0.014, rh = 0.018;
        MaterialParams wood = orthotropicMaterial();
        wood.grainAngleDeg = 90.0;
        InstrumentSpec s = baseSpec();
        s.material = wood;
        const double Er = wood.youngsModulusPa, Ep = wood.youngsModulusPa * wood.transverseRatio;
        const double d = 0.5 * (h + rh);
        const double Af = Ep / Er * W * h, Ar = rb * rh;
        const double EI = Er * (rb * rh * rh * rh / 12.0 + Af * Ar / (Af + Ar) * d * d) + Ep * W * h * h * h / 12.0;
        const double rA = wood.densityKgM3 * (W * h + Ar);
        const double fExact = kCantileverBeta1 * kCantileverBeta1 / (2.0 * kPi * L * L) * std::sqrt(EI / rA);
        record("shell cantilever strip + rib under cross-grain spruce plate: f1", fExact,
               firstFreq(buildPlateGrid(40, 8, L, W, h, true, 0.0, rb, rh, h, W), s), 0.5, 2.5);
    }

    // ----------------------------------------------------------------------------------------------
    // Solids: bricks with incompatible modes. Free-free bar 0.4 m x 0.03 m x 8 mm, first bending mode
    // ----------------------------------------------------------------------------------------------
    {
        const double L = 0.4, W = 0.03, T = 0.008;
        const double f1 = beamHz(kFreeFreeBeta1, L, T);

        {
            const InstrumentSpec s = barSpec(L, T, 16);
            record("solid bar free-free, engine default mesh: f1", f1, firstFreq(buildParametricInstrumentMesh(s), s),
                   0.4, 3.0);
            // The same mesh without its bricks falls back to P1 tetrahedra, which lock in bending.
            MeshData tetsOnly = buildParametricInstrumentMesh(s);
            tetsOnly.hexes.clear();
            record("solid bar free-free, P1 tets only, engine default mesh: f1", f1, firstFreq(tetsOnly, s), 208.9, 3.0);
        }
        struct Cfg {
            int nx, ny, nz;
            double capPct;
        };
        for (const Cfg c : {Cfg{40, 4, 3, 0.5}, Cfg{60, 8, 4, 0.5}}) {
            const InstrumentSpec s = baseSpec();
            record("solid bar free-free, own mesh " + std::to_string(c.nx) + "x" + std::to_string(c.ny) + "x" +
                       std::to_string(c.nz) + ": f1",
                   f1, firstFreq(buildBar(c.nx, c.ny, c.nz, L, W, T), s), c.capPct, 3.0);
        }
        {
            // P1 tets converge only first order in the through-thickness divisions.
            MeshData tetsOnly = buildBar(40, 4, 3, L, W, T);
            tetsOnly.hexes.clear();
            record("solid bar free-free, P1 tets only, own mesh 40x4x3: f1", f1, firstFreq(tetsOnly, baseSpec()), 75.1,
                   3.0);
        }
        // Scaling laws: f ~ T, f ~ 1/L^2.
        {
            const InstrumentSpec s1 = barSpec(L, T, 16);
            const InstrumentSpec s2 = barSpec(L, 2.0 * T, 16);
            const InstrumentSpec s3 = barSpec(2.0 * L, T, 16);
            const double base = firstFreq(buildParametricInstrumentMesh(s1), s1);
            record("solid bar scaling, thickness x2: f1 ratio", 2.0,
                   firstFreq(buildParametricInstrumentMesh(s2), s2) / base, 1.0, 3.0);
            record("solid bar scaling, length x2: f1 ratio", 0.25,
                   firstFreq(buildParametricInstrumentMesh(s3), s3) / base, 0.5, 3.0);
        }
        // Axial mode: tension-compression carries no bending locking, so it checks E and rho are applied exactly.
        {
            InstrumentSpec s = baseSpec();
            s.maxFemModes = 24;
            const double fAxial = std::sqrt(kE / kRho) / (2.0 * L);
            const auto f = lowestFreqs(SparseFemSolver::solve(buildBar(40, 2, 3, L, W, T), s), 30.0, 24);
            double best = std::nan("");
            double bestErr = 1e9;
            for (double v : f) {
                const double e = std::abs(v / fAxial - 1.0);
                if (e < 0.06 && e < bestErr) {
                    bestErr = e;
                    best = v;
                }
            }
            record("solid bar free-free: longitudinal mode c/(2L)", fAxial, best, 0.5, 0.5);
        }
    }
    // ----------------------------------------------------------------------------------------------
    // Free specimens, the objects formant_measure compares with recordings (docs/validation).
    // ----------------------------------------------------------------------------------------------
    {
        // Thin aluminium bar, 300 x 25 x 3 mm, specimen mesh. ASTM E1876 (impulse excitation) fundamental flexural mode:
        // f = (t / L^2) sqrt(E / (0.9465 rho T1)) with the finite-thickness and Poisson correction T1.
        const double L = 0.300, W = 0.025, T = 0.003;
        const double tl = T / L, mu = kNu;
        const double T1 = 1.0 + 6.585 * (1.0 + 0.0752 * mu + 0.8109 * mu * mu) * tl * tl - 0.868 * std::pow(tl, 4) -
                          (8.340 * (1.0 + 0.2023 * mu + 2.173 * mu * mu) * std::pow(tl, 4)) /
                              (1.0 + 6.338 * (1.0 + 0.1408 * mu + 1.536 * mu * mu) * tl * tl);
        const double fAstm = (T / (L * L)) * std::sqrt(kE / (0.9465 * kRho * T1));
        for (int refine : {1, 2}) {
            const SpecimenDivisions d = suggestSpecimenBarDivisions(L, W, T, refine);
            const InstrumentSpec s = baseSpec();
            record("specimen bar 300x25x3 mm, refine " + std::to_string(refine) + ": f1 against ASTM E1876", fAstm,
                   firstFreq(buildSpecimenBar(L, W, T, d.nx, d.ny, d.nz), s), 0.1, 0.1);
        }
        // The next bending modes: no closed form that includes the shear and rotary-inertia corrections of a 3 mm strip, so
        // compare the default mesh with the refined one (refine 3 differs from refine 2 by under 0.1%, checked by hand).
        const InstrumentSpec s = baseSpec();
        const SpecimenDivisions d1 = suggestSpecimenBarDivisions(L, W, T, 1), d2 = suggestSpecimenBarDivisions(L, W, T, 2);
        InstrumentSpec sMany = s;
        sMany.maxFemModes = 12;
        const auto f1 = lowestFreqs(SparseFemSolver::solve(buildSpecimenBar(L, W, T, d1.nx, d1.ny, d1.nz), sMany), 1.0, 12);
        const auto f2 = lowestFreqs(SparseFemSolver::solve(buildSpecimenBar(L, W, T, d2.nx, d2.ny, d2.nz), sMany), 1.0, 12);
        const double meshCap[] = {0.05, 0.15, 0.3};
        for (size_t i = 0; i < 3 && i < f1.size() && i < f2.size(); ++i) {
            record("specimen bar 300x25x3 mm: mode " + std::to_string(i + 1) + ", default mesh against the refined one", f2[i], f1[i], meshCap[i], 0.2);
        }
    }
    {
        // Completely free thin square plate, nu = 0.3, a / h = 1000 so that the Kirchhoff theory is exact:
        // lambda^2 = omega a^2 sqrt(rho h / D) = 13.468, 19.596, 24.270, 34.80, 34.80 (Leissa, Vibration of Plates, free square
        // plate; the Ritz values 13.49, 19.79, 24.43, 35.02 printed next to them are upper bounds). Specimen mesh.
        const double a = 0.2, h = 0.0002;
        MaterialParams m = isotropicMaterial();
        m.poissonRatio = 0.30;
        InstrumentSpec s = baseSpec();
        s.material = m;
        s.maxFemModes = 12;
        const double D = m.youngsModulusPa * h * h * h / (12.0 * (1.0 - m.poissonRatio * m.poissonRatio));
        const double toLambda2 = 2.0 * kPi * a * a / std::sqrt(D / (m.densityKgM3 * h));
        const SpecimenDivisions d = suggestSpecimenPlateDivisions(a, a, h, 2);
        const auto f = lowestFreqs(SparseFemSolver::solve(buildSpecimenPlate(a, a, h, d.nx, d.nz), s), 1.0, 8);
        const double ref[] = {13.468, 19.596, 24.270, 34.80, 34.80};
        for (size_t i = 0; i < 5 && i < f.size(); ++i) {
            record("free square plate a/h=1000, mode " + std::to_string(i + 1) + ": lambda^2 (Leissa)", ref[i], f[i] * toLambda2, 0.05, 0.05);
        }
    }
    {
        // Constant-strain states on a distorted brick carry exactly the closed-form energy, and bending of a
        // rectangular brick is represented exactly (one element through the wall is enough).
        const Vec3 distorted[8] = {{0.0, 0.0, 0.0},      {0.112, -0.008, 0.004}, {-0.006, 0.115, 0.009},
                                   {0.11, 0.111, -0.007}, {0.003, -0.012, 0.114}, {-0.009, 0.006, 0.111},
                                   {0.008, 0.113, 0.09},  {-0.011, -0.005, 0.112}};
        const auto D6 = buildOrthotropicElasticity(isotropicMaterial());
        Eigen::Matrix<double, 6, 6> Dm;
        for (int i = 0; i < 6; ++i) {
            for (int j = 0; j < 6; ++j) Dm(i, j) = D6[static_cast<size_t>(i)][static_cast<size_t>(j)];
        }
        Eigen::Matrix<double, 24, 24> K, M;
        assembleHexElement(distorted, D6, kRho, 0.35, K, M);
        double volume = 0.0;
        for (int a = 0; a < 8; ++a) {
            for (int b = 0; b < 8; ++b) volume += M(3 * a, 3 * b) / kRho;
        }
        double worst = 0.0;
        for (int s = 0; s < 6; ++s) {
            Eigen::Matrix<double, 6, 1> eps = Eigen::Matrix<double, 6, 1>::Zero();
            eps(s) = 1e-3;
            Eigen::Matrix3d A = Eigen::Matrix3d::Zero();
            A(0, 0) = eps(0);
            A(1, 1) = eps(1);
            A(2, 2) = eps(2);
            A(0, 1) = A(1, 0) = 0.5 * eps(3);
            A(1, 2) = A(2, 1) = 0.5 * eps(4);
            A(0, 2) = A(2, 0) = 0.5 * eps(5);
            Eigen::Matrix<double, 24, 1> d;
            for (int b = 0; b < 8; ++b) {
                d.segment<3>(3 * b) = A * Eigen::Vector3d(distorted[b].x, distorted[b].y, distorted[b].z);
            }
            const double ratio = 0.5 * d.dot(K * d) / (0.5 * eps.dot(Dm * eps) * volume);
            worst = std::max(worst, std::abs(ratio - 1.0));
        }
        record("solid brick patch test: constant strain, worst of 6 states, energy ratio", 1.0, 1.0 + worst, 1e-6, 1e-6);

        const double a = 0.1, h = 0.02, c = 0.03, kappa = 0.5;
        Vec3 brick[8];
        for (int b = 0; b < 8; ++b) {
            brick[b] = {a * ((b & 1) ? 0.5 : -0.5), h * ((b & 2) ? 0.5 : -0.5), c * ((b & 4) ? 0.5 : -0.5)};
        }
        assembleHexElement(brick, D6, kRho, 0.35, K, M);
        Eigen::Matrix<double, 24, 1> d;
        for (int b = 0; b < 8; ++b) {
            const double x = brick[b].x, y = brick[b].y, z = brick[b].z;
            d(3 * b + 0) = kappa * x * y;
            d(3 * b + 1) = -0.5 * kappa * (x * x + kNu * (y * y - z * z));
            d(3 * b + 2) = -kappa * kNu * y * z;
        }
        record("solid brick: pure bending of a rectangular brick, energy ratio", 1.0,
               0.5 * d.dot(K * d) / (0.5 * kE * kappa * kappa * a * h * c * h * h / 12.0), 1e-6, 1e-6);
    }
    {
        // Thin ring revolved like the bell (curved, left-handed bricks, one element through the wall):
        // in-plane flexural modes against thin-ring theory.
        const double Rm = 0.15, t = 0.01, hgt = 0.02;
        auto ringHz = [&](int n) {
            return n * (n * n - 1.0) / std::sqrt(n * n + 1.0) / (2.0 * kPi * Rm * Rm) * t * std::sqrt(kE / (12.0 * kRho));
        };
        InstrumentSpec s = baseSpec();
        s.maxFemModes = 40;
        const auto f = lowestFreqs(SparseFemSolver::solve(buildRing(48, Rm, t, hgt), s), 20.0, 40);
        auto nearest = [&](double target) {
            double best = std::nan("");
            double bestErr = 0.10;
            for (double v : f) {
                const double e = std::abs(v / target - 1.0);
                if (e < bestErr) {
                    bestErr = e;
                    best = v;
                }
            }
            return best;
        };
        record("solid thin ring, 48 bricks: in-plane bending n=2 vs thin-ring theory", ringHz(2), nearest(ringHz(2)),
               2.0, 3.0);
        record("solid thin ring, 48 bricks: in-plane bending n=3 vs thin-ring theory", ringHz(3), nearest(ringHz(3)),
               3.0, 3.0);
    }
    {
        // Bell mesh convergence: the engine default (meshDensity 14) against the finest mesh the builder offers (22).
        const InstrumentSpec sDefault = bellSpec(14), sFine = bellSpec(22);
        const auto fd = lowestFreqs(SparseFemSolver::solve(buildParametricInstrumentMesh(sDefault), sDefault), 20.0, 8);
        const auto ff = lowestFreqs(SparseFemSolver::solve(buildParametricInstrumentMesh(sFine), sFine), 20.0, 8);
        const int idx[4] = {0, 2, 3, 5};
        const double caps[4] = {0.5, 0.5, 1.5, 2.5};
        for (int k = 0; k < 4; ++k) {
            const size_t i = static_cast<size_t>(idx[k]);
            record("solid bell, default mesh vs finest mesh: FEM mode " + std::to_string(idx[k] + 1),
                   i < ff.size() ? ff[i] : std::nan(""), i < fd.size() ? fd[i] : std::nan(""), caps[k], 3.0);
        }
    }

    {
        // The solid stiffness matrix must be the exact inverse of a transversely isotropic compliance matrix
        // (grain along x), with the same moduli the plate elements use.
        const MaterialParams m = orthotropicMaterial();
        const double E1 = m.youngsModulusPa, E2 = m.youngsModulusPa * m.transverseRatio, nu = m.poissonRatio;
        const double G12 = 0.5 * std::sqrt(E1 * E2) / (1.0 + nu), G23 = E2 / (2.0 * (1.0 + nu));
        const auto D = buildOrthotropicElasticity(m);
        Eigen::Matrix<double, 6, 6> Dm;
        for (int i = 0; i < 6; ++i) {
            for (int j = 0; j < 6; ++j) Dm(i, j) = D[static_cast<size_t>(i)][static_cast<size_t>(j)];
        }
        const Eigen::Matrix<double, 6, 6> S = Dm.inverse();
        record("solid wood: modulus along the grain E_L", E1, 1.0 / S(0, 0), 1e-6, 1e-6);
        record("solid wood: modulus across the grain E_T", E2, 1.0 / S(1, 1), 1e-6, 1e-6);
        record("solid wood: Poisson ratio along to across the grain", nu, -S(0, 1) / S(0, 0), 1e-6, 1e-6);
        record("solid wood: Poisson ratio in the cross-grain plane", nu, -S(1, 2) / S(1, 1), 1e-6, 1e-6);
        record("solid wood: shear modulus along the grain G_LT", G12, 1.0 / S(3, 3), 1e-6, 1e-6);
        record("solid wood: shear modulus in the cross-grain plane G_TR", G23, 1.0 / S(4, 4), 1e-6, 1e-6);

        // With E_T = E_L the matrix is the isotropic Lame matrix.
        const MaterialParams iso = isotropicMaterial();
        const auto Di = buildOrthotropicElasticity(iso);
        const double lame1 = kE * kNu / ((1.0 + kNu) * (1.0 - 2.0 * kNu)), lame2 = 0.5 * kE / (1.0 + kNu);
        double worst = 0.0;
        for (int i = 0; i < 6; ++i) {
            for (int j = 0; j < 6; ++j) {
                double expect = 0.0;
                if (i < 3 && j < 3) expect = (i == j) ? lame1 + 2.0 * lame2 : lame1;
                if (i >= 3 && i == j) expect = lame2;
                worst = std::max(worst, std::abs(Di[static_cast<size_t>(i)][static_cast<size_t>(j)] - expect) / (lame1 + 2.0 * lame2));
            }
        }
        record("solid isotropic limit: stiffness matrix vs Lame matrix, worst entry", 1.0, 1.0 + worst, 1e-6, 1e-6);
    }

    // ----------------------------------------------------------------------------------------------
    // Stage 2 physical damping: Lifshitz-Roukes TED, Norris-Photiadis plate p_sigma, coincidence f_c
    // ----------------------------------------------------------------------------------------------
    {
        const MaterialParams al = getMaterialPreset(MaterialId::Aluminum6061);
        const double h = 0.005;
        const double deltaE = thermoelasticRelaxationStrength(al);
        const double chi = al.thermalConductivityWmK / (al.densityKgM3 * al.specificHeatJKgK);

        auto freqAtXi = [&](double xi) { return (xi * xi * chi) / (kPi * h * h); };

        // 1. Lifshitz-Roukes peak at xi_0 = 2.22476 vs 0.49411 * Delta_E
        record("TED beam 5mm Al6061: peak loss at xi=2.22476 vs 0.49411*DeltaE",
               0.49411 * deltaE, thermoelasticLossBeam(freqAtXi(2.22476), h, al), 0.05, 0.05);

        // 2. Small-xi isothermal limit (xi = 1e-5) vs Delta_E * xi^2 / 5
        {
            const double xi = 1.0e-5;
            record("TED beam 5mm Al6061: small-xi limit (xi=1e-5)",
                   deltaE * (xi * xi / 5.0), thermoelasticLossBeam(freqAtXi(xi), h, al), 0.05, 0.05);
        }

        // 3. High-xi adiabatic limits (xi = 100 and overflow-safe xi = 1000)
        for (double xi : {100.0, 1000.0}) {
            const double exact = deltaE * (6.0 / (xi * xi) - 6.0 / (xi * xi * xi));
            record("TED beam 5mm Al6061: high-xi limit (xi=" + std::to_string(static_cast<int>(xi)) + ")",
                   exact, thermoelasticLossBeam(freqAtXi(xi), h, al), 0.01, 0.01);
        }

        // 4. Norris-Photiadis 2D plate curvature participation factor p_sigma (nu = 0.33)
        {
            const double nu = al.poissonRatio;
            record("TED plate participation p_sigma: pure twist (1+p_sigma)",
                   1.0, 1.0 + plateThermoelasticParticipation(nu, 0.0, -1.0), 1e-6, 1e-6);
            record("TED plate participation p_sigma: narrow beam (kappa2=-nu*kappa1)",
                   1.0, plateThermoelasticParticipation(nu, (1.0 - nu) * (1.0 - nu), -nu), 1e-6, 1e-6);
            record("TED plate participation p_sigma: cylindrical bending",
                   (1.0 + nu) / (1.0 - nu), plateThermoelasticParticipation(nu, 1.0, 0.0), 1e-6, 1e-6);
            record("TED plate participation p_sigma: spherical dome",
                   2.0 / (1.0 - nu), plateThermoelasticParticipation(nu, 4.0, 1.0), 1e-6, 1e-6);
        }

        // 5. Critical coincidence frequency f_c for 5mm Al 6061 plate and beam
        {
            constexpr double cAir = 343.0;
            const double fcPlateExact = (cAir * cAir / (2.0 * kPi)) *
                                        std::sqrt((12.0 * al.densityKgM3 * (1.0 - al.poissonRatio * al.poissonRatio)) /
                                                  (al.youngsModulusPa * h * h));
            const double fcBeamExact = (cAir * cAir / (2.0 * kPi)) *
                                       std::sqrt((12.0 * al.densityKgM3) / (al.youngsModulusPa * h * h));
            record("coincidence f_c: 5mm Al6061 plate",
                   fcPlateExact,
                   coincidenceFrequencyHz(al.youngsModulusPa, al.densityKgM3, al.poissonRatio, h, true, cAir),
                   1e-4, 1e-4);
            record("coincidence f_c: 5mm Al6061 beam",
                   fcBeamExact,
                   coincidenceFrequencyHz(al.youngsModulusPa, al.densityKgM3, al.poissonRatio, h, false, cAir),
                   1e-4, 1e-4);
        }

        // 6. End-to-end SparseFemSolver::solve with usePhysicalDamping on 5mm x 30mm x 400mm Al6061 bar
        // Real b/h=6 finite-width bar develops small transverse Poisson stress so p3d > 1.0 (+0.49% vs 1D beam).
        {
            InstrumentSpec barSpec = baseSpec();
            barSpec.lengthM = 0.4;
            barSpec.widthM = 0.03;
            barSpec.thicknessM = 0.005;
            barSpec.material = al;
            barSpec.minFreqHz = 20.0;
            barSpec.maxFemModes = 16;
            barSpec.usePhysicalDamping = true;
            const SpecimenDivisions div = suggestSpecimenBarDivisions(barSpec.lengthM, barSpec.widthM, barSpec.thicknessM, 1);
            const MeshData barMesh = buildSpecimenBar(barSpec.lengthM, barSpec.widthM, barSpec.thicknessM, div.nx, div.ny, div.nz);
            const ModalSnapshot barSnap = SparseFemSolver::solve(barMesh, barSpec);
            const double fMode0 = barSnap.modes.empty() ? 0.0 : barSnap.modes[0].frequencyHz;
            const double dMode0 = barSnap.modes.empty() ? 0.0 : barSnap.modes[0].dampingRate;
            const double expectedRate = computePhysicalDampingRate(
                fMode0, barSpec.lengthM, barSpec.widthM, barSpec.thicknessM, al, false, 1.0);
            record("SparseFemSolver physical damping: 5x30x400mm Al6061 bar mode 0",
                   expectedRate, dMode0, 0.60, 1.00);

            // Width-bending mode (dominant Z displacement) must use width as thermal gradient thickness hEff
            double fWidth = 0.0, dWidth = 0.0;
            double fTorsion = 0.0, dTorsion = 0.0;
            for (const auto& m : barSnap.modes) {
                double sumY2 = 0.0, sumZ2 = 0.0, sumY = 0.0, sumAbsY = 0.0, sumZ = 0.0, sumAbsZ = 0.0;
                for (const auto& u : m.vertexDisp3D) {
                    sumY2 += static_cast<double>(u.y) * u.y;
                    sumZ2 += static_cast<double>(u.z) * u.z;
                    sumY += u.y;
                    sumAbsY += std::abs(u.y);
                    sumZ += u.z;
                    sumAbsZ += std::abs(u.z);
                }
                if (fWidth <= 0.0 && sumZ2 > 4.0 * sumY2) {
                    fWidth = m.frequencyHz;
                    dWidth = m.dampingRate;
                }
                if (fTorsion <= 0.0 && m.frequencyHz > fMode0 * 1.2 &&
                    std::abs(sumY) < 0.05 * std::max(sumAbsY, 1e-12) &&
                    std::abs(sumZ) < 0.05 * std::max(sumAbsZ, 1e-12) &&
                    sumY2 > 0.0 && sumZ2 > 0.0) {
                    const double bRatio = std::max(sumY2, sumZ2) / std::max(std::min(sumY2, sumZ2), 1e-12);
                    // Wait: antisymmetric edge twisting along z produces finite end y-displacement & low Z energy
                    // Find Saint-Venant torsion mode near theoretical fT = 1/(2L)*sqrt(G*J/(rho*Ip))
                    (void)bRatio;
                }
            }
            if (fWidth > 0.0) {
                const double sigmaW = unbaffledRadiationEfficiency(
                    fWidth, barSpec.lengthM, barSpec.widthM, barSpec.thicknessM, al, false);
                const double etaRadW = radiationLossFactor(fWidth, sigmaW, al.densityKgM3, barSpec.thicknessM);
                const double etaTedW = thermoelasticLossBeam(fWidth, barSpec.widthM, al);
                const double expectedWidthRate = kPi * fWidth * (etaTedW + al.intrinsicLossFactor + etaRadW);
                record("3D solid bar width-bending TED: 5x30x400mm Al6061",
                       expectedWidthRate, dWidth, 5.0, 5.0);
            }
            {
                const double G = al.youngsModulusPa / (2.0 * (1.0 + al.poissonRatio));
                const double b = barSpec.widthM, hBar = barSpec.thicknessM;
                const double J = (1.0 / 3.0) * b * hBar * hBar * hBar * (1.0 - 0.63 * hBar / b);
                const double Ip = (1.0 / 12.0) * b * hBar * (b * b + hBar * hBar);
                const double fTorsionExact = (1.0 / (2.0 * barSpec.lengthM)) * std::sqrt((G * J) / (al.densityKgM3 * Ip));
                double bestDiff = 1e9;
                for (const auto& m : barSnap.modes) {
                    const double relDiff = std::abs(m.frequencyHz - fTorsionExact) / fTorsionExact;
                    if (relDiff < bestDiff) {
                        bestDiff = relDiff;
                        fTorsion = m.frequencyHz;
                        dTorsion = m.dampingRate;
                    }
                }
                const double bendEquiv = computePhysicalDampingRate(
                    fTorsion, barSpec.lengthM, barSpec.widthM, barSpec.thicknessM, al, false, 1.0);
                const double sigmaT = unbaffledRadiationEfficiency(
                    fTorsion, barSpec.lengthM, barSpec.widthM, barSpec.thicknessM, al, false);
                const double etaRadT = radiationLossFactor(fTorsion, sigmaT, al.densityKgM3, barSpec.thicknessM);
                const double dNonTed = kPi * fTorsion * (al.intrinsicLossFactor + etaRadT);
                const double residualRatio = (dTorsion - dNonTed) / std::max(bendEquiv - dNonTed, 1e-12);
                record("3D solid bar torsion TED suppression (1 + eta_ted_tors/bend)",
                       1.0, 1.0 + std::clamp(residualRatio, -0.5, 2.0), 5.0, 5.0);
            }
        }

        // 6b. Exact 3D Hex8 TED patch test: single brick in pure uniaxial bending sigma_xx = E*kappa*y
        {
            const double lx = 0.04, hBar = 0.005, wBar = 0.01;
            const Vec3 pts[8] = {
                {0.0, -0.5 * hBar, -0.5 * wBar}, {lx, -0.5 * hBar, -0.5 * wBar},
                {0.0,  0.5 * hBar, -0.5 * wBar}, {lx,  0.5 * hBar, -0.5 * wBar},
                {0.0, -0.5 * hBar,  0.5 * wBar}, {lx, -0.5 * hBar,  0.5 * wBar},
                {0.0,  0.5 * hBar,  0.5 * wBar}, {lx,  0.5 * hBar,  0.5 * wBar},
            };
            MaterialParams iso = al;
            iso.transverseRatio = 1.0;
            const auto D = buildOrthotropicElasticity(iso);
            const double nu = iso.poissonRatio;
            const double kappa = 0.01;
            Eigen::Matrix<double, 24, 1> ue;
            for (int k = 0; k < 8; ++k) {
                const double x = pts[k].x, y = pts[k].y, z = pts[k].z;
                ue(3 * k + 0) = kappa * x * y;
                ue(3 * k + 1) = -0.5 * kappa * (x * x + nu * (y * y - z * z));
                ue(3 * k + 2) = -nu * kappa * y * z;
            }
            double sumTrSq = 0.0, sumU2 = 0.0, sumGradSq = 0.0;
            accumulateHexModeThermoelastic(pts, D, ue, sumTrSq, sumU2, sumGradSq);
            const double p3d = sumTrSq / (iso.youngsModulusPa * sumU2);
            const double hEff = std::sqrt(12.0 * sumTrSq / sumGradSq);
            record("Hex8 TED patch test: pure uniaxial bending p3d", 1.0, p3d, 0.01, 0.01);
            record("Hex8 TED patch test: pure uniaxial bending hEff", hBar, hEff, 0.01, 0.01);
        }

        // 6c. Simply-supported (PinnedEdges) square plate fundamental vs Navier exact
        {
            InstrumentSpec ssSpec = baseSpec();
            ssSpec.bodyType = BodyGeneratorType::RectangularPlate;
            ssSpec.boundary = BoundaryCondition::PinnedEdges;
            ssSpec.lengthM = 0.30;
            ssSpec.widthM = 0.30;
            ssSpec.thicknessM = 0.003;
            ssSpec.material = al;
            ssSpec.material.transverseRatio = 1.0;
            ssSpec.meshDensity = 24;
            ssSpec.maxFemModes = 6;
            const double Dplate = (al.youngsModulusPa * std::pow(ssSpec.thicknessM, 3)) /
                                  (12.0 * (1.0 - al.poissonRatio * al.poissonRatio));
            const double fNavier = (kPi / (ssSpec.lengthM * ssSpec.lengthM)) *
                                   std::sqrt(Dplate / (al.densityKgM3 * ssSpec.thicknessM));
            const MeshData ssMesh = buildParametricInstrumentMesh(ssSpec);
            const ModalSnapshot ssSnap = SparseFemSolver::solve(ssMesh, ssSpec);
            record("shell simply-supported (PinnedEdges) square plate f1 vs Navier",
                   fNavier, ssSnap.modes.empty() ? 0.0 : ssSnap.modes[0].frequencyHz, 1.0, 1.0);
        }

        // 6d. Solid wood grainAngleDeg=30 rotation invariance
        {
            InstrumentSpec s0 = baseSpec();
            s0.material = orthotropicMaterial();
            s0.material.grainAngleDeg = 0.0;
            s0.minFreqHz = 20.0;
            s0.maxFemModes = 4;
            MeshData bar0 = buildSpecimenBar(0.40, 0.03, 0.008, 24, 2, 3);
            const ModalSnapshot snap0 = SparseFemSolver::solve(bar0, s0);
            const double fRef = snap0.modes.empty() ? 0.0 : snap0.modes[0].frequencyHz;

            InstrumentSpec s30 = s0;
            s30.material.grainAngleDeg = 30.0;
            MeshData bar30 = bar0;
            const double ang = 30.0 * kPi / 180.0;
            const double cr = std::cos(ang), sr = std::sin(ang);
            for (auto& v : bar30.vertices) {
                const double x = v.x, z = v.z;
                v.x = x * cr - z * sr;
                v.z = x * sr + z * cr;
            }
            bar30.recomputeNormalsAndBounds();
            const ModalSnapshot snap30 = SparseFemSolver::solve(bar30, s30);
            const double fRot = snap30.modes.empty() ? 0.0 : snap30.modes[0].frequencyHz;
            record("solid wood bar grainAngleDeg=30 rotation invariance (f1 ratio)",
                   1.0, (fRef > 0.0) ? (fRot / fRef) : 0.0, 0.20, 0.20);
        }

        // 7. Norris-Photiadis per-mode plate curvature p_sigma: exact bilinear twist patch + free square plate solver
        {
            InstrumentSpec sqSpec = baseSpec();
            sqSpec.lengthM = 0.25;
            sqSpec.widthM = 0.25;
            sqSpec.thicknessM = 0.005;
            sqSpec.material = al;
            sqSpec.minFreqHz = 20.0;
            sqSpec.maxFemModes = 8;
            sqSpec.usePhysicalDamping = true;
            const MeshData sqMesh = buildSpecimenPlate(sqSpec.lengthM, sqSpec.widthM, sqSpec.thicknessM, 16, 16);

            // (a) Exact bilinear twist w = x*z -> theta_x = -z, theta_y = -x -> kappa_1 = -kappa_2 -> p_sigma = 0
            double sumTraceSq = 0.0, sumDet = 0.0;
            for (const auto& st : sqMesh.shellTriangles) {
                Vec3 pts[3];
                Eigen::Matrix<double, 9, 1> ue;
                for (int k = 0; k < 3; ++k) {
                    pts[k] = sqMesh.vertices[static_cast<size_t>(st.v[k])];
                    ue(3 * k + 0) = pts[k].x * pts[k].z;
                    ue(3 * k + 1) = -pts[k].z;
                    ue(3 * k + 2) = -pts[k].x;
                }
                accumulateShellModeCurvature(pts, st.thickness, al, ue, sumTraceSq, sumDet);
            }
            const double pTwist = plateThermoelasticParticipation(al.poissonRatio, sumTraceSq, sumDet);
            record("shell curvature p_sigma: exact bilinear twist w=xz (1+p_sigma)", 1.0, 1.0 + pTwist, 1e-6, 1e-6);

            // (b) Free square plate solver check: (1,1) twist strongly suppressed vs (2,0)+(0,2) saucer bending
            const ModalSnapshot sqSnap = SparseFemSolver::solve(sqMesh, sqSpec);
            const double f0 = sqSnap.modes.size() >= 3 ? sqSnap.modes[0].frequencyHz : 0.0;
            const double d0 = sqSnap.modes.size() >= 3 ? sqSnap.modes[0].dampingRate : 0.0;
            const double d2 = sqSnap.modes.size() >= 3 ? sqSnap.modes[2].dampingRate : 0.0;
            const double twistNoTed = computePhysicalDampingRate(
                f0, sqSpec.lengthM, sqSpec.widthM, sqSpec.thicknessM, al, true, 0.0);
            const double beamTedRate = kPi * f0 * thermoelasticLossBeam(f0, sqSpec.thicknessM, al);
            const double pEff0 = (beamTedRate > 0.0) ? ((d0 - twistNoTed) / beamTedRate) : 1.0;
            if (!(d2 > 5.0 * d0) || !(pEff0 >= -1e-6 && pEff0 < 0.30)) {
                std::printf("[FAIL] square plate twist check: d0=%.5f d2=%.5f pEff0=%.3f\n", d0, d2, pEff0);
                return 1;
            }
        }
    }

    // ----------------------------------------------------------------------------------------------
    // Stage 4 unbaffled Pade-regularized Kirchhoff-Helmholtz radiation transfer
    // ----------------------------------------------------------------------------------------------
    {
        constexpr double rhoAir = 1.21;
        constexpr double cAir = 343.0;

        // 1. Unbaffled Lamb ribbon dipole: L=2.0m, b=0.030m, f=162 Hz, on-axis R=20.0m
        {
            const double L = 2.0;
            const double b = 0.030;
            const double A = L * b;
            const MeshData ribbon = buildSpecimenPlate(L, b, 0.005, 80, 24);
            const RadiationPatchData patches = precomputeRadiationPatches(ribbon);
            const std::vector<float> vn(ribbon.vertices.size(), 1.0f);

            const double f = 162.0;
            const double omega = 2.0 * kPi * f;
            const double k = omega / cAir;
            const double R = 20.0;

            const double pExact = (rhoAir * omega * A / (4.0 * kPi * R)) *
                                  (0.25 * kPi * b) *
                                  std::sqrt(k * k + 1.0 / (R * R));
            const double pNum = std::abs(computeUnbaffledModeTransferScalar(
                ribbon, patches, vn, omega, Vec3{0.0, R, 0.0}, rhoAir, cAir));
            record("unbaffled radiation: 30mm Lamb ribbon dipole at 162 Hz",
                   pExact, pNum, 3.0, 3.0);

            // Baffled Rayleigh pressure rho0 * omega * A / (2 * pi * R) must exceed unbaffled by > 20 dB (10x)
            const double pBaffled = (rhoAir * omega * A) / (2.0 * kPi * R);
            if (!(pBaffled > 10.0 * pNum)) {
                std::printf("[FAIL] baffled / unbaffled ratio = %.3f (< 10x)\n", pBaffled / std::max(pNum, 1e-18));
                return 1;
            }

            // 2. Dipole cos(theta) directivity at 60 deg and in-plane null at 90 deg
            const double p60 = std::abs(computeUnbaffledModeTransferScalar(
                ribbon, patches, vn, omega, Vec3{0.0, 0.5 * R, 0.5 * std::sqrt(3.0) * R}, rhoAir, cAir));
            const double p90 = std::abs(computeUnbaffledModeTransferScalar(
                ribbon, patches, vn, omega, Vec3{0.0, 0.0, R}, rhoAir, cAir));
            record("unbaffled radiation: dipole cos(60 deg) directivity",
                   0.5, p60 / pNum, 0.5, 0.5);
            record("unbaffled radiation: dipole 90 deg in-plane null (1 + ratio)",
                   1.0, 1.0 + p90 / pNum, 1e-3, 1e-3);
        }

        // 3. High-frequency Rayleigh / physical-optics limit: 0.30 x 0.30 m plate at 15 kHz, R=20m
        {
            const double L = 0.30;
            const double A = L * L;
            const MeshData plate = buildSpecimenPlate(L, L, 0.005, 20, 20);
            const RadiationPatchData patches = precomputeRadiationPatches(plate);
            const std::vector<float> vn(plate.vertices.size(), 1.0f);

            const double f = 15000.0;
            const double omega = 2.0 * kPi * f;
            const double R = 20.0;
            const double pRayleigh = (rhoAir * omega * A) / (2.0 * kPi * R);
            const double pNum = std::abs(computeUnbaffledModeTransferScalar(
                plate, patches, vn, omega, Vec3{0.0, R, 0.0}, rhoAir, cAir));
            record("unbaffled radiation: 15 kHz physical-optics Rayleigh limit",
                   pRayleigh, pNum, 1.0, 1.0);
        }

        // 4. Closed SolidTet bar: L=0.40m, b=0.030m, h=0.005m, uniform v_y=1 at 162 Hz, R=5.0m
        {
            const double L = 0.40;
            const double b = 0.030;
            const double h = 0.005;
            const double A = L * b;
            const MeshData bar = buildSpecimenBar(L, b, h, 16, 2, 6);
            const RadiationPatchData patches = precomputeRadiationPatches(bar);
            const std::vector<Vec3f> uBar(bar.vertices.size(), Vec3f{0.0f, 1.0f, 0.0f});

            const double f = 162.0;
            const double omega = 2.0 * kPi * f;
            const double k = omega / cAir;
            const double R = 5.0;
            const double pExactSolid = (rhoAir * omega * A / (4.0 * kPi * R)) *
                                       (0.25 * kPi * b + h) *
                                       std::sqrt(k * k + 1.0 / (R * R));
            const double p0 = std::abs(computeUnbaffledModeTransfer(
                bar, patches, uBar, omega, Vec3{0.0, R, 0.0}, rhoAir, cAir));
            const double p60 = std::abs(computeUnbaffledModeTransfer(
                bar, patches, uBar, omega, Vec3{0.0, 0.5 * R, 0.5 * std::sqrt(3.0) * R}, rhoAir, cAir));
            record("unbaffled radiation: closed SolidTet bar (width+thickness dipole)",
                   pExactSolid, p0, 8.0, 8.0);
            record("unbaffled radiation: closed SolidTet bar cos(60 deg) directivity",
                   0.5, p60 / p0, 0.5, 0.5);
        }
    }

    printReport();
    int regressions = 0;
    for (const Row& r : g_rows) regressions += r.regression ? 1 : 0;
    if (regressions > 0) {
        std::printf("[FAIL] FEM accuracy regressed in %d case(s).\n", regressions);
        return 1;
    }
    std::printf("[PASS] FEM accuracy benchmark: no regression against the recorded caps.\n");
    return 0;
}
