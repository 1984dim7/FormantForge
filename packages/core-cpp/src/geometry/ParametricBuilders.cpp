#include "formant/geometry/ParametricBuilders.hpp"
#include <algorithm>
#include <cmath>
#include <map>

namespace ff {

namespace {

int addHexAs6Tets(MeshData& mesh, const std::array<int, 8>& c) {
    HexElementData hex;
    for (int i = 0; i < 8; ++i) hex.v[i] = c[static_cast<size_t>(i)];
    mesh.hexes.push_back(hex);
    static constexpr int kTets[6][4] = {
        {0, 1, 3, 7},
        {0, 1, 7, 5},
        {0, 4, 5, 7},
        {0, 4, 7, 6},
        {0, 2, 6, 7},
        {0, 2, 3, 7}
    };
    int added = 0;
    for (int t = 0; t < 6; ++t) {
        int a = c[kTets[t][0]];
        int b = c[kTets[t][1]];
        int d = c[kTets[t][2]];
        int e = c[kTets[t][3]];
        Vec3 ab = mesh.vertices[b] - mesh.vertices[a];
        Vec3 ad = mesh.vertices[d] - mesh.vertices[a];
        Vec3 ae = mesh.vertices[e] - mesh.vertices[a];
        double vol6 = ab.cross(ad).dot(ae);
        if (std::abs(vol6) < 1e-16) continue;
        if (vol6 < 0.0) std::swap(b, d);
        mesh.tets.push_back({{a, b, d, e}});
        added++;
    }
    return added;
}

void extractBoundaryFacesFromTets(MeshData& mesh) {
    struct FaceKey {
        int v[3];
        bool operator<(const FaceKey& o) const {
            if (v[0] != o.v[0]) return v[0] < o.v[0];
            if (v[1] != o.v[1]) return v[1] < o.v[1];
            return v[2] < o.v[2];
        }
    };
    struct FaceEntry {
        int v[3];
        int opp;
        int count = 0;
    };

    std::map<FaceKey, FaceEntry> faceMap;
    static constexpr int kFaces[4][4] = {
        {0, 2, 1, 3},
        {0, 1, 3, 2},
        {1, 2, 3, 0},
        {0, 3, 2, 1}
    };

    for (const auto& tet : mesh.tets) {
        for (int f = 0; f < 4; ++f) {
            int a = tet.v[kFaces[f][0]];
            int b = tet.v[kFaces[f][1]];
            int c = tet.v[kFaces[f][2]];
            int opp = tet.v[kFaces[f][3]];
            int s[3] = {a, b, c};
            std::sort(s, s + 3);
            FaceKey key{{s[0], s[1], s[2]}};
            auto& entry = faceMap[key];
            if (entry.count == 0) {
                entry.v[0] = a;
                entry.v[1] = b;
                entry.v[2] = c;
                entry.opp = opp;
            }
            entry.count++;
        }
    }

    mesh.surfaceTriangles.clear();
    for (const auto& kv : faceMap) {
        if (kv.second.count != 1) continue;
        int a = kv.second.v[0];
        int b = kv.second.v[1];
        int c = kv.second.v[2];
        int opp = kv.second.opp;
        Vec3 n = (mesh.vertices[b] - mesh.vertices[a]).cross(mesh.vertices[c] - mesh.vertices[a]);
        if (n.dot(mesh.vertices[opp] - mesh.vertices[a]) > 0.0) {
            std::swap(b, c);
            n = n * -1.0;
        }
        double area = 0.5 * n.norm();
        if (area > 1e-14) {
            SurfaceTriangle st;
            st.v[0] = a; st.v[1] = b; st.v[2] = c;
            st.normal = n * (0.5 / area);
            st.area = area;
            mesh.surfaceTriangles.push_back(st);
        }
    }
}

void populateUVsFromBBox(MeshData& mesh) {
    mesh.uvCoords.resize(mesh.vertices.size());
    Vec3 sz = mesh.bbox.size();
    double sx = std::max(sz.x, 1e-6);
    double szLen = std::max(sz.z, 1e-6);
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        float u = static_cast<float>((mesh.vertices[i].x - mesh.bbox.min.x) / sx);
        float v = static_cast<float>((mesh.vertices[i].z - mesh.bbox.min.z) / szLen);
        mesh.uvCoords[i] = {std::clamp(u, 0.0f, 1.0f), std::clamp(v, 0.0f, 1.0f)};
    }
}

void applyBoundaryCondition(MeshData& mesh, BoundaryCondition bc, bool bottomMountAtMinY = false) {
    mesh.pinnedVertices.assign(mesh.vertices.size(), 0);
    mesh.constrainedDofMask.assign(mesh.vertices.size(), 0);
    const Vec3 sz = mesh.bbox.size();
    const double epsX = std::max(sz.x * 0.055, 1e-4);
    const double epsY = std::max(sz.y * 0.08, 1e-4);
    const double epsZ = std::max(sz.z * 0.055, 1e-4);

    if (bc == BoundaryCondition::FreeFree) return;

    if (bc == BoundaryCondition::MarimbaNodes && mesh.topology == MeshTopologyKind::SolidTet) {
        // Real marimba bars rest on underside cords near nodal lines u=0.224 and u=0.776:
        // locate nodal x lines across all vertices (the arch undercut sits above bbox.min.y),
        // then constrain only vertical displacement u_y = 0 along the local underside row.
        const double targetLow = mesh.bbox.min.x + 0.224 * sz.x;
        const double targetHigh = mesh.bbox.min.x + 0.776 * sz.x;
        double bestXLow = targetLow;
        double bestXHigh = targetHigh;
        double bestDL = 1e9;
        double bestDH = 1e9;
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            const Vec3& p = mesh.vertices[i];
            const double dl = std::abs(p.x - targetLow);
            const double dh = std::abs(p.x - targetHigh);
            if (dl < bestDL) { bestDL = dl; bestXLow = p.x; }
            if (dh < bestDH) { bestDH = dh; bestXHigh = p.x; }
        }
        const double tolX = std::max(sz.x * 1e-4, 1e-5);
        double minYLow = 1e9;
        double minYHigh = 1e9;
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            const Vec3& p = mesh.vertices[i];
            if (std::abs(p.x - bestXLow) <= tolX) minYLow = std::min(minYLow, p.y);
            if (std::abs(p.x - bestXHigh) <= tolX) minYHigh = std::min(minYHigh, p.y);
        }
        const double tolY = std::max(sz.y * 1e-3, 1e-5);
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            const Vec3& p = mesh.vertices[i];
            if ((std::abs(p.x - bestXLow) <= tolX && p.y <= minYLow + tolY) ||
                (std::abs(p.x - bestXHigh) <= tolX && p.y <= minYHigh + tolY)) {
                mesh.constrainedDofMask[i] = 0x02;
                mesh.pinnedVertices[i] = 1;
            }
        }
        return;
    }

    const uint8_t rimMask = (bc == BoundaryCondition::PinnedEdges &&
                             mesh.topology == MeshTopologyKind::ThinShellAndRibs)
                                ? 0x01
                                : 0x07;

    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        const Vec3& p = mesh.vertices[i];
        bool pin = false;
        uint8_t mask = 0x07;
        if (bc == BoundaryCondition::ClampedRim || bc == BoundaryCondition::PinnedEdges) {
            if (std::abs(p.x - mesh.bbox.min.x) < epsX || std::abs(p.x - mesh.bbox.max.x) < epsX ||
                std::abs(p.z - mesh.bbox.min.z) < epsZ || std::abs(p.z - mesh.bbox.max.z) < epsZ) {
                pin = true;
                mask = rimMask;
            }
        } else if (bc == BoundaryCondition::MarimbaNodes) {
            double u = (p.x - mesh.bbox.min.x) / std::max(sz.x, 1e-6);
            if (std::abs(u - 0.224) < 0.032 || std::abs(u - 0.776) < 0.032) {
                pin = true;
                mask = (mesh.topology == MeshTopologyKind::ThinShellAndRibs) ? 0x01 : 0x07;
            }
        } else if (bc == BoundaryCondition::BottomMount) {
            // For revolved bell: crown at max.y; for bowls/vessels sitting on base: foot at min.y
            const double refY = bottomMountAtMinY ? mesh.bbox.min.y : mesh.bbox.max.y;
            if (std::abs(p.y - refY) < epsY * 1.1) {
                pin = true;
            }
        }
        mesh.pinnedVertices[i] = pin ? 1 : 0;
        mesh.constrainedDofMask[i] = pin ? mask : 0;
    }
}

// Ribs are glued to the plate face and act as T-beams. The flange is 10 plate thicknesses on each side of the rib, the
// usual effective width of a thin timber panel acting with a stiffener. It is a modelling choice to calibrate against
// measurements.
RibSegment makeRibSegment(int v0, int v1, const RibSpec& r, double stiffnessScale, double plateThickness) {
    RibSegment seg;
    seg.v0 = v0;
    seg.v1 = v1;
    seg.width = r.width;
    seg.height = r.height;
    seg.stiffnessScale = stiffnessScale;
    seg.plateThickness = plateThickness;
    seg.flangeWidth = r.width + 20.0 * plateThickness;
    return seg;
}

void addGridRibSegments(MeshData& mesh,
                        const std::vector<std::vector<int>>& grid,
                        int nx,
                        int nz,
                        const std::vector<RibSpec>& ribs,
                        double stiffnessScale,
                        double plateThickness) {
    for (const auto& r : ribs) {
        int i0 = std::clamp(static_cast<int>(std::round(r.uStart * nx)), 0, nx);
        int j0 = std::clamp(static_cast<int>(std::round(r.vStart * nz)), 0, nz);
        int i1 = std::clamp(static_cast<int>(std::round(r.uEnd * nx)), 0, nx);
        int j1 = std::clamp(static_cast<int>(std::round(r.vEnd * nz)), 0, nz);

        // Subdivide rib path along grid vertices so FEM couples continuously across elements
        int steps = std::max(std::abs(i1 - i0), std::abs(j1 - j0));
        if (steps < 1) continue;
        int prevV = grid[i0][j0];
        for (int s = 1; s <= steps; ++s) {
            double t = static_cast<double>(s) / steps;
            int ii = std::clamp(static_cast<int>(std::round(i0 + (i1 - i0) * t)), 0, nx);
            int jj = std::clamp(static_cast<int>(std::round(j0 + (j1 - j0) * t)), 0, nz);
            int curV = grid[ii][jj];
            if (curV != prevV) {
                mesh.ribSegments.push_back(makeRibSegment(prevV, curV, r, stiffnessScale, plateThickness));
                prevV = curV;
            }
        }
    }
}

void buildGrandOrPlateShell(const InstrumentSpec& spec, MeshData& mesh, bool grandOutline) {
    mesh.topology = MeshTopologyKind::ThinShellAndRibs;
    const int nx = std::clamp(spec.meshDensity, 8, 22);
    const int nz = std::clamp(spec.meshDensity - 2, 7, 18);
    const double L = std::max(spec.lengthM, 0.20);
    const double W = std::max(spec.widthM, 0.16);
    const double arch = spec.archHeightM;

    // Grid of vertices in X-Z plane with slight spherical/crown arch in Y
    std::vector<std::vector<int>> grid(nx + 1, std::vector<int>(nz + 1, -1));

    for (int ix = 0; ix <= nx; ++ix) {
        double u = static_cast<double>(ix) / nx;
        for (int iz = 0; iz <= nz; ++iz) {
            double v = static_cast<double>(iz) / nz;

            double x = (u - 0.5) * L;
            double zLocal = v;
            if (grandOutline) {
                // Iconic grand piano / acoustic plate S-curve waist & tail taper
                double waist = std::clamp(spec.waistCurve, 0.0, 1.0);
                double sCurve = 1.0 - waist * std::pow(u, 1.35) + (0.18 * waist) * std::sin(kPi * u * 2.0);
                sCurve = std::clamp(sCurve, 0.30, 1.05);
                zLocal = (v - 0.5) * W * sCurve + 0.12 * W * (1.0 - sCurve);
            } else {
                zLocal = (v - 0.5) * W;
            }

            // Soundboard belly crown (arch)
            double rNorm = std::hypot((u - 0.48) * 1.6, (v - 0.5) * 1.6);
            double y = arch * std::max(0.0, 1.0 - rNorm * rNorm);

            int vid = static_cast<int>(mesh.vertices.size());
            mesh.vertices.push_back({x, y, zLocal});
            mesh.uvCoords.push_back({static_cast<float>(u), static_cast<float>(v)});
            grid[ix][iz] = vid;
        }
    }

    // Optional soundhole cutout test (skip triangles inside soundhole radius)
    const bool hasHole = spec.cavity.enabled && spec.cavity.soundholeRadiusM > 0.005;
    const double holeU = spec.cavity.soundholeU;
    const double holeV = spec.cavity.soundholeV;
    const double holeR = spec.cavity.soundholeRadiusM;

    auto insideHole = [&](int v0, int v1, int v2) -> bool {
        if (!hasHole) return false;
        double cx = (mesh.vertices[v0].x + mesh.vertices[v1].x + mesh.vertices[v2].x) / 3.0;
        double cz = (mesh.vertices[v0].z + mesh.vertices[v1].z + mesh.vertices[v2].z) / 3.0;
        double hx = (holeU - 0.5) * L;
        double hz = (holeV - 0.5) * W;
        return std::hypot(cx - hx, cz - hz) < holeR;
    };

    for (int ix = 0; ix < nx; ++ix) {
        for (int iz = 0; iz < nz; ++iz) {
            int a = grid[ix][iz];
            int b = grid[ix + 1][iz];
            int c = grid[ix + 1][iz + 1];
            int d = grid[ix][iz + 1];

            auto addTri = [&](int v0, int v1, int v2) {
                if (insideHole(v0, v1, v2)) return;
                double uMid = (mesh.uvCoords[v0][0] + mesh.uvCoords[v1][0] + mesh.uvCoords[v2][0]) / 3.0;
                double vMid = (mesh.uvCoords[v0][1] + mesh.uvCoords[v1][1] + mesh.uvCoords[v2][1]) / 3.0;
                double rNormSq = std::min(1.0, ((uMid - 0.5) * (uMid - 0.5) + (vMid - 0.5) * (vMid - 0.5)) * 4.0);
                double taper = std::clamp(spec.edgeTaperRatio, 0.35, 1.2);
                double localThick = std::clamp(
                    spec.thicknessM * (1.0 + (taper - 1.0) * rNormSq),
                    0.0006, 0.06);
                mesh.shellTriangles.push_back({{v0, v1, v2}, localThick});
                Vec3 n = (mesh.vertices[v1] - mesh.vertices[v0]).cross(mesh.vertices[v2] - mesh.vertices[v0]);
                double area = 0.5 * n.norm();
                if (area > 1e-12) {
                    if (n.y < 0.0) {
                        std::swap(v1, v2);
                        n = n * -1.0;
                    }
                    SurfaceTriangle st;
                    st.v[0] = v0; st.v[1] = v1; st.v[2] = v2;
                    st.normal = n * (0.5 / area);
                    st.area = area;
                    mesh.surfaceTriangles.push_back(st);
                }
            };

            addTri(a, c, b);
            addTri(a, d, c);
        }
    }

    mesh.recomputeNormalsAndBounds();

    // Boundary pinning on soundboard rim
    mesh.pinnedVertices.assign(mesh.vertices.size(), 0);
    mesh.constrainedDofMask.assign(mesh.vertices.size(), 0);
    if (spec.boundary != BoundaryCondition::FreeFree) {
        const uint8_t rimMask = (spec.boundary == BoundaryCondition::PinnedEdges) ? 0x01 : 0x07;
        for (int ix = 0; ix <= nx; ++ix) {
            for (int iz = 0; iz <= nz; ++iz) {
                bool onRim = (ix == 0 || ix == nx || iz == 0 || iz == nz);
                if (onRim) {
                    const size_t vid = static_cast<size_t>(grid[ix][iz]);
                    mesh.pinnedVertices[vid] = 1;
                    mesh.constrainedDofMask[vid] = rimMask;
                }
            }
        }
    }

    // Add structural ribs along diagonal spruce soundboard lines
    std::vector<RibSpec> ribs = spec.ribs.empty() ? generateDefaultRibs(spec) : spec.ribs;
    addGridRibSegments(mesh, grid, nx, nz, ribs, spec.ribStiffnessScale, spec.thicknessM);

    // For RectangularPlate, keep clean thin-shell plate without grand cabinet
    if (!grandOutline) {
        if (spec.stringNetwork.enabled) {
            int count = std::clamp(spec.stringNetwork.numDisplayStrings, 1, 24);
            for (int s = 0; s < count; ++s) {
                double frac = static_cast<double>(s) / std::max(count - 1, 1);
                double uA = 0.06 + frac * 0.14;
                double vA = 0.08 + frac * 0.72;
                double uB = std::clamp(spec.stringNetwork.bridgeU + (frac - 0.5) * 0.34, 0.15, 0.90);
                double vB = std::clamp(spec.stringNetwork.bridgeV + (0.5 - frac) * 0.42, 0.12, 0.88);
                int va = grid[std::clamp(static_cast<int>(uA * nx), 0, nx)]
                             [std::clamp(static_cast<int>(vA * nz), 0, nz)];
                int vb = grid[std::clamp(static_cast<int>(uB * nx), 0, nx)]
                             [std::clamp(static_cast<int>(vB * nz), 0, nz)];
                Vec3 p0 = mesh.vertices[va] + Vec3{0.0, 0.022, 0.0};
                Vec3 p1 = mesh.vertices[vb] + Vec3{0.0, 0.018, 0.0};
                mesh.visualStrings.push_back({p0, p1, vb});
            }
        }
        return;
    }

    // ------------------------------------------------------------------
    // True 3D Concert Grand Piano Case, Bent-Wood Rim, Keybed, Iron Frame
    // Cross-Struts, Open Angled Lid + Prop Stick (all pinned structural
    // geometry; FEM continues solving solely the active spruce soundboard).
    // ------------------------------------------------------------------
    auto grandZ = [&](double u, double v) -> double {
        double waist = std::clamp(spec.waistCurve, 0.0, 1.0);
        double sCurve = 1.0 - waist * std::pow(u, 1.35) + (0.18 * waist) * std::sin(kPi * u * 2.0);
        sCurve = std::clamp(sCurve, 0.30, 1.05);
        return (v - 0.5) * W * sCurve + 0.12 * W * (1.0 - sCurve);
    };

    auto pushPinnedVert = [&](const Vec3& pt, double uCoord, double vCoord) -> int {
        int vid = static_cast<int>(mesh.vertices.size());
        mesh.vertices.push_back(pt);
        mesh.uvCoords.push_back({static_cast<float>(uCoord), static_cast<float>(vCoord)});
        mesh.pinnedVertices.push_back(1);
        return vid;
    };

    auto addTriOriented = [&](int v0, int v1, int v2, const Vec3& expectedDir) {
        Vec3 n = (mesh.vertices[v1] - mesh.vertices[v0]).cross(mesh.vertices[v2] - mesh.vertices[v0]);
        double area = 0.5 * n.norm();
        if (area <= 1e-12) return;
        if (n.dot(expectedDir) < 0.0) {
            std::swap(v1, v2);
            n = n * -1.0;
        }
        SurfaceTriangle st;
        st.v[0] = v0; st.v[1] = v1; st.v[2] = v2;
        st.normal = n * (0.5 / area);
        st.area = area;
        st.isRadiatingStructural = false;
        mesh.surfaceTriangles.push_back(st);
    };

    auto addQuadOriented = [&](int q0, int q1, int q2, int q3, const Vec3& expectedDir) {
        addTriOriented(q0, q1, q2, expectedDir);
        addTriOriented(q0, q2, q3, expectedDir);
    };

    // 1. Continuous closed perimeter loop around the soundboard (CCW in X-Z)
    struct PerimSample { int gridVid; double u; double v; };
    std::vector<PerimSample> perim;
    perim.reserve(static_cast<size_t>(2 * (nx + nz)));
    for (int ix = 0; ix <= nx; ++ix) perim.push_back({grid[ix][0], static_cast<double>(ix) / nx, 0.0});
    for (int iz = 1; iz <= nz; ++iz) perim.push_back({grid[nx][iz], 1.0, static_cast<double>(iz) / nz});
    for (int ix = nx - 1; ix >= 0; --ix) perim.push_back({grid[ix][nz], static_cast<double>(ix) / nx, 1.0});
    for (int iz = nz - 1; iz >= 1; --iz) perim.push_back({grid[0][iz], 0.0, static_cast<double>(iz) / nz});

    const double rimH = std::clamp(W * 0.068, 0.045, 0.075);
    const double rimThick = 0.028;
    const double caseBotY = -std::clamp(W * 0.21, 0.14, 0.24);
    const int nPerim = static_cast<int>(perim.size());

    std::vector<int> rInBot(nPerim), rInTop(nPerim), rOutTop(nPerim), rOutBot(nPerim);
    for (int k = 0; k < nPerim; ++k) {
        // A copy, not a reference: pushPinnedVert below grows mesh.vertices, which can reallocate it.
        const Vec3 p = mesh.vertices[static_cast<size_t>(perim[k].gridVid)];
        double dx = p.x;
        double dz = p.z;
        double rLen = std::max(1e-6, std::hypot(dx, dz));
        double ox = (dx / rLen) * rimThick;
        double oz = (dz / rLen) * rimThick;

        rInBot[k] = pushPinnedVert({p.x, p.y, p.z}, perim[k].u, perim[k].v);
        rInTop[k] = pushPinnedVert({p.x, p.y + rimH, p.z}, perim[k].u, perim[k].v);
        rOutTop[k] = pushPinnedVert({p.x + ox, p.y + rimH, p.z + oz}, perim[k].u, perim[k].v);
        rOutBot[k] = pushPinnedVert({p.x + ox, caseBotY, p.z + oz}, perim[k].u, perim[k].v);
    }

    int botCenterVid = pushPinnedVert({0.0, caseBotY, 0.0}, 0.5, 0.5);
    for (int k = 0; k < nPerim; ++k) {
        int kn = (k + 1) % nPerim;
        Vec3 midIn = (mesh.vertices[rInTop[k]] + mesh.vertices[rInTop[kn]]) * 0.5;
        Vec3 inwardDir{-midIn.x, 0.0, -midIn.z};
        Vec3 outwardDir{midIn.x, 0.0, midIn.z};

        addQuadOriented(rInBot[k], rInBot[kn], rInTop[kn], rInTop[k], inwardDir);   // Inner acoustic rim
        addQuadOriented(rInTop[k], rInTop[kn], rOutTop[kn], rOutTop[k], {0.0, 1.0, 0.0}); // Top rim lip
        addQuadOriented(rOutTop[k], rOutTop[kn], rOutBot[kn], rOutBot[k], outwardDir);    // Bent-wood outer rim
        addTriOriented(botCenterVid, rOutBot[kn], rOutBot[k], {0.0, -1.0, 0.0});          // Case floor
    }

    // 2. 3D Front Keybed + Cheek Blocks extending at the keyboard end (-X, u = 0)
    auto addBoxOut = [&](double x0, double x1, double y0, double y1, double z0, double z1, double uRef) {
        Vec3 c{(x0 + x1) * 0.5, (y0 + y1) * 0.5, (z0 + z1) * 0.5};
        int v000 = pushPinnedVert({x0, y0, z0}, uRef, 0.15);
        int v100 = pushPinnedVert({x1, y0, z0}, uRef, 0.15);
        int v110 = pushPinnedVert({x1, y1, z0}, uRef, 0.15);
        int v010 = pushPinnedVert({x0, y1, z0}, uRef, 0.15);
        int v001 = pushPinnedVert({x0, y0, z1}, uRef, 0.85);
        int v101 = pushPinnedVert({x1, y0, z1}, uRef, 0.85);
        int v111 = pushPinnedVert({x1, y1, z1}, uRef, 0.85);
        int v011 = pushPinnedVert({x0, y1, z1}, uRef, 0.85);
        auto qC = [&](int a, int b, int cIdx, int dIdx) {
            Vec3 mid = (mesh.vertices[a] + mesh.vertices[b] + mesh.vertices[cIdx] + mesh.vertices[dIdx]) * 0.25;
            addQuadOriented(a, b, cIdx, dIdx, mid - c);
        };
        qC(v010, v110, v111, v011); // +Y
        qC(v000, v001, v101, v100); // -Y
        qC(v000, v010, v011, v001); // -X
        qC(v100, v101, v111, v110); // +X
        qC(v000, v100, v110, v010); // -Z
        qC(v001, v011, v111, v101); // +Z
    };

    const double xFront = -0.5 * L - rimThick;
    const double keybedDepth = std::clamp(L * 0.21, 0.16, 0.28);
    const double zFrontHalf = 0.5 * W + rimThick;
    addBoxOut(xFront - keybedDepth, xFront, caseBotY * 0.72, -0.004, -zFrontHalf, zFrontHalf, 0.02);
    // Raised cheek arms flanking the keyboard
    addBoxOut(xFront - keybedDepth, xFront + 0.04, -0.004, rimH * 0.85, -zFrontHalf, -zFrontHalf + 0.055, 0.02);
    addBoxOut(xFront - keybedDepth, xFront + 0.04, -0.004, rimH * 0.85, zFrontHalf - 0.055, zFrontHalf, 0.02);

    // 3. 2 Cast-Iron Frame Struts spanning above the soundboard + Soundboard Bridge strip
    auto addStrut = [&](const Vec3& p0, const Vec3& p1, double halfW, double halfH) {
        Vec3 dir = (p1 - p0).normalized();
        Vec3 up{0.0, 1.0, 0.0};
        Vec3 side = dir.cross(up).normalized();
        Vec3 mid = (p0 + p1) * 0.5;
        int a0 = pushPinnedVert(p0 - side * halfW + up * halfH, 0.45, 0.45);
        int a1 = pushPinnedVert(p0 + side * halfW + up * halfH, 0.45, 0.45);
        int b0 = pushPinnedVert(p0 - side * halfW - up * halfH, 0.45, 0.45);
        int b1 = pushPinnedVert(p0 + side * halfW - up * halfH, 0.45, 0.45);
        int c0 = pushPinnedVert(p1 - side * halfW + up * halfH, 0.75, 0.55);
        int c1 = pushPinnedVert(p1 + side * halfW + up * halfH, 0.75, 0.55);
        int d0 = pushPinnedVert(p1 - side * halfW - up * halfH, 0.75, 0.55);
        int d1 = pushPinnedVert(p1 + side * halfW - up * halfH, 0.75, 0.55);
        auto qS = [&](int q0, int q1, int q2, int q3) {
            Vec3 qm = (mesh.vertices[q0] + mesh.vertices[q1] + mesh.vertices[q2] + mesh.vertices[q3]) * 0.25;
            addQuadOriented(q0, q1, q2, q3, qm - mid);
        };
        qS(a0, c0, c1, a1);
        qS(b0, b1, d1, d0);
        qS(a0, b0, d0, c0);
        qS(a1, c1, d1, b1);
        qS(a0, a1, b1, b0);
        qS(c0, d0, d1, c1);
    };
    addStrut({-0.44 * L, rimH * 0.52, -0.32 * W}, {0.42 * L, rimH * 0.48, -0.02 * W}, 0.014, 0.010);
    addStrut({-0.44 * L, rimH * 0.52,  0.04 * W}, {0.38 * L, rimH * 0.48,  0.25 * W}, 0.014, 0.010);

    // 4. 3D Open Angled Grand Lid (~34 deg hinged along bass spine v = 0) + Lid Prop Stick
    const int lnx = 10;
    const int lnz = 8;
    const double lidAngle = 34.0 * (kPi / 180.0);
    const double cosL = std::cos(lidAngle);
    const double sinL = std::sin(lidAngle);
    const double lidThick = 0.015;
    std::vector<std::vector<int>> lidTop(lnx + 1, std::vector<int>(lnz + 1));
    std::vector<std::vector<int>> lidBot(lnx + 1, std::vector<int>(lnz + 1));
    for (int ix = 0; ix <= lnx; ++ix) {
        double u = static_cast<double>(ix) / lnx;
        double x = (u - 0.5) * (L + rimThick * 1.4);
        double zHinge = grandZ(u, 0.0) - rimThick * 0.7;
        for (int iz = 0; iz <= lnz; ++iz) {
            double v = static_cast<double>(iz) / lnz;
            double zFlat = grandZ(u, v) + ((v - 0.5) * rimThick * 1.4);
            double span = std::max(0.0, zFlat - zHinge);
            double yBase = rimH + arch * 0.4 + 0.008;
            double zTilted = zHinge + span * cosL;
            double yTilted = yBase + span * sinL;
            Vec3 nLid{0.0, cosL, -sinL};
            lidBot[ix][iz] = pushPinnedVert({x, yTilted, zTilted}, u, v);
            lidTop[ix][iz] = pushPinnedVert({x, yTilted + nLid.y * lidThick, zTilted + nLid.z * lidThick}, u, v);
        }
    }
    Vec3 lidUp{0.0, cosL, -sinL};
    Vec3 lidDown{0.0, -cosL, sinL};
    for (int ix = 0; ix < lnx; ++ix) {
        for (int iz = 0; iz < lnz; ++iz) {
            addQuadOriented(lidTop[ix][iz], lidTop[ix + 1][iz], lidTop[ix + 1][iz + 1], lidTop[ix][iz + 1], lidUp);
            addQuadOriented(lidBot[ix][iz], lidBot[ix][iz + 1], lidBot[ix + 1][iz + 1], lidBot[ix + 1][iz], lidDown);
        }
    }
    // Lid perimeter rim caps
    for (int ix = 0; ix < lnx; ++ix) {
        addQuadOriented(lidBot[ix][0], lidBot[ix + 1][0], lidTop[ix + 1][0], lidTop[ix][0], {0.0, 0.0, -1.0});
        addQuadOriented(lidBot[ix][lnz], lidTop[ix][lnz], lidTop[ix + 1][lnz], lidBot[ix + 1][lnz], {0.0, 0.4, 0.9});
    }
    for (int iz = 0; iz < lnz; ++iz) {
        addQuadOriented(lidBot[0][iz], lidTop[0][iz], lidTop[0][iz + 1], lidBot[0][iz + 1], {-1.0, 0.0, 0.0});
        addQuadOriented(lidBot[lnx][iz], lidBot[lnx][iz + 1], lidTop[lnx][iz + 1], lidTop[lnx][iz], {1.0, 0.0, 0.0});
    }
    // Lid prop stick holding the raised treble edge
    // Copies: addStrut appends to mesh.vertices, which can reallocate it under a reference.
    const Vec3 propBaseSrc = mesh.vertices[grid[static_cast<int>(0.42 * nx)][nz]];
    const Vec3 propTopSrc = mesh.vertices[lidBot[static_cast<int>(0.42 * lnx)][lnz]];
    addStrut({propBaseSrc.x, rimH * 0.95, propBaseSrc.z}, propTopSrc, 0.008, 0.008);

    // 5. Overstrung Piano String Fan spanning from front pinblock across bridge to curved tail
    if (spec.stringNetwork.enabled) {
        int count = std::clamp(spec.stringNetwork.numDisplayStrings, 1, 24);
        for (int s = 0; s < count; ++s) {
            double frac = static_cast<double>(s) / std::max(count - 1, 1);
            double uA = 0.05;
            double vA = 0.08 + frac * 0.80;
            double uB = std::clamp(0.88 - frac * 0.48, 0.34, 0.92);
            double vB = std::clamp(0.16 + frac * 0.72, 0.12, 0.90);

            int va = grid[std::clamp(static_cast<int>(uA * nx), 0, nx)]
                         [std::clamp(static_cast<int>(vA * nz), 0, nz)];
            int vb = grid[std::clamp(static_cast<int>(uB * nx), 0, nx)]
                         [std::clamp(static_cast<int>(vB * nz), 0, nz)];
            int vBridge = grid[std::clamp(static_cast<int>(spec.stringNetwork.bridgeU * nx), 0, nx)]
                              [std::clamp(static_cast<int>(vB * nz), 0, nz)];
            Vec3 p0 = mesh.vertices[va] + Vec3{0.0, 0.024, 0.0};
            Vec3 p1 = mesh.vertices[vb] + Vec3{0.0, 0.022, 0.0};
            mesh.visualStrings.push_back({p0, p1, vBridge});
        }
    }

    mesh.recomputeNormalsAndBounds();
}

void buildRevolvedBell(const InstrumentSpec& spec, MeshData& mesh) {
    mesh.topology = MeshTopologyKind::SolidTet;
    const double H = std::max(spec.lengthM, 0.12);
    const double R = std::max(spec.widthM * 0.5, 0.06);
    const double wall = std::clamp(spec.thicknessM, 0.005, R * 0.32);
    // Bricks converge with the circumferential divisions (error ~ 1/nTheta^2): 36 keep the first eight modes of a bell
    // within about 2% of the converged solution.
    const int nTheta = std::clamp(2 * spec.meshDensity + 8, 24, 48);
    const int nProfile = 10;

    auto vid = [&](int it, int ip, int ir) {
        int tw = ((it % nTheta) + nTheta) % nTheta;
        return (tw * (nProfile + 1) + ip) * 2 + ir;
    };

    mesh.vertices.resize(static_cast<size_t>(nTheta) * (nProfile + 1) * 2);
    for (int it = 0; it < nTheta; ++it) {
        double theta = kTwoPi * static_cast<double>(it) / nTheta;
        double ct = std::cos(theta);
        double st = std::sin(theta);
        for (int ip = 0; ip <= nProfile; ++ip) {
            double s = static_cast<double>(ip) / nProfile; // 0 = lip (bottom), 1 = crown (top)
            // Classic exponential-flared bell profile
            double rOuter = R * (0.34 + 0.66 * std::pow(1.0 - s, 1.45));
            double rInner = std::max(0.015, rOuter - wall * (0.75 + 0.55 * (1.0 - s)));
            double y = (s - 0.5) * H;
            mesh.vertices[vid(it, ip, 0)] = {rInner * ct, y, rInner * st};
            mesh.vertices[vid(it, ip, 1)] = {rOuter * ct, y, rOuter * st};
        }
    }

    for (int it = 0; it < nTheta; ++it) {
        for (int ip = 0; ip < nProfile; ++ip) {
            std::array<int, 8> c = {
                vid(it, ip, 0),     vid(it + 1, ip, 0),
                vid(it, ip + 1, 0), vid(it + 1, ip + 1, 0),
                vid(it, ip, 1),     vid(it + 1, ip, 1),
                vid(it, ip + 1, 1), vid(it + 1, ip + 1, 1)
            };
            addHexAs6Tets(mesh, c);
        }
    }

    extractBoundaryFacesFromTets(mesh);
    mesh.recomputeNormalsAndBounds();
    // Cylindrical UV mapping: u = circumferential angle [0, 1), v = vertical height (0 = lip, 1 = crown)
    mesh.uvCoords.resize(mesh.vertices.size());
    for (int it = 0; it < nTheta; ++it) {
        const float u = static_cast<float>(it) / static_cast<float>(nTheta);
        for (int ip = 0; ip <= nProfile; ++ip) {
            const float v = static_cast<float>(ip) / static_cast<float>(nProfile);
            mesh.uvCoords[static_cast<size_t>(vid(it, ip, 0))] = {u, v};
            mesh.uvCoords[static_cast<size_t>(vid(it, ip, 1))] = {u, v};
        }
    }
    applyBoundaryCondition(mesh, spec.boundary);

    // For tall cathedral bells (not flat bowls/drums), add a pinned rounded crown dome + apex
    if (spec.latheRadii.empty() && H >= R * 1.45) {
        const double rCrown = R * 0.34;
        const double yCrown = 0.5 * H;
        const double yApex = yCrown + 0.055 * H;
        std::vector<int> outerRing(nTheta), midRing(nTheta);
        int apexIdx = static_cast<int>(mesh.vertices.size());
        mesh.vertices.push_back({0.0, yApex, 0.0});
        mesh.uvCoords.push_back({0.5f, 1.0f});
        mesh.pinnedVertices.push_back(1);

        for (int it = 0; it < nTheta; ++it) {
            double theta = kTwoPi * static_cast<double>(it) / nTheta;
            double ct = std::cos(theta);
            double st = std::sin(theta);
            outerRing[static_cast<size_t>(it)] = vid(it, nProfile, 1);

            int mIdx = static_cast<int>(mesh.vertices.size());
            double rMid = rCrown * 0.54;
            double yMid = yCrown + 0.036 * H;
            mesh.vertices.push_back({rMid * ct, yMid, rMid * st});
            mesh.uvCoords.push_back({static_cast<float>(it) / static_cast<float>(nTheta), 1.0f});
            mesh.pinnedVertices.push_back(1);
            midRing[static_cast<size_t>(it)] = mIdx;
        }

        auto addCapTri = [&](int a, int b, int c) {
            Vec3 n = (mesh.vertices[b] - mesh.vertices[a]).cross(mesh.vertices[c] - mesh.vertices[a]);
            double area = 0.5 * n.norm();
            if (area <= 1e-12) return;
            if (n.y < 0.0) {
                std::swap(b, c);
                n = n * -1.0;
            }
            SurfaceTriangle tri;
            tri.v[0] = a;
            tri.v[1] = b;
            tri.v[2] = c;
            tri.normal = n * (0.5 / area);
            tri.area = area;
            mesh.surfaceTriangles.push_back(tri);
        };

        for (int it = 0; it < nTheta; ++it) {
            int nextIt = (it + 1) % nTheta;
            int o0 = outerRing[static_cast<size_t>(it)];
            int o1 = outerRing[static_cast<size_t>(nextIt)];
            int m0 = midRing[static_cast<size_t>(it)];
            int m1 = midRing[static_cast<size_t>(nextIt)];
            addCapTri(o0, o1, m1);
            addCapTri(o0, m1, m0);
            addCapTri(m0, m1, apexIdx);
        }
        mesh.recomputeNormalsAndBounds();
    }
}

void buildLatheBody(const InstrumentSpec& spec, MeshData& mesh) {
    mesh.topology = MeshTopologyKind::SolidTet;
    const double H = std::max(spec.lengthM, 0.04);
    const double R = std::max(spec.widthM * 0.5, 0.035);
    const double wall = std::clamp(spec.thicknessM, 0.0020, R * 0.35);
    const int nTheta = std::clamp(2 * spec.meshDensity + 6, 24, 36);
    const int nProfile = 14;

    static const double kDefaultBowl[15] = {
        0.42, 0.54, 0.65, 0.74, 0.82, 0.88, 0.93, 0.96, 0.98, 1.0, 1.0, 0.99, 0.98, 0.97, 0.96
    };
    auto sampleProfile = [&](double s) -> double {
        double clampedS = std::clamp(s, 0.0, 1.0);
        if (spec.latheRadii.empty()) {
            double idxF = clampedS * 14.0;
            int i0 = std::min(13, static_cast<int>(std::floor(idxF)));
            double frac = idxF - i0;
            return kDefaultBowl[i0] * (1.0 - frac) + kDefaultBowl[i0 + 1] * frac;
        }
        if (spec.latheRadii.size() == 1) return std::clamp(spec.latheRadii[0], 0.05, 1.0);
        double idxF = clampedS * static_cast<double>(spec.latheRadii.size() - 1);
        size_t i0 = std::min(spec.latheRadii.size() - 2, static_cast<size_t>(std::floor(idxF)));
        double frac = idxF - static_cast<double>(i0);
        return std::clamp(spec.latheRadii[i0] * (1.0 - frac) + spec.latheRadii[i0 + 1] * frac, 0.05, 1.0);
    };

    const double rStart = sampleProfile(0.0);
    const double rEnd = sampleProfile(1.0);
    const bool closeBottom = (spec.latheOpenAngleRad <= 0.01) && (rEnd >= 0.40) && (rStart >= 0.25);
    const bool closeTopApex = (spec.latheOpenAngleRad <= 0.01) && (rEnd < 0.25);

    auto vid = [&](int it, int ip, int ir) {
        int tw = ((it % nTheta) + nTheta) % nTheta;
        return (tw * (nProfile + 1) + ip) * 2 + ir;
    };

    mesh.vertices.resize(static_cast<size_t>(nTheta) * (nProfile + 1) * 2);
    for (int it = 0; it < nTheta; ++it) {
        double theta = kTwoPi * static_cast<double>(it) / nTheta;
        double ct = std::cos(theta);
        double st = std::sin(theta);
        for (int ip = 0; ip <= nProfile; ++ip) {
            double s = static_cast<double>(ip) / nProfile;
            double rOuter = std::max(0.0055, R * sampleProfile(s));
            double rInner = std::max(0.0022, rOuter - wall);
            double y = (s - 0.5) * H;
            mesh.vertices[vid(it, ip, 0)] = {rInner * ct, y, rInner * st};
            mesh.vertices[vid(it, ip, 1)] = {rOuter * ct, y, rOuter * st};
        }
    }

    for (int it = 0; it < nTheta; ++it) {
        for (int ip = 0; ip < nProfile; ++ip) {
            std::array<int, 8> c = {
                vid(it, ip, 0),     vid(it + 1, ip, 0),
                vid(it, ip + 1, 0), vid(it + 1, ip + 1, 0),
                vid(it, ip, 1),     vid(it + 1, ip, 1),
                vid(it, ip + 1, 1), vid(it + 1, ip + 1, 1)
            };
            addHexAs6Tets(mesh, c);
        }
    }

    if (closeBottom) {
        const double y0 = -0.5 * H;
        const double y1 = (1.0 / nProfile - 0.5) * H;
        const double rBaseInner = std::max(0.0022, std::max(0.0055, R * sampleProfile(0.0)) - wall);
        const double rTopInner = std::max(0.0022, std::max(0.0055, R * sampleProfile(1.0 / nProfile)) - wall);
        if (rBaseInner > 0.008 && rTopInner > 0.008) {
            const int baseOff = static_cast<int>(mesh.vertices.size());
            auto fvid = [&](int it, int ip, int rRing) {
                int tw = ((it % nTheta) + nTheta) % nTheta;
                return baseOff + (tw * 2 + ip) * 2 + rRing;
            };
            mesh.vertices.resize(static_cast<size_t>(baseOff + nTheta * 4));
            for (int it = 0; it < nTheta; ++it) {
                double theta = kTwoPi * static_cast<double>(it) / nTheta;
                double ct = std::cos(theta);
                double st = std::sin(theta);
                double rMid0 = rBaseInner * 0.52;
                double rMid1 = rTopInner * 0.52;
                mesh.vertices[fvid(it, 0, 0)] = {0.0025 * ct, y0, 0.0025 * st};
                mesh.vertices[fvid(it, 1, 0)] = {0.0025 * ct, y1, 0.0025 * st};
                mesh.vertices[fvid(it, 0, 1)] = {rMid0 * ct, y0, rMid0 * st};
                mesh.vertices[fvid(it, 1, 1)] = {rMid1 * ct, y1, rMid1 * st};
            }
            for (int it = 0; it < nTheta; ++it) {
                std::array<int, 8> c1 = {
                    fvid(it, 0, 0), fvid(it + 1, 0, 0),
                    fvid(it, 1, 0), fvid(it + 1, 1, 0),
                    fvid(it, 0, 1), fvid(it + 1, 0, 1),
                    fvid(it, 1, 1), fvid(it + 1, 1, 1)
                };
                addHexAs6Tets(mesh, c1);
                std::array<int, 8> c2 = {
                    fvid(it, 0, 1), fvid(it + 1, 0, 1),
                    fvid(it, 1, 1), fvid(it + 1, 1, 1),
                    vid(it, 0, 0),  vid(it + 1, 0, 0),
                    vid(it, 1, 0),  vid(it + 1, 1, 0)
                };
                addHexAs6Tets(mesh, c2);
            }
        }
    }

    extractBoundaryFacesFromTets(mesh);
    mesh.recomputeNormalsAndBounds();
    mesh.uvCoords.resize(mesh.vertices.size());
    const double minY = mesh.bbox.min.y;
    const double spanY = std::max(mesh.bbox.max.y - minY, 1e-6);
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        double th = std::atan2(mesh.vertices[i].z, mesh.vertices[i].x);
        if (th < 0.0) th += kTwoPi;
        mesh.uvCoords[i] = {
            static_cast<float>(th / kTwoPi),
            static_cast<float>(std::clamp((mesh.vertices[i].y - minY) / spanY, 0.0, 1.0))
        };
    }
    const bool bottomFootBowl = (closeBottom || rEnd >= rStart * 1.05);
    applyBoundaryCondition(mesh, spec.boundary, bottomFootBowl);

    if (closeTopApex) {
        const double yApex = 0.5 * H + 0.04 * H;
        int apexIdx = static_cast<int>(mesh.vertices.size());
        mesh.vertices.push_back({0.0, yApex, 0.0});
        mesh.uvCoords.push_back({0.5f, 1.0f});
        mesh.pinnedVertices.push_back(1);
        for (int it = 0; it < nTheta; ++it) {
            int o0 = vid(it, nProfile, 1);
            int o1 = vid(it + 1, nProfile, 1);
            Vec3 n = (mesh.vertices[o1] - mesh.vertices[o0]).cross(mesh.vertices[apexIdx] - mesh.vertices[o0]);
            double area = 0.5 * n.norm();
            if (area > 1e-12) {
                int a = o0, b = o1, c = apexIdx;
                if (n.y < 0.0) {
                    std::swap(b, c);
                    n = n * -1.0;
                }
                SurfaceTriangle tri;
                tri.v[0] = a; tri.v[1] = b; tri.v[2] = c;
                tri.normal = n * (0.5 / area);
                tri.area = area;
                mesh.surfaceTriangles.push_back(tri);
            }
        }
        mesh.recomputeNormalsAndBounds();
    }
}

void buildArchMarimbaBar(const InstrumentSpec& spec, MeshData& mesh) {
    mesh.topology = MeshTopologyKind::SolidTet;
    const double L = std::max(spec.lengthM, 0.14);
    const double W = std::max(spec.widthM, 0.03);
    const double T = std::max(spec.thicknessM, 0.008);
    const double undercut = std::clamp(spec.undercutDepth, 0.0, 0.72);

    const int nx = std::clamp(spec.meshDensity + 4, 12, 24);
    const int ny = 2;
    const int nz = 3;

    auto vid = [&](int ix, int iy, int iz) {
        return (ix * (ny + 1) + iy) * (nz + 1) + iz;
    };
    mesh.vertices.resize(static_cast<size_t>((nx + 1) * (ny + 1) * (nz + 1)));

    for (int ix = 0; ix <= nx; ++ix) {
        double u = static_cast<double>(ix) / nx;
        double x = (u - 0.5) * L;
        double archSpan = std::max(0.0, 1.0 - std::pow((u - 0.5) / 0.36, 2.0));
        double baseLocalT = T * (1.0 - undercut * archSpan);
        for (int iy = 0; iy <= ny; ++iy) {
            double v = static_cast<double>(iy) / ny;
            for (int iz = 0; iz <= nz; ++iz) {
                double w = static_cast<double>(iz) / nz;
                double z = (w - 0.5) * W;
                double y = (T * 0.5) - (1.0 - v) * baseLocalT;
                mesh.vertices[vid(ix, iy, iz)] = {x, y, z};
            }
        }
    }

    for (int ix = 0; ix < nx; ++ix) {
        for (int iy = 0; iy < ny; ++iy) {
            for (int iz = 0; iz < nz; ++iz) {
                std::array<int, 8> c = {
                    vid(ix, iy, iz),     vid(ix + 1, iy, iz),
                    vid(ix, iy + 1, iz), vid(ix + 1, iy + 1, iz),
                    vid(ix, iy, iz + 1), vid(ix + 1, iy, iz + 1),
                    vid(ix, iy + 1, iz + 1), vid(ix + 1, iy + 1, iz + 1)
                };
                addHexAs6Tets(mesh, c);
            }
        }
    }

    extractBoundaryFacesFromTets(mesh);
    mesh.recomputeNormalsAndBounds();
    populateUVsFromBBox(mesh);
    applyBoundaryCondition(mesh, spec.boundary);
}

void buildHollowBox(const InstrumentSpec& spec, MeshData& mesh) {
    mesh.topology = MeshTopologyKind::SolidTet;
    const double L = std::max(spec.lengthM, 0.16);
    const double W = std::max(spec.widthM, 0.12);
    const double H = std::max(spec.thicknessM * 8.0, 0.08);
    const int nx = 7, ny = 4, nz = 6;

    std::map<std::array<int, 3>, int> vMap;
    auto getVert = [&](int ix, int iy, int iz) -> int {
        std::array<int, 3> key{ix, iy, iz};
        auto it = vMap.find(key);
        if (it != vMap.end()) return it->second;
        int id = static_cast<int>(mesh.vertices.size());
        double x = (static_cast<double>(ix) / nx - 0.5) * L;
        double y = (static_cast<double>(iy) / ny - 0.5) * H;
        double z = (static_cast<double>(iz) / nz - 0.5) * W;
        mesh.vertices.push_back({x, y, z});
        vMap[key] = id;
        return id;
    };

    for (int ix = 0; ix < nx; ++ix) {
        for (int iy = 0; iy < ny; ++iy) {
            for (int iz = 0; iz < nz; ++iz) {
                bool onShell = (ix == 0 || ix == nx - 1 || iy == 0 || iy == ny - 1 || iz == 0 || iz == nz - 1);
                if (!onShell) continue;
                if (iy == ny - 1 && ix == nx / 2 && iz == nz / 2) continue; // Soundhole
                std::array<int, 8> c = {
                    getVert(ix, iy, iz),     getVert(ix + 1, iy, iz),
                    getVert(ix, iy + 1, iz), getVert(ix + 1, iy + 1, iz),
                    getVert(ix, iy, iz + 1), getVert(ix + 1, iy, iz + 1),
                    getVert(ix, iy + 1, iz + 1), getVert(ix + 1, iy + 1, iz + 1)
                };
                addHexAs6Tets(mesh, c);
            }
        }
    }

    extractBoundaryFacesFromTets(mesh);
    mesh.recomputeNormalsAndBounds();
    populateUVsFromBBox(mesh);
    applyBoundaryCondition(mesh, spec.boundary);
}

void buildTubularBore(const InstrumentSpec& spec, MeshData& mesh) {
    mesh.topology = MeshTopologyKind::SolidTet;
    const double L = std::max(spec.lengthM, 0.16);
    const double rOuter = std::max(spec.widthM * 0.5, 0.008);
    const double wall = std::clamp(spec.thicknessM, 0.0018, rOuter * 0.55);
    const double rInner = std::max(rOuter - wall, rOuter * 0.25);
    const double flare = std::clamp(spec.undercutDepth, 0.0, 0.65); // Conical taper / bell flare

    // 24 x 24 bricks keep the first six modes of the tube within about 2% of the converged solution. The cap is
    // deliberate: every hole is one brick long, so a finer mesh would shrink the holes and change the instrument.
    // Embouchure and tone holes sit at fixed fractions of the length, so the mesh does not move them.
    const int nTheta = std::clamp(spec.meshDensity + 10, 20, 24);
    const int nLen = std::clamp(spec.meshDensity + 10, 22, 24);
    const int holeIndex[4] = {static_cast<int>(std::lround(nLen * 2.0 / 14.0)), static_cast<int>(std::lround(nLen * 7.0 / 14.0)),
                              static_cast<int>(std::lround(nLen * 9.0 / 14.0)), static_cast<int>(std::lround(nLen * 10.0 / 14.0))};

    auto vid = [&](int it, int il, int ir) {
        int tw = ((it % nTheta) + nTheta) % nTheta;
        return (tw * (nLen + 1) + il) * 2 + ir;
    };

    mesh.vertices.resize(static_cast<size_t>(nTheta) * (nLen + 1) * 2);
    for (int it = 0; it < nTheta; ++it) {
        double theta = kTwoPi * static_cast<double>(it) / nTheta;
        double ct = std::cos(theta);
        double st = std::sin(theta);
        for (int il = 0; il <= nLen; ++il) {
            double u = static_cast<double>(il) / nLen;
            double x = (u - 0.5) * L;
            double rScale = 1.0 + flare * std::pow(u, 2.2);
            double ro = rOuter * rScale;
            double ri = rInner * rScale;
            mesh.vertices[vid(it, il, 0)] = {x, ri * st, ri * ct};
            mesh.vertices[vid(it, il, 1)] = {x, ro * st, ro * ct};
        }
    }

    // Carve embouchure hole (near u=0.14) and 4 toneholes along top line (sin(theta) > 0.8)
    for (int it = 0; it < nTheta; ++it) {
        double thetaMid = kTwoPi * (static_cast<double>(it) + 0.5) / nTheta;
        bool topStrip = (std::sin(thetaMid) > 0.82);
        for (int il = 0; il < nLen; ++il) {
            if (topStrip && (il == holeIndex[0] || il == holeIndex[1] || il == holeIndex[2] || il == holeIndex[3])) {
                continue;
            }
            std::array<int, 8> c = {
                vid(it, il, 0),     vid(it + 1, il, 0),
                vid(it, il + 1, 0), vid(it + 1, il + 1, 0),
                vid(it, il, 1),     vid(it + 1, il, 1),
                vid(it, il + 1, 1), vid(it + 1, il + 1, 1)
            };
            addHexAs6Tets(mesh, c);
        }
    }

    extractBoundaryFacesFromTets(mesh);
    mesh.recomputeNormalsAndBounds();
    populateUVsFromBBox(mesh);

    // Pin nodal mounting rings near headjoint & footjoint unless FreeFree
    mesh.pinnedVertices.assign(mesh.vertices.size(), 0);
    if (spec.boundary != BoundaryCondition::FreeFree) {
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            double u = mesh.uvCoords[i][0];
            if (u < 0.04 || u > 0.96) {
                mesh.pinnedVertices[i] = 1;
            }
        }
    }
}

void finalizeShellBoundaryAndOrphans(MeshData& mesh,
                                     const std::vector<std::vector<int>>& grid,
                                     int nx,
                                     int nz,
                                     BoundaryCondition bc) {
    std::vector<uint8_t> used(mesh.vertices.size(), 0);
    for (const auto& tri : mesh.shellTriangles) {
        used[static_cast<size_t>(tri.v[0])] = 1;
        used[static_cast<size_t>(tri.v[1])] = 1;
        used[static_cast<size_t>(tri.v[2])] = 1;
    }

    // Remove any rib segment touching a vertex that was completely cut out by a soundhole/f-hole
    mesh.ribSegments.erase(
        std::remove_if(mesh.ribSegments.begin(), mesh.ribSegments.end(),
                       [&](const RibSegment& r) {
                           return !used[static_cast<size_t>(r.v0)] || !used[static_cast<size_t>(r.v1)];
                       }),
        mesh.ribSegments.end());

    mesh.pinnedVertices.assign(mesh.vertices.size(), 0);
    mesh.constrainedDofMask.assign(mesh.vertices.size(), 0);
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        if (!used[i]) {
            mesh.pinnedVertices[i] = 1;
            mesh.constrainedDofMask[i] = 0x07;
        }
    }

    if (bc != BoundaryCondition::FreeFree) {
        const uint8_t rimMask = (bc == BoundaryCondition::PinnedEdges) ? 0x01 : 0x07;
        for (int ix = 0; ix <= nx; ++ix) {
            for (int iz = 0; iz <= nz; ++iz) {
                if (ix == 0 || ix == nx || iz == 0 || iz == nz) {
                    const size_t vid = static_cast<size_t>(grid[ix][iz]);
                    mesh.pinnedVertices[vid] = 1;
                    mesh.constrainedDofMask[vid] = rimMask;
                }
            }
        }
    }
}

void buildAcousticGuitarBody(const InstrumentSpec& spec, MeshData& mesh) {
    mesh.topology = MeshTopologyKind::ThinShellAndRibs;
    const int nx = std::clamp(spec.meshDensity + 14, 28, 34);
    const int nz = std::clamp(spec.meshDensity + 10, 20, 26);
    const double L = std::max(spec.lengthM, 0.25);
    const double W = std::max(spec.widthM, 0.20);
    const double arch = spec.archHeightM;
    const double waist = std::clamp(spec.waistCurve, 0.0, 1.0);
    // Physical dreadnought/orchestra body depth [m] derived from cavity volume (~0.09 - 0.12 m)
    const double bodyDepth = std::clamp(
        spec.cavity.cavityVolumeM3 / std::max(0.06, L * W * 0.72),
        0.075,
        0.135);
    const double halfD = bodyDepth * 0.5;

    // Smooth OM/Dreadnought acoustic guitar half-width profile with plump rounded bouts & smooth S-waist.
    auto guitarHalfWidthRatio = [&](double u) -> double {
        u = std::clamp(u, 0.0, 1.0);
        struct Pt { double u; double w; };
        const double waistW = 0.68 - 0.16 * waist;
        const Pt pts[] = {
            {0.00, 0.18},
            {0.03, 0.54},
            {0.09, 0.80},
            {0.18, 0.96},
            {0.27, 1.00},
            {0.39, 0.90},
            {0.50, waistW + 0.06},
            {0.58, waistW},
            {0.68, 0.71},
            {0.79, 0.785},
            {0.89, 0.72},
            {0.96, 0.50},
            {1.00, 0.18}
        };
        constexpr int kPts = static_cast<int>(sizeof(pts) / sizeof(pts[0]));
        int seg = 0;
        while (seg + 1 < kPts - 1 && u > pts[seg + 1].u) ++seg;
        const int i0 = std::max(0, seg - 1);
        const int i1 = seg;
        const int i2 = std::min(kPts - 1, seg + 1);
        const int i3 = std::min(kPts - 1, seg + 2);
        const double denom = std::max(1e-6, pts[i2].u - pts[i1].u);
        const double t = std::clamp((u - pts[i1].u) / denom, 0.0, 1.0);
        const double t2 = t * t;
        const double t3 = t2 * t;
        const double catmull = 0.5 * (
            (2.0 * pts[i1].w) +
            (-pts[i0].w + pts[i2].w) * t +
            (2.0 * pts[i0].w - 5.0 * pts[i1].w + 4.0 * pts[i2].w - pts[i3].w) * t2 +
            (-pts[i0].w + 3.0 * pts[i1].w - 3.0 * pts[i2].w + pts[i3].w) * t3);
        return std::clamp(catmull, 0.14, 1.02);
    };

    auto boutLocalWidth = [&](double u) -> double {
        return W * guitarHalfWidthRatio(u);
    };

    // Subtle longitudinal cap curvature near u=0 and u=1 so tail/neck rims curve cleanly like a real bout.
    auto guitarXAt = [&](double u, double v) -> double {
        const double dv = 2.0 * (v - 0.5); // -1..+1
        const double dv2 = dv * dv;
        const double tailCap = std::max(0.0, 1.0 - u / 0.18);
        const double headCap = std::max(0.0, (u - 0.82) / 0.18);
        const double bow = (0.032 * tailCap * tailCap - 0.028 * headCap * headCap) * dv2 * L;
        return (u - 0.5) * L + bow;
    };

    // Uniform longitudinal parameter u so grid-based X-bracing & bridge coordinates align cleanly
    std::vector<double> uCol(static_cast<size_t>(nx + 1));
    for (int ix = 0; ix <= nx; ++ix) {
        uCol[static_cast<size_t>(ix)] = static_cast<double>(ix) / nx;
    }

    // 1. Active Top Plate FEM Shell (seated at y = +halfD)
    std::vector<std::vector<int>> grid(nx + 1, std::vector<int>(nz + 1, -1));
    for (int ix = 0; ix <= nx; ++ix) {
        double u = uCol[static_cast<size_t>(ix)];
        double localW = boutLocalWidth(u);
        for (int iz = 0; iz <= nz; ++iz) {
            double v = static_cast<double>(iz) / nz;
            double x = guitarXAt(u, v);
            double z = (v - 0.5) * localW;
            double rNorm = std::hypot((u - 0.46) * 1.65, (v - 0.5) * 1.65);
            double y = halfD + arch * std::max(0.0, 1.0 - rNorm * rNorm);

            int vid = static_cast<int>(mesh.vertices.size());
            mesh.vertices.push_back({x, y, z});
            mesh.uvCoords.push_back({static_cast<float>(u), static_cast<float>(v)});
            grid[ix][iz] = vid;
        }
    }

    const bool hasHole = spec.cavity.enabled && spec.cavity.soundholeRadiusM > 0.005;
    const double holeU = (spec.cavity.soundholeU > 0.05 && spec.cavity.soundholeU < 0.95) ? spec.cavity.soundholeU : 0.65;
    const double holeV = (spec.cavity.soundholeV > 0.10 && spec.cavity.soundholeV < 0.90) ? spec.cavity.soundholeV : 0.50;
    const double holeR = std::min(spec.cavity.soundholeRadiusM, W * 0.18);
    const double hx = (holeU - 0.5) * L;
    const double hz = (holeV - 0.5) * boutLocalWidth(holeU);

    auto addTopShellTri = [&](int v0, int v1, int v2) {
        double uMid = (mesh.uvCoords[v0][0] + mesh.uvCoords[v1][0] + mesh.uvCoords[v2][0]) / 3.0;
        double vMid = (mesh.uvCoords[v0][1] + mesh.uvCoords[v1][1] + mesh.uvCoords[v2][1]) / 3.0;
        double rNormSq = std::min(1.0, ((uMid - 0.5) * (uMid - 0.5) + (vMid - 0.5) * (vMid - 0.5)) * 4.0);
        double taper = std::clamp(spec.edgeTaperRatio, 0.35, 1.2);
        double localThick = std::clamp(
            spec.thicknessM * (1.0 + (taper - 1.0) * rNormSq),
            0.0006, 0.06);
        Vec3 n = (mesh.vertices[v1] - mesh.vertices[v0]).cross(mesh.vertices[v2] - mesh.vertices[v0]);
        double area = 0.5 * n.norm();
        if (area <= 1e-11) return;
        if (n.y < 0.0) {
            std::swap(v1, v2);
            n = n * -1.0;
        }
        mesh.shellTriangles.push_back({{v0, v1, v2}, localThick});
        SurfaceTriangle st;
        st.v[0] = v0; st.v[1] = v1; st.v[2] = v2;
        st.normal = n * (0.5 / area);
        st.area = area;
        mesh.surfaceTriangles.push_back(st);
    };

    std::vector<std::vector<uint8_t>> quadCut(nx, std::vector<uint8_t>(nz, 0));
    if (hasHole) {
        const double clearR = holeR * 1.18;
        for (int ix = 1; ix < nx - 1; ++ix) {
            for (int iz = 1; iz < nz - 1; ++iz) {
                int ids[4] = {grid[ix][iz], grid[ix + 1][iz], grid[ix + 1][iz + 1], grid[ix][iz + 1]};
                bool hit = false;
                for (int k = 0; k < 4; ++k) {
                    double d = std::hypot(mesh.vertices[ids[k]].x - hx, mesh.vertices[ids[k]].z - hz);
                    if (d < clearR) {
                        hit = true;
                        break;
                    }
                }
                if (hit) quadCut[ix][iz] = 1;
            }
        }
    }

    for (int ix = 0; ix < nx; ++ix) {
        for (int iz = 0; iz < nz; ++iz) {
            if (quadCut[ix][iz]) continue;
            int a = grid[ix][iz];
            int b = grid[ix + 1][iz];
            int c = grid[ix + 1][iz + 1];
            int d = grid[ix][iz + 1];
            addTopShellTri(a, c, b);
            addTopShellTri(a, d, c);
        }
    }

    std::vector<int> holeRingVerts;
    if (hasHole) {
        // Extract closed grid boundary loop around the cut hole quads and stitch cleanly to a 24-vertex circle ring.
        std::map<std::pair<int, int>, int> edgeUse;
        auto markEdge = [&](int u0, int u1) {
            edgeUse[{std::min(u0, u1), std::max(u0, u1)}]++;
        };
        for (int ix = 0; ix < nx; ++ix) {
            for (int iz = 0; iz < nz; ++iz) {
                if (!quadCut[ix][iz]) continue;
                int a = grid[ix][iz];
                int b = grid[ix + 1][iz];
                int c = grid[ix + 1][iz + 1];
                int d = grid[ix][iz + 1];
                markEdge(a, b);
                markEdge(b, c);
                markEdge(c, d);
                markEdge(d, a);
            }
        }
        std::map<int, std::vector<int>> adj;
        for (const auto& kv : edgeUse) {
            if (kv.second != 1) continue;
            adj[kv.first.first].push_back(kv.first.second);
            adj[kv.first.second].push_back(kv.first.first);
        }
        std::vector<int> loopVids;
        if (!adj.empty()) {
            const int startVid = adj.begin()->first;
            int prev = -1;
            int cur = startVid;
            for (size_t step = 0; step <= adj.size(); ++step) {
                loopVids.push_back(cur);
                const auto& nbrs = adj[cur];
                int nextVid = -1;
                for (int nb : nbrs) {
                    if (nb != prev) {
                        nextVid = nb;
                        break;
                    }
                }
                if (nextVid < 0 || nextVid == startVid) break;
                prev = cur;
                cur = nextVid;
            }
        }

        constexpr int kRing = 24;
        if (loopVids.size() >= 6) {
            const int nOut = static_cast<int>(loopVids.size());
            double areaXZ = 0.0;
            for (int i = 0; i < nOut; ++i) {
                const Vec3& p0 = mesh.vertices[static_cast<size_t>(loopVids[static_cast<size_t>(i)])];
                const Vec3& p1 = mesh.vertices[static_cast<size_t>(loopVids[static_cast<size_t>((i + 1) % nOut)])];
                areaXZ += (p0.x - hx) * (p1.z - hz) - (p1.x - hx) * (p0.z - hz);
            }
            if (areaXZ < 0.0) {
                std::reverse(loopVids.begin(), loopVids.end());
            }

            // Rotate loop so index 0 sits closest to -pi (matching holeRingVerts[0])
            int oBest = 0;
            double bestD = 1e9;
            for (int i = 0; i < nOut; ++i) {
                const int vid = loopVids[static_cast<size_t>(i)];
                const double a = std::atan2(mesh.vertices[static_cast<size_t>(vid)].z - hz,
                                            mesh.vertices[static_cast<size_t>(vid)].x - hx);
                const double d = std::abs(a - (-kPi));
                if (d < bestD) { bestD = d; oBest = i; }
            }
            std::rotate(loopVids.begin(), loopVids.begin() + oBest, loopVids.end());

            holeRingVerts.reserve(kRing);
            for (int r = 0; r < kRing; ++r) {
                double ang = -kPi + (2.0 * kPi * r) / kRing;
                double rx = hx + holeR * std::cos(ang);
                double rz = hz + holeR * std::sin(ang);
                double uRing = std::clamp(rx / L + 0.5, 0.02, 0.98);
                double lw = std::max(0.05, boutLocalWidth(uRing));
                double vRing = std::clamp(rz / lw + 0.5, 0.05, 0.95);
                double rNorm = std::hypot((uRing - 0.46) * 1.65, (vRing - 0.5) * 1.65);
                double ry = halfD + arch * std::max(0.0, 1.0 - rNorm * rNorm);
                int vid = static_cast<int>(mesh.vertices.size());
                mesh.vertices.push_back({rx, ry, rz});
                mesh.uvCoords.push_back({static_cast<float>(uRing), static_cast<float>(vRing)});
                holeRingVerts.push_back(vid);
            }

            std::vector<double> unwrapped(static_cast<size_t>(nOut), 0.0);
            auto rawAng = [&](int idx) {
                const int vid = loopVids[static_cast<size_t>(idx)];
                return std::atan2(mesh.vertices[static_cast<size_t>(vid)].z - hz,
                                  mesh.vertices[static_cast<size_t>(vid)].x - hx);
            };
            unwrapped[0] = rawAng(0);
            for (int i = 1; i < nOut; ++i) {
                double d = rawAng(i) - rawAng(i - 1);
                while (d > kPi) d -= 2.0 * kPi;
                while (d <= -kPi) d += 2.0 * kPi;
                unwrapped[static_cast<size_t>(i)] = unwrapped[static_cast<size_t>(i - 1)] + d;
            }
            const double firstShift = unwrapped[0] - (-kPi);
            if (firstShift > kPi) {
                for (double& a : unwrapped) a -= 2.0 * kPi;
            } else if (firstShift < -kPi) {
                for (double& a : unwrapped) a += 2.0 * kPi;
            }

            auto outAng = [&](int idx) -> double {
                return unwrapped[static_cast<size_t>(idx % nOut)] + (idx / nOut) * (2.0 * kPi);
            };
            auto inAng = [&](int idx) -> double {
                return -kPi + (2.0 * kPi * idx) / kRing;
            };

            int oi = 0;
            int ii = 0;
            while (oi < nOut || ii < kRing) {
                int vO0 = loopVids[static_cast<size_t>(oi % nOut)];
                int vO1 = loopVids[static_cast<size_t>((oi + 1) % nOut)];
                int vI0 = holeRingVerts[static_cast<size_t>(ii % kRing)];
                int vI1 = holeRingVerts[static_cast<size_t>((ii + 1) % kRing)];
                const double nyO = (mesh.vertices[static_cast<size_t>(vO1)] - mesh.vertices[static_cast<size_t>(vO0)])
                                       .cross(mesh.vertices[static_cast<size_t>(vI0)] - mesh.vertices[static_cast<size_t>(vO0)]).y;
                const double nyI = (mesh.vertices[static_cast<size_t>(vI1)] - mesh.vertices[static_cast<size_t>(vO0)])
                                       .cross(mesh.vertices[static_cast<size_t>(vI0)] - mesh.vertices[static_cast<size_t>(vO0)]).y;
                const bool stepOuter = (oi < nOut) && (ii >= kRing ||
                    (nyO < -1e-11 && (outAng(oi + 1) <= inAng(ii + 1) || nyI >= -1e-11)));
                if (stepOuter) {
                    addTopShellTri(vO0, vO1, vI0);
                    ++oi;
                } else {
                    addTopShellTri(vO0, vI1, vI0);
                    ++ii;
                }
            }
        }
    }

    mesh.recomputeNormalsAndBounds();

    // Classic X-bracing intersecting just below the soundhole + lower-bout tone bars
    std::vector<RibSpec> ribs = spec.ribs;
    if (ribs.empty() && spec.ribCount > 0) {
        double rh = spec.ribHeightM;
        ribs.push_back({0.14, 0.16, 0.62, 0.84, 0.008, rh});
        ribs.push_back({0.14, 0.84, 0.62, 0.16, 0.008, rh});
        if (spec.ribCount >= 3) ribs.push_back({0.10, 0.24, 0.26, 0.76, 0.007, rh * 0.85});
        if (spec.ribCount >= 4) ribs.push_back({0.06, 0.30, 0.18, 0.70, 0.007, rh * 0.75});
        if (spec.ribCount >= 5) ribs.push_back({0.78, 0.18, 0.78, 0.82, 0.009, rh * 0.90});
    }
    addGridRibSegments(mesh, grid, nx, nz, ribs, spec.ribStiffnessScale, spec.thicknessM);
    finalizeShellBoundaryAndOrphans(mesh, grid, nx, nz, spec.boundary);

    // Ensure inner circle soundhole rim vertices remain active top-plate DOFs and pin outer rim boundary
    if (spec.boundary != BoundaryCondition::FreeFree) {
        for (int ix = 0; ix <= nx; ++ix) {
            for (int iz = 0; iz <= nz; ++iz) {
                if (ix == 0 || ix == nx || iz == 0 || iz == nz) {
                    mesh.pinnedVertices[static_cast<size_t>(grid[ix][iz])] = 1;
                }
            }
        }
    }

    // 2. 3D Arched Back Plate (Pinned Soundbox Bottom at y = -halfD)
    std::vector<std::vector<int>> backGrid(nx + 1, std::vector<int>(nz + 1, -1));
    for (int ix = 0; ix <= nx; ++ix) {
        double u = uCol[static_cast<size_t>(ix)];
        double localW = boutLocalWidth(u);
        for (int iz = 0; iz <= nz; ++iz) {
            double v = static_cast<double>(iz) / nz;
            double x = guitarXAt(u, v);
            double z = (v - 0.5) * localW;
            double rNorm = std::hypot((u - 0.46) * 1.65, (v - 0.5) * 1.65);
            double y = -halfD - (arch * 0.65) * std::max(0.0, 1.0 - rNorm * rNorm);

            int vid = static_cast<int>(mesh.vertices.size());
            mesh.vertices.push_back({x, y, z});
            mesh.uvCoords.push_back({static_cast<float>(u), static_cast<float>(v)});
            mesh.pinnedVertices.push_back(1);
            backGrid[ix][iz] = vid;
        }
    }

    auto addOutwardSurfaceTri = [&](int v0, int v1, int v2, const Vec3& refCenter, bool forceDownY = false) {
        Vec3 n = (mesh.vertices[v1] - mesh.vertices[v0]).cross(mesh.vertices[v2] - mesh.vertices[v0]);
        double area = 0.5 * n.norm();
        if (area <= 1e-12) return;
        Vec3 centroid = (mesh.vertices[v0] + mesh.vertices[v1] + mesh.vertices[v2]) * (1.0 / 3.0);
        if (forceDownY) {
            if (n.y > 0.0) {
                std::swap(v1, v2);
                n = n * -1.0;
            }
        } else {
            if (n.dot(centroid - refCenter) < 0.0) {
                std::swap(v1, v2);
                n = n * -1.0;
            }
        }
        SurfaceTriangle st;
        st.v[0] = v0; st.v[1] = v1; st.v[2] = v2;
        st.normal = n * (0.5 / area);
        st.area = area;
        st.isRadiatingStructural = false;
        mesh.surfaceTriangles.push_back(st);
    };

    for (int ix = 0; ix < nx; ++ix) {
        for (int iz = 0; iz < nz; ++iz) {
            int a = backGrid[ix][iz];
            int b = backGrid[ix + 1][iz];
            int c = backGrid[ix + 1][iz + 1];
            int d = backGrid[ix][iz + 1];
            addOutwardSurfaceTri(a, b, c, {0, 0, 0}, true);
            addOutwardSurfaceTri(a, c, d, {0, 0, 0}, true);
        }
    }

    // 3. 3D Curved Side Walls / Ribs (connecting top rim to back rim)
    auto addRimQuad = [&](int topA, int topB, int backA, int backB) {
        addOutwardSurfaceTri(topA, topB, backB, {0, 0, 0});
        addOutwardSurfaceTri(topA, backB, backA, {0, 0, 0});
    };
    for (int ix = 0; ix < nx; ++ix) {
        addRimQuad(grid[ix][0], grid[ix + 1][0], backGrid[ix][0], backGrid[ix + 1][0]);
        addRimQuad(grid[ix + 1][nz], grid[ix][nz], backGrid[ix + 1][nz], backGrid[ix][nz]);
    }
    for (int iz = 0; iz < nz; ++iz) {
        addRimQuad(grid[0][iz + 1], grid[0][iz], backGrid[0][iz + 1], backGrid[0][iz]);
        addRimQuad(grid[nx][iz], grid[nx][iz + 1], backGrid[nx][iz], backGrid[nx][iz + 1]);
    }

    // 3b. Inner Soundhole Lip Wall + Subtle Acoustic Rosette Rim (pinned visual surfaces)
    if (!holeRingVerts.empty()) {
        const int kRing = static_cast<int>(holeRingVerts.size());
        std::vector<int> dropRing;
        dropRing.reserve(static_cast<size_t>(kRing));
        for (int r = 0; r < kRing; ++r) {
            const Vec3 pTop = mesh.vertices[static_cast<size_t>(holeRingVerts[static_cast<size_t>(r)])];
            int vid = static_cast<int>(mesh.vertices.size());
            mesh.vertices.push_back({pTop.x, pTop.y - 0.012, pTop.z});
            mesh.uvCoords.push_back({static_cast<float>(holeU), static_cast<float>(holeV)});
            mesh.pinnedVertices.push_back(1);
            dropRing.push_back(vid);
        }
        const Vec3 holeAxis{hx, halfD, hz};
        for (int r = 0; r < kRing; ++r) {
            int rNext = (r + 1) % kRing;
            // Inward-facing rim wall around soundhole
            addOutwardSurfaceTri(holeRingVerts[static_cast<size_t>(r)],
                                 dropRing[static_cast<size_t>(r)],
                                 dropRing[static_cast<size_t>(rNext)],
                                 holeAxis + Vec3{0.0, 0.05, 0.0});
            addOutwardSurfaceTri(holeRingVerts[static_cast<size_t>(r)],
                                 dropRing[static_cast<size_t>(rNext)],
                                 holeRingVerts[static_cast<size_t>(rNext)],
                                 holeAxis + Vec3{0.0, 0.05, 0.0});
        }
    }

    // 4. 3D Neck + Fretboard + Angled Headstock + Bridge Block (extending past upper bout along +X)
    const double xNeckJoin = 0.44 * L;
    const double xBodyRim = 0.50 * L;
    const double xNut = xBodyRim + 0.50 * L;
    const double xHeadEnd = xNut + 0.22 * L;
    const double yFretTop = halfD + 0.008;
    const double neckThick = 0.020;
    const double headThick = 0.015;
    const double headDrop = 0.022;

    auto addBoxPrism = [&](double x0, double y0Top, double y0Bot, double halfW0,
                           double x1, double y1Top, double y1Bot, double halfW1) {
        Vec3 c = {(x0 + x1) * 0.5, (y0Top + y0Bot + y1Top + y1Bot) * 0.25, 0.0};
        auto pv = [&](double px, double py, double pz, double uCoord, double vCoord) {
            int vid = static_cast<int>(mesh.vertices.size());
            mesh.vertices.push_back({px, py, pz});
            mesh.uvCoords.push_back({static_cast<float>(uCoord), static_cast<float>(vCoord)});
            mesh.pinnedVertices.push_back(1);
            return vid;
        };
        int t0L = pv(x0, y0Top, -halfW0, 0.92, 0.44);
        int t0R = pv(x0, y0Top,  halfW0, 0.92, 0.56);
        int b0L = pv(x0, y0Bot, -halfW0, 0.92, 0.44);
        int b0R = pv(x0, y0Bot,  halfW0, 0.92, 0.56);
        int t1L = pv(x1, y1Top, -halfW1, 0.99, 0.45);
        int t1R = pv(x1, y1Top,  halfW1, 0.99, 0.55);
        int b1L = pv(x1, y1Bot, -halfW1, 0.99, 0.45);
        int b1R = pv(x1, y1Bot,  halfW1, 0.99, 0.55);

        auto quadOut = [&](int q0, int q1, int q2, int q3) {
            addOutwardSurfaceTri(q0, q1, q2, c);
            addOutwardSurfaceTri(q0, q2, q3, c);
        };
        quadOut(t0L, t0R, t1R, t1L);
        quadOut(b0L, b1L, b1R, b0R);
        quadOut(t0L, b0L, b1L, t1L);
        quadOut(t0R, t1R, b1R, b0R);
        quadOut(t0L, t0R, b0R, b0L);
        quadOut(t1L, t1R, b1R, b1L);
    };

    const double wNutHalf = std::clamp(W * 0.056, 0.020, 0.026);
    const double wHeelHalf = wNutHalf * 1.28;
    const double wHeadHalf = wNutHalf * 1.56;
    addBoxPrism(xNeckJoin, yFretTop, yFretTop - neckThick, wHeelHalf,
                xNut,      yFretTop, yFretTop - neckThick, wNutHalf);
    addBoxPrism(xNut,      yFretTop, yFretTop - headThick, wNutHalf,
                xHeadEnd,  yFretTop - headDrop, yFretTop - headDrop - headThick, wHeadHalf);

    // Visual Strings from movable Three.js bridge saddle across soundhole to fretboard nut
    // Static bridge prism is omitted here so AcousticViewport3D renders one interactive bridge mesh.
    if (spec.stringNetwork.enabled) {
        const double uBridgeVis = std::clamp(spec.stringNetwork.bridgeU, 0.15, 0.78);
        const double vBridgeCenter = std::clamp(spec.stringNetwork.bridgeV, 0.20, 0.80);
        int count = std::clamp(spec.stringNetwork.numDisplayStrings, 1, 24);
        int ixB = 0;
        double bestU = 1e9;
        for (int ix = 0; ix <= nx; ++ix) {
            double d = std::abs(uCol[static_cast<size_t>(ix)] - uBridgeVis);
            if (d < bestU) { bestU = d; ixB = ix; }
        }
        for (int s = 0; s < count; ++s) {
            double frac = static_cast<double>(s) / std::max(count - 1, 1);
            double vBridge = std::clamp(vBridgeCenter + (frac - 0.5) * 0.13, 0.12, 0.88);
            int izB = std::clamp(static_cast<int>(std::round(vBridge * nz)), 0, nz);
            int va = grid[ixB][izB];
            Vec3 p0 = mesh.vertices[va] + Vec3{0.0, 0.011, 0.0};
            double zNut = (frac - 0.5) * (wNutHalf * 1.72);
            Vec3 p1{xNut, yFretTop + 0.0045, zNut};
            mesh.visualStrings.push_back({p0, p1, va});
        }
    }

    mesh.recomputeNormalsAndBounds();
}

void buildArchedViolinBody(const InstrumentSpec& spec, MeshData& mesh) {
    mesh.topology = MeshTopologyKind::ThinShellAndRibs;
    const int nx = std::clamp(spec.meshDensity + 16, 32, 36);
    const int nz = std::clamp(spec.meshDensity + 6, 16, 22);
    const double L = std::max(spec.lengthM, 0.22);
    const double W = std::max(spec.widthM, 0.14);
    const double arch = std::max(spec.archHeightM, 0.008);
    const double waist = std::clamp(spec.waistCurve, 0.0, 1.0);
    const double halfD = std::clamp(W * 0.14, 0.018, 0.036);

    // Authentic Stradivarius 4/4 silhouette: broad lower bout -> sharp C-bout lower/upper corners -> deep C-waist -> broad upper bout.
    auto violinHalfWidthRatio = [&](double u) -> double {
        u = std::clamp(u, 0.0, 1.0);
        struct Pt { double u; double w; };
        const double waistW = 0.57 - 0.15 * waist;
        const Pt pts[] = {
            {0.00, 0.18},
            {0.03, 0.56},
            {0.09, 0.83},
            {0.18, 0.98},
            {0.25, 1.00},
            {0.34, 0.88},
            {0.38, 0.81}, // lower corner shoulder
            {0.42, 0.62},
            {0.50, waistW},
            {0.58, 0.61},
            {0.62, 0.74}, // upper corner shoulder
            {0.67, 0.76},
            {0.77, 0.80},
            {0.88, 0.72},
            {0.96, 0.48},
            {1.00, 0.17}
        };
        constexpr int kPts = static_cast<int>(sizeof(pts) / sizeof(pts[0]));
        int seg = 0;
        while (seg + 1 < kPts - 1 && u > pts[seg + 1].u) ++seg;
        const int i0 = std::max(0, seg - 1);
        const int i1 = seg;
        const int i2 = std::min(kPts - 1, seg + 1);
        const int i3 = std::min(kPts - 1, seg + 2);
        const double denom = std::max(1e-6, pts[i2].u - pts[i1].u);
        const double t = std::clamp((u - pts[i1].u) / denom, 0.0, 1.0);
        const double t2 = t * t;
        const double t3 = t2 * t;
        double baseW = 0.5 * (
            (2.0 * pts[i1].w) +
            (-pts[i0].w + pts[i2].w) * t +
            (2.0 * pts[i0].w - 5.0 * pts[i1].w + 4.0 * pts[i2].w - pts[i3].w) * t2 +
            (-pts[i0].w + 3.0 * pts[i1].w - 3.0 * pts[i2].w + pts[i3].w) * t3);
        // Subtle crisp C-bout corner tips
        baseW += 0.095 * std::exp(-std::pow((u - 0.375) / 0.022, 2.0));
        baseW += 0.080 * std::exp(-std::pow((u - 0.625) / 0.022, 2.0));
        return std::clamp(baseW, 0.14, 1.03);
    };

    auto violinLocalW = [&](double u) -> double {
        return W * violinHalfWidthRatio(u);
    };

    auto violinXAt = [&](double u, double v) -> double {
        const double dv = 2.0 * (v - 0.5);
        const double dv2 = dv * dv;
        const double tailCap = std::max(0.0, 1.0 - u / 0.16);
        const double headCap = std::max(0.0, (u - 0.84) / 0.16);
        const double bow = (0.030 * tailCap * tailCap - 0.026 * headCap * headCap) * dv2 * L;
        return (u - 0.5) * L + bow;
    };

    std::vector<double> uColV(static_cast<size_t>(nx + 1));
    for (int ix = 0; ix <= nx; ++ix) {
        uColV[static_cast<size_t>(ix)] = static_cast<double>(ix) / nx;
    }

    std::vector<std::vector<int>> grid(nx + 1, std::vector<int>(nz + 1, -1));
    for (int ix = 0; ix <= nx; ++ix) {
        double u = uColV[static_cast<size_t>(ix)];
        double localW = violinLocalW(u);

        for (int iz = 0; iz <= nz; ++iz) {
            double v = static_cast<double>(iz) / nz;
            double x = violinXAt(u, v);
            double z = (v - 0.5) * localW;
            // Carved spruce belly arch with gentle purfling edge fluting
            double archLong = std::pow(std::sin(kPi * u), 0.78);
            double crossCos = std::max(0.0, std::cos(kPi * (v - 0.5)));
            double archCross = std::pow(crossCos, 1.25);
            double y = halfD + arch * archLong * archCross;

            int vid = static_cast<int>(mesh.vertices.size());
            mesh.vertices.push_back({x, y, z});
            mesh.uvCoords.push_back({static_cast<float>(u), static_cast<float>(v)});
            grid[ix][iz] = vid;
        }
    }

    const bool hasFHoles = spec.cavity.enabled && spec.cavity.soundholeRadiusM > 0.003;
    for (int ix = 0; ix < nx; ++ix) {
        for (int iz = 0; iz < nz; ++iz) {
            int a = grid[ix][iz];
            int b = grid[ix + 1][iz];
            int c = grid[ix + 1][iz + 1];
            int d = grid[ix][iz + 1];

            auto addTri = [&](int v0, int v1, int v2) {
                double uMid = (mesh.uvCoords[v0][0] + mesh.uvCoords[v1][0] + mesh.uvCoords[v2][0]) / 3.0;
                double vMid = (mesh.uvCoords[v0][1] + mesh.uvCoords[v1][1] + mesh.uvCoords[v2][1]) / 3.0;
                if (hasFHoles) {
                    // Dual symmetric diagonal f-hole slots flanking the bridge in UV space
                    double du = uMid - 0.495;
                    double upperCenter = 0.255 - du * 0.42;
                    double lowerCenter = 0.745 + du * 0.42;
                    bool inU = (uMid > 0.39 && uMid < 0.60);
                    bool inUpperF = inU && (std::abs(vMid - upperCenter) < 0.038);
                    bool inLowerF = inU && (std::abs(vMid - lowerCenter) < 0.038);
                    if (inUpperF || inLowerF) return;
                }
                double rNormSq = std::min(1.0, ((uMid - 0.5) * (uMid - 0.5) + (vMid - 0.5) * (vMid - 0.5)) * 4.0);
                double taper = std::clamp(spec.edgeTaperRatio, 0.35, 1.2);
                double localThick = std::clamp(
                    spec.thicknessM * (1.0 + (taper - 1.0) * rNormSq),
                    0.0006, 0.06);
                mesh.shellTriangles.push_back({{v0, v1, v2}, localThick});
                Vec3 n = (mesh.vertices[v1] - mesh.vertices[v0]).cross(mesh.vertices[v2] - mesh.vertices[v0]);
                double area = 0.5 * n.norm();
                if (area > 1e-12) {
                    if (n.y < 0.0) {
                        std::swap(v1, v2);
                        n = n * -1.0;
                    }
                    SurfaceTriangle st;
                    st.v[0] = v0; st.v[1] = v1; st.v[2] = v2;
                    st.normal = n * (0.5 / area);
                    st.area = area;
                    mesh.surfaceTriangles.push_back(st);
                }
            };
            addTri(a, c, b);
            addTri(a, d, c);
        }
    }

    mesh.recomputeNormalsAndBounds();

    // Asymmetric longitudinal bass bar rib under the treble/bass bridge foot
    std::vector<RibSpec> ribs = spec.ribs;
    if (ribs.empty() && spec.ribCount > 0) {
        ribs.push_back({0.14, 0.38, 0.86, 0.40, 0.006, spec.ribHeightM});
        if (spec.ribCount >= 2) {
            ribs.push_back({0.42, 0.62, 0.52, 0.62, 0.006, spec.ribHeightM * 0.85}); // soundpost coupling stiffener
        }
    }
    addGridRibSegments(mesh, grid, nx, nz, ribs, spec.ribStiffnessScale, spec.thicknessM);
    finalizeShellBoundaryAndOrphans(mesh, grid, nx, nz, spec.boundary);

    // 2. Pinned 3D Carved Back Plate (visual soundbox bottom at y = -halfD)
    std::vector<std::vector<int>> backGrid(nx + 1, std::vector<int>(nz + 1, -1));
    for (int ix = 0; ix <= nx; ++ix) {
        double u = uColV[static_cast<size_t>(ix)];
        double localW = violinLocalW(u);
        for (int iz = 0; iz <= nz; ++iz) {
            double v = static_cast<double>(iz) / nz;
            double x = violinXAt(u, v);
            double z = (v - 0.5) * localW;
            double archLong = std::pow(std::sin(kPi * u), 0.78);
            double archCross = std::pow(std::max(0.0, std::cos(kPi * (v - 0.5))), 1.25);
            double y = -halfD - (arch * 0.78) * archLong * archCross;

            int vid = static_cast<int>(mesh.vertices.size());
            mesh.vertices.push_back({x, y, z});
            mesh.uvCoords.push_back({static_cast<float>(u), static_cast<float>(v)});
            mesh.pinnedVertices.push_back(1);
            backGrid[ix][iz] = vid;
        }
    }

    auto addOutwardSurfaceTri = [&](int v0, int v1, int v2, const Vec3& refCenter, bool forceDownY = false) {
        Vec3 n = (mesh.vertices[v1] - mesh.vertices[v0]).cross(mesh.vertices[v2] - mesh.vertices[v0]);
        double area = 0.5 * n.norm();
        if (area <= 1e-12) return;
        Vec3 centroid = (mesh.vertices[v0] + mesh.vertices[v1] + mesh.vertices[v2]) * (1.0 / 3.0);
        if (forceDownY) {
            if (n.y > 0.0) {
                std::swap(v1, v2);
                n = n * -1.0;
            }
        } else if (n.dot(centroid - refCenter) < 0.0) {
            std::swap(v1, v2);
            n = n * -1.0;
        }
        SurfaceTriangle st;
        st.v[0] = v0; st.v[1] = v1; st.v[2] = v2;
        st.normal = n * (0.5 / area);
        st.area = area;
        st.isRadiatingStructural = false;
        mesh.surfaceTriangles.push_back(st);
    };

    for (int ix = 0; ix < nx; ++ix) {
        for (int iz = 0; iz < nz; ++iz) {
            addOutwardSurfaceTri(backGrid[ix][iz], backGrid[ix + 1][iz], backGrid[ix + 1][iz + 1], {0, 0, 0}, true);
            addOutwardSurfaceTri(backGrid[ix][iz], backGrid[ix + 1][iz + 1], backGrid[ix][iz + 1], {0, 0, 0}, true);
        }
    }

    // 3. 3D Curved Violin / Cello Side Ribs
    auto addRimQuad = [&](int topA, int topB, int backA, int backB) {
        addOutwardSurfaceTri(topA, topB, backB, {0, 0, 0});
        addOutwardSurfaceTri(topA, backB, backA, {0, 0, 0});
    };
    for (int ix = 0; ix < nx; ++ix) {
        addRimQuad(grid[ix][0], grid[ix + 1][0], backGrid[ix][0], backGrid[ix + 1][0]);
        addRimQuad(grid[ix + 1][nz], grid[ix][nz], backGrid[ix + 1][nz], backGrid[ix][nz]);
    }
    for (int iz = 0; iz < nz; ++iz) {
        addRimQuad(grid[0][iz + 1], grid[0][iz], backGrid[0][iz + 1], backGrid[0][iz]);
        addRimQuad(grid[nx][iz], grid[nx][iz + 1], backGrid[nx][iz], backGrid[nx][iz + 1]);
    }

    // 4. 3D Fingerboard, Tailpiece, Upright Bridge, Neck, and Coiled Scroll
    const double xNut = 0.50 * L + 0.44 * L;
    const double xScrollEnd = xNut + 0.14 * L;
    const double yFingerTop = halfD + arch * 0.45 + 0.008;
    const double neckThick = std::clamp(W * 0.075, 0.014, 0.024);
    const double wNutHalf = std::clamp(W * 0.055, 0.012, 0.022);
    const double wBridgeFingerHalf = wNutHalf * 1.45;

    auto addBoxPrism = [&](double x0, double y0Top, double y0Bot, double halfW0,
                           double x1, double y1Top, double y1Bot, double halfW1) {
        Vec3 c = {(x0 + x1) * 0.5, (y0Top + y0Bot + y1Top + y1Bot) * 0.25, 0.0};
        auto pv = [&](double px, double py, double pz, double uCoord, double vCoord) {
            int vid = static_cast<int>(mesh.vertices.size());
            mesh.vertices.push_back({px, py, pz});
            mesh.uvCoords.push_back({static_cast<float>(uCoord), static_cast<float>(vCoord)});
            mesh.pinnedVertices.push_back(1);
            return vid;
        };
        int t0L = pv(x0, y0Top, -halfW0, 0.90, 0.44);
        int t0R = pv(x0, y0Top,  halfW0, 0.90, 0.56);
        int b0L = pv(x0, y0Bot, -halfW0, 0.90, 0.44);
        int b0R = pv(x0, y0Bot,  halfW0, 0.90, 0.56);
        int t1L = pv(x1, y1Top, -halfW1, 0.99, 0.45);
        int t1R = pv(x1, y1Top,  halfW1, 0.99, 0.55);
        int b1L = pv(x1, y1Bot, -halfW1, 0.99, 0.45);
        int b1R = pv(x1, y1Bot,  halfW1, 0.99, 0.55);

        auto quadOut = [&](int q0, int q1, int q2, int q3) {
            addOutwardSurfaceTri(q0, q1, q2, c);
            addOutwardSurfaceTri(q0, q2, q3, c);
        };
        quadOut(t0L, t0R, t1R, t1L);
        quadOut(b0L, b1L, b1R, b0R);
        quadOut(t0L, b0L, b1L, t1L);
        quadOut(t0R, t1R, b1R, b0R);
        quadOut(t0L, t0R, b0R, b0L);
        quadOut(t1L, t1R, b1R, b1L);
    };

    // Fingerboard overlapping onto upper bout + neck + pegbox + rounded scroll volute
    addBoxPrism(0.18 * L, yFingerTop + 0.002, yFingerTop - neckThick * 0.5, wBridgeFingerHalf,
                xNut,     yFingerTop,         yFingerTop - neckThick,       wNutHalf);
    addBoxPrism(xNut,       yFingerTop,         yFingerTop - neckThick * 0.85, wNutHalf,
                xScrollEnd, yFingerTop - 0.014, yFingerTop - 0.014 - neckThick * 0.8, wNutHalf * 0.95);
    // Coiled scroll cap
    addBoxPrism(xScrollEnd, yFingerTop - 0.004, yFingerTop - 0.032, wNutHalf * 1.15,
                xScrollEnd + 0.035 * L, yFingerTop - 0.010, yFingerTop - 0.026, wNutHalf * 0.85);

    // Tapered violin tailpiece (between tail endpin u=0.05 and u=0.33)
    const double yTailBase = halfD + arch * 0.55;
    addBoxPrism(-0.46 * L, yTailBase + 0.011, yTailBase + 0.002, wNutHalf * 0.72,
                -0.17 * L, yTailBase + 0.015, yTailBase + 0.006, wNutHalf * 1.35);

    // Static bridge prism is omitted here so AcousticViewport3D renders one interactive maple bridge mesh.
    const double uBridge = std::clamp(spec.stringNetwork.bridgeU, 0.18, 0.78);
    const double vBridgeCenter = std::clamp(spec.stringNetwork.bridgeV, 0.20, 0.80);

    if (spec.stringNetwork.enabled) {
        int count = std::clamp(spec.stringNetwork.numDisplayStrings, 1, 24);
        int ixTail = 0, ixBridge = 0;
        double dTailMin = 1e9, dBridgeMin = 1e9;
        for (int ix = 0; ix <= nx; ++ix) {
            double dt = std::abs(uColV[static_cast<size_t>(ix)] - 0.14);
            double db = std::abs(uColV[static_cast<size_t>(ix)] - uBridge);
            if (dt < dTailMin) { dTailMin = dt; ixTail = ix; }
            if (db < dBridgeMin) { dBridgeMin = db; ixBridge = ix; }
        }
        for (int s = 0; s < count; ++s) {
            double frac = static_cast<double>(s) / std::max(count - 1, 1);
            double vTail = std::clamp(0.50 + (frac - 0.5) * 0.09, 0.20, 0.80);
            double vBridge = std::clamp(vBridgeCenter + (frac - 0.5) * 0.14, 0.14, 0.86);

            int vt = grid[ixTail][std::clamp(static_cast<int>(std::round(vTail * nz)), 0, nz)];
            int vb = grid[ixBridge][std::clamp(static_cast<int>(std::round(vBridge * nz)), 0, nz)];
            Vec3 pTail = mesh.vertices[vt] + Vec3{0.0, 0.010, 0.0};
            Vec3 pBridge = mesh.vertices[vb] + Vec3{0.0, 0.020, 0.0};
            Vec3 pNeck{xNut, yFingerTop + 0.004, (frac - 0.5) * (wNutHalf * 1.55)};
            mesh.visualStrings.push_back({pTail, pBridge, vb});
            mesh.visualStrings.push_back({pBridge, pNeck, vb});
        }
    }

    mesh.recomputeNormalsAndBounds();
}

double samplePeriodicRadii(const std::vector<double>& radii, double theta, bool mirror) {
    if (radii.empty()) return 1.0;
    double th = std::fmod(theta, 2.0 * kPi);
    if (th < 0.0) th += 2.0 * kPi;
    if (mirror) {
        th = std::min(th, 2.0 * kPi - th);
    }
    const int N = static_cast<int>(radii.size());
    double pos = (th / (2.0 * kPi)) * N;
    int i0 = static_cast<int>(std::floor(pos)) % N;
    if (i0 < 0) i0 += N;
    int i1 = (i0 + 1) % N;
    double frac = pos - std::floor(pos);
    double val = radii[static_cast<size_t>(i0)] * (1.0 - frac) + radii[static_cast<size_t>(i1)] * frac;
    return std::clamp(val, 0.25, 1.0);
}

std::vector<HoleSpec> resolveEffectiveHoles(const InstrumentSpec& spec) {
    std::vector<HoleSpec> holes;
    for (size_t i = 0; i < spec.holes.size() && i < 4; ++i) {
        if (spec.holes[i].radiusM > 0.003) holes.push_back(spec.holes[i]);
    }
    if (holes.empty() && spec.cavity.enabled && spec.cavity.soundholeRadiusM > 0.004) {
        HoleSpec h;
        h.u = spec.cavity.soundholeU;
        h.v = spec.cavity.soundholeV;
        h.radiusM = spec.cavity.soundholeRadiusM;
        holes.push_back(h);
    }
    return holes;
}

void buildOutlineShell(const InstrumentSpec& spec, MeshData& mesh) {
    mesh.topology = MeshTopologyKind::ThinShellAndRibs;
    const int K = std::clamp(spec.meshDensity / 2, 5, 10);
    const double L = std::max(spec.lengthM, 0.08);
    const double halfL = 0.5 * L;
    const double arch = spec.archHeightM;
    const double taper = std::clamp(spec.edgeTaperRatio, 0.35, 1.2);

    std::vector<int> ringStart(static_cast<size_t>(K) + 1, 0);
    std::vector<double> vertRho;
    vertRho.reserve(static_cast<size_t>(1 + 3 * K * (K + 1)));

    // Center vertex (k = 0)
    mesh.vertices.push_back({0.0, arch, 0.0});
    vertRho.push_back(0.0);

    // Concentric rings k = 1..K with 6*k vertices per ring
    for (int k = 1; k <= K; ++k) {
        ringStart[static_cast<size_t>(k)] = static_cast<int>(mesh.vertices.size());
        const int nk = 6 * k;
        const double rho = static_cast<double>(k) / static_cast<double>(K);
        const double y = arch * std::max(0.0, 1.0 - rho * rho);
        for (int j = 0; j < nk; ++j) {
            const double theta = (2.0 * kPi * static_cast<double>(j)) / static_cast<double>(nk);
            const double rNorm = samplePeriodicRadii(spec.outlineRadii, theta, spec.outlineMirror);
            const double R = rho * rNorm * halfL;
            const double x = R * std::sin(theta);
            const double z = -R * std::cos(theta); // theta=0 points -Z (top)
            mesh.vertices.push_back({x, y, z});
            vertRho.push_back(rho);
        }
    }

    mesh.recomputeNormalsAndBounds();
    populateUVsFromBBox(mesh);
    const Vec3 sz = mesh.bbox.size();

    const std::vector<HoleSpec> holes = resolveEffectiveHoles(spec);
    auto pointInAnyHole = [&](double px, double pz, double extraMarginM) -> bool {
        for (const auto& h : holes) {
            const double hx = mesh.bbox.min.x + std::clamp(h.u, 0.02, 0.98) * sz.x;
            const double hz = mesh.bbox.min.z + std::clamp(h.v, 0.02, 0.98) * sz.z;
            if (std::hypot(px - hx, pz - hz) < (h.radiusM + extraMarginM)) return true;
        }
        return false;
    };

    auto pushSectorTri = [&](int v0, int v1, int v2) {
        const Vec3& p0 = mesh.vertices[static_cast<size_t>(v0)];
        const Vec3& p1 = mesh.vertices[static_cast<size_t>(v1)];
        const Vec3& p2 = mesh.vertices[static_cast<size_t>(v2)];
        const double cx = (p0.x + p1.x + p2.x) / 3.0;
        const double cz = (p0.z + p1.z + p2.z) / 3.0;
        if (pointInAnyHole(cx, cz, 0.0)) return;

        const double uMid = 0.5 + ((p0.x + p1.x + p2.x) / 3.0) / L;
        const double vMid = 0.5 + ((p0.z + p1.z + p2.z) / 3.0) / L;
        (void)uMid; (void)vMid;
        const double rhoAvg = (vertRho[static_cast<size_t>(v0)] + vertRho[static_cast<size_t>(v1)] + vertRho[static_cast<size_t>(v2)]) / 3.0;
        const double localThick = std::clamp(
            spec.thicknessM * (1.0 + (taper - 1.0) * rhoAvg * rhoAvg),
            0.0006, 0.06);

        int a = v0, b = v1, c = v2;
        Vec3 n = (mesh.vertices[static_cast<size_t>(b)] - mesh.vertices[static_cast<size_t>(a)])
                     .cross(mesh.vertices[static_cast<size_t>(c)] - mesh.vertices[static_cast<size_t>(a)]);
        if (n.y < 0.0) {
            std::swap(b, c);
            n = n * -1.0;
        }
        const double area = 0.5 * n.norm();
        if (area <= 1e-13) return;

        mesh.shellTriangles.push_back({{a, b, c}, localThick});
        SurfaceTriangle st;
        st.v[0] = a;
        st.v[1] = b;
        st.v[2] = c;
        st.normal = n * (0.5 / area);
        st.area = area;
        mesh.surfaceTriangles.push_back(st);
    };

    // k = 1 center fan
    for (int j = 0; j < 6; ++j) {
        pushSectorTri(0, ringStart[1] + j, ringStart[1] + ((j + 1) % 6));
    }

    // k = 2..K geodesic concentric sectors
    for (int k = 2; k <= K; ++k) {
        const int nk = 6 * k;
        const int nkPrev = 6 * (k - 1);
        const int base = ringStart[static_cast<size_t>(k)];
        const int basePrev = ringStart[static_cast<size_t>(k - 1)];
        for (int s = 0; s < 6; ++s) {
            for (int step = 0; step < k; ++step) {
                const int b0 = base + ((s * k + step) % nk);
                const int b1 = base + ((s * k + step + 1) % nk);
                const int a0 = basePrev + ((s * (k - 1) + step) % nkPrev);
                pushSectorTri(b0, b1, a0);
                if (step + 1 < k) {
                    const int a1 = basePrev + ((s * (k - 1) + step + 1) % nkPrev);
                    pushSectorTri(b1, a1, a0);
                }
            }
        }
    }

    std::vector<uint8_t> used(mesh.vertices.size(), 0);
    for (const auto& tri : mesh.shellTriangles) {
        used[static_cast<size_t>(tri.v[0])] = 1;
        used[static_cast<size_t>(tri.v[1])] = 1;
        used[static_cast<size_t>(tri.v[2])] = 1;
    }

    auto findClosestActive = [&](double x, double z, double maxDist) -> int {
        int best = -1;
        double bestSq = maxDist * maxDist;
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            if (!used[i]) continue;
            const double dx = mesh.vertices[i].x - x;
            const double dz = mesh.vertices[i].z - z;
            const double d2 = dx * dx + dz * dz;
            if (d2 < bestSq) {
                bestSq = d2;
                best = static_cast<int>(i);
            }
        }
        return best;
    };

    // Structural ribs with automatic hole (1-element margin) & outline boundary clipping (§6.3)
    std::vector<RibSpec> ribs = !spec.ribs.empty() ? spec.ribs : generateDefaultRibs(spec);
    if (ribs.size() > 12) ribs.resize(12);
    const double elemSize = halfL / static_cast<double>(K);
    std::map<std::pair<int, int>, bool> seenRibEdge;

    for (const auto& r : ribs) {
        constexpr int kSteps = 18;
        int prevV = -1;
        for (int s = 0; s <= kSteps; ++s) {
            const double t = static_cast<double>(s) / static_cast<double>(kSteps);
            const double u = r.uStart + (r.uEnd - r.uStart) * t;
            const double v = r.vStart + (r.vEnd - r.vStart) * t;
            const double px = mesh.bbox.min.x + u * sz.x;
            const double pz = mesh.bbox.min.z + v * sz.z;

            double th = std::atan2(px, -pz);
            if (th < 0.0) th += 2.0 * kPi;
            const double rLim = samplePeriodicRadii(spec.outlineRadii, th, spec.outlineMirror) * halfL * 0.99;
            const bool inOutline = std::hypot(px, pz) <= rLim;
            const bool inHole = pointInAnyHole(px, pz, elemSize * 0.95);
            if (!inOutline || inHole) {
                prevV = -1;
                continue;
            }

            const int curV = findClosestActive(px, pz, elemSize * 1.45);
            if (curV < 0) {
                prevV = -1;
                continue;
            }
            if (prevV >= 0 && curV != prevV) {
                const auto edgeKey = std::make_pair(std::min(prevV, curV), std::max(prevV, curV));
                if (!seenRibEdge[edgeKey]) {
                    seenRibEdge[edgeKey] = true;
                    mesh.ribSegments.push_back(makeRibSegment(prevV, curV, r, spec.ribStiffnessScale, spec.thicknessM));
                }
            }
            prevV = curV;
        }
    }

    // Boundary & support constraints (§5.3)
    mesh.pinnedVertices.assign(mesh.vertices.size(), 0);
    mesh.constrainedDofMask.assign(mesh.vertices.size(), 0);
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        if (!used[i]) {
            mesh.pinnedVertices[i] = 1;
            mesh.constrainedDofMask[i] = 0x07;
        }
    }

    if (spec.support.mode == SupportMode::Rim && spec.boundary != BoundaryCondition::FreeFree) {
        const uint8_t rimMask = (spec.boundary == BoundaryCondition::PinnedEdges) ? 0x01 : 0x07;
        const int outerStart = ringStart[static_cast<size_t>(K)];
        for (size_t i = static_cast<size_t>(outerStart); i < mesh.vertices.size(); ++i) {
            mesh.pinnedVertices[i] = 1;
            mesh.constrainedDofMask[i] = rimMask;
        }
    } else if (spec.support.mode == SupportMode::Points) {
        const size_t nPts = std::min<size_t>(spec.support.points.size(), 6);
        for (size_t pi = 0; pi < nPts; ++pi) {
            const auto& cp = spec.support.points[pi];
            const double cx = mesh.bbox.min.x + std::clamp(cp.u, 0.0, 1.0) * sz.x;
            const double cz = mesh.bbox.min.z + std::clamp(cp.v, 0.0, 1.0) * sz.z;
            const double rad = std::max(cp.radiusM, elemSize * 0.75);
            int pinnedAny = 0;
            for (size_t vi = 0; vi < mesh.vertices.size(); ++vi) {
                if (!used[vi]) continue;
                if (std::hypot(mesh.vertices[vi].x - cx, mesh.vertices[vi].z - cz) <= rad) {
                    mesh.pinnedVertices[vi] = 1;
                    pinnedAny++;
                }
            }
            if (pinnedAny == 0) {
                int nearest = findClosestActive(cx, cz, L);
                if (nearest >= 0) mesh.pinnedVertices[static_cast<size_t>(nearest)] = 1;
            }
        }
    }

    mesh.recomputeNormalsAndBounds();
}

} // namespace

int MeshData::findNearestVertex(double u, double v) const {
    if (vertices.empty()) return 0;
    const size_t n = std::min(uvCoords.size(), vertices.size());
    int bestTopFree = -1;
    double bestTopFreeDist = 1e18;
    int bestFree = -1;
    double bestFreeDist = 1e18;
    int bestAny = 0;
    double bestAnyDist = 1e18;

    const bool hasPinned = (pinnedVertices.size() == vertices.size());
    const bool hasNormals = (normals.size() == vertices.size());

    for (size_t i = 0; i < n; ++i) {
        double du = uvCoords[i][0] - u;
        double dv = uvCoords[i][1] - v;
        double d2 = du * du + dv * dv;
        const bool isFree = !hasPinned || pinnedVertices[i] == 0;
        const bool isTop = !hasNormals || normals[i].y > 0.10;
        if (isFree && isTop && d2 < bestTopFreeDist) {
            bestTopFreeDist = d2;
            bestTopFree = static_cast<int>(i);
        }
        if (isFree && d2 < bestFreeDist) {
            bestFreeDist = d2;
            bestFree = static_cast<int>(i);
        }
        if (d2 < bestAnyDist) {
            bestAnyDist = d2;
            bestAny = static_cast<int>(i);
        }
    }
    if (bestTopFree >= 0) return bestTopFree;
    if (bestFree >= 0) return bestFree;
    return bestAny;
}

void MeshData::recomputeNormalsAndBounds() {
    bbox = BoundingBox{};
    for (const auto& p : vertices) {
        bbox.expand(p);
    }
    normals.assign(vertices.size(), Vec3{0.0, 0.0, 0.0});
    for (const auto& st : surfaceTriangles) {
        Vec3 wn = st.normal * st.area;
        normals[st.v[0]] += wn;
        normals[st.v[1]] += wn;
        normals[st.v[2]] += wn;
    }
    for (auto& n : normals) {
        if (n.normSq() < 1e-18) n = {0.0, 1.0, 0.0};
        else n = n.normalized();
    }
}

std::vector<RibSpec> generateDefaultRibs(const InstrumentSpec& spec) {
    std::vector<RibSpec> out;
    int count = std::clamp(spec.ribCount, 0, 12);
    if (count == 0) return out;
    if (spec.bodyType == BodyGeneratorType::AcousticGuitarBody) {
        double rh = spec.ribHeightM;
        out.push_back({0.14, 0.16, 0.62, 0.84, 0.008, rh});
        if (count >= 2) out.push_back({0.14, 0.84, 0.62, 0.16, 0.008, rh});
        if (count >= 3) out.push_back({0.10, 0.24, 0.26, 0.76, 0.007, rh * 0.85});
        if (count >= 4) out.push_back({0.06, 0.30, 0.18, 0.70, 0.007, rh * 0.75});
        if (count >= 5) out.push_back({0.78, 0.18, 0.78, 0.82, 0.009, rh * 0.90});
        return out;
    }
    if (spec.bodyType == BodyGeneratorType::ArchedViolinBody) {
        out.push_back({0.14, 0.38, 0.86, 0.40, 0.006, spec.ribHeightM});
        if (count >= 2) out.push_back({0.42, 0.62, 0.52, 0.62, 0.006, spec.ribHeightM * 0.85});
        return out;
    }
    for (int i = 0; i < count; ++i) {
        double f = static_cast<double>(i + 1) / static_cast<double>(count + 1);
        RibSpec r;
        r.uStart = std::clamp(0.12 + f * 0.45, 0.05, 0.95);
        r.vStart = 0.08;
        r.uEnd = std::clamp(0.32 + f * 0.58, 0.05, 0.95);
        r.vEnd = 0.92;
        r.width = 0.014;
        r.height = spec.ribHeightM;
        out.push_back(r);
    }
    return out;
}

InstrumentSpec convertPresetToOutlineShell(const InstrumentSpec& src) {
    InstrumentSpec out = src;
    if (src.bodyType == BodyGeneratorType::OutlineShell && !src.outlineRadii.empty()) {
        return out;
    }

    const MeshData srcMesh = buildParametricInstrumentMesh(src);
    const bool rotate90 = (src.bodyType == BodyGeneratorType::AcousticGuitarBody ||
                           src.bodyType == BodyGeneratorType::ArchedViolinBody ||
                           src.bodyType == BodyGeneratorType::RectangularPlate);

    // Collect shell-plate boundary edges (appear only once in shellTriangles)
    std::map<std::pair<int, int>, int> edgeCount;
    std::vector<uint8_t> isShellVert(srcMesh.vertices.size(), 0);
    for (const auto& tri : srcMesh.shellTriangles) {
        for (int e = 0; e < 3; ++e) {
            int a = tri.v[e];
            int b = tri.v[(e + 1) % 3];
            isShellVert[static_cast<size_t>(a)] = 1;
            isShellVert[static_cast<size_t>(b)] = 1;
            edgeCount[{std::min(a, b), std::max(a, b)}]++;
        }
    }

    double minX = 1e18, maxX = -1e18, minZ = 1e18, maxZ = -1e18;
    for (size_t i = 0; i < srcMesh.vertices.size(); ++i) {
        if (!isShellVert[i]) continue;
        minX = std::min(minX, srcMesh.vertices[i].x);
        maxX = std::max(maxX, srcMesh.vertices[i].x);
        minZ = std::min(minZ, srcMesh.vertices[i].z);
        maxZ = std::max(maxZ, srcMesh.vertices[i].z);
    }
    if (minX > maxX) {
        minX = -src.lengthM * 0.5;
        maxX = src.lengthM * 0.5;
        minZ = -src.widthM * 0.5;
        maxZ = src.widthM * 0.5;
    }
    const double cx = 0.5 * (minX + maxX);
    const double cz = 0.5 * (minZ + maxZ);

    auto mapPt = [&](const Vec3& p) -> std::pair<double, double> {
        const double dx = p.x - cx;
        const double dz = p.z - cz;
        if (rotate90) return {dz, -dx};
        return {dx, dz};
    };

    struct Edge2D { double ax, az, bx, bz; };
    std::vector<Edge2D> edges;
    for (const auto& kv : edgeCount) {
        if (kv.second != 1) continue;
        auto [ax, az] = mapPt(srcMesh.vertices[static_cast<size_t>(kv.first.first)]);
        auto [bx, bz] = mapPt(srcMesh.vertices[static_cast<size_t>(kv.first.second)]);
        edges.push_back({ax, az, bx, bz});
    }

    constexpr int kN = 120;
    std::vector<double> rawR(kN, 0.0);
    for (int i = 0; i < kN; ++i) {
        const double th = (2.0 * kPi * static_cast<double>(i)) / static_cast<double>(kN);
        const double dx = std::sin(th);
        const double dz = -std::cos(th);
        double bestT = 0.0;
        for (const auto& e : edges) {
            const double ex = e.bx - e.ax;
            const double ez = e.bz - e.az;
            const double det = dx * (-ez) - dz * (-ex);
            if (std::abs(det) < 1e-12) continue;
            const double rhsX = e.ax;
            const double rhsZ = e.az;
            const double t = (rhsX * (-ez) - rhsZ * (-ex)) / det;
            const double u = (dx * rhsZ - dz * rhsX) / det;
            if (t > 1e-5 && u >= -1e-3 && u <= 1.0 + 1e-3) {
                bestT = std::max(bestT, t);
            }
        }
        rawR[static_cast<size_t>(i)] = bestT;
    }

    double maxR = 0.0;
    for (double v : rawR) maxR = std::max(maxR, v);
    if (maxR < 1e-4) {
        maxR = 0.5 * std::max(src.lengthM, 0.25);
        std::fill(rawR.begin(), rawR.end(), maxR);
    }

    out.bodyType = BodyGeneratorType::OutlineShell;
    out.lengthM = 2.0 * maxR;
    out.widthM = 2.0 * maxR;
    out.outlineMirror = (src.bodyType != BodyGeneratorType::GrandSoundboard);
    out.outlineRadii.resize(kN);
    for (int i = 0; i < kN; ++i) {
        double r = rawR[static_cast<size_t>(i)];
        if (r <= 1e-5) r = rawR[static_cast<size_t>((i + 1) % kN)];
        out.outlineRadii[static_cast<size_t>(i)] = std::clamp(r / maxR, 0.25, 1.0);
    }
    if (out.outlineMirror) {
        for (int i = 1; i < kN / 2; ++i) {
            const int j = kN - i;
            const double avg = 0.5 * (out.outlineRadii[static_cast<size_t>(i)] + out.outlineRadii[static_cast<size_t>(j)]);
            out.outlineRadii[static_cast<size_t>(i)] = avg;
            out.outlineRadii[static_cast<size_t>(j)] = avg;
        }
    }

    if (rotate90) {
        out.material.grainAngleDeg = std::fmod(src.material.grainAngleDeg + 90.0, 180.0);
    }

    std::vector<RibSpec> ribs = !src.ribs.empty() ? src.ribs : generateDefaultRibs(src);
    if (rotate90) {
        for (auto& r : ribs) {
            double u0 = r.uStart, v0 = r.vStart;
            double u1 = r.uEnd, v1 = r.vEnd;
            r.uStart = v0;
            r.vStart = 1.0 - u0;
            r.uEnd = v1;
            r.vEnd = 1.0 - u1;
        }
    }
    out.ribs = std::move(ribs);

    out.holes.clear();
    if (src.cavity.enabled && src.cavity.soundholeRadiusM > 0.004) {
        double su = src.cavity.soundholeU;
        double sv = src.cavity.soundholeV;
        if (src.bodyType == BodyGeneratorType::AcousticGuitarBody) {
            su = (src.cavity.soundholeU > 0.05 && src.cavity.soundholeU < 0.95) ? src.cavity.soundholeU : 0.63;
            sv = (src.cavity.soundholeV > 0.10 && src.cavity.soundholeV < 0.90) ? src.cavity.soundholeV : 0.50;
        }
        if (rotate90) {
            const double ru = sv;
            const double rv = 1.0 - su;
            su = ru;
            sv = rv;
        }
        out.cavity.soundholeU = su;
        out.cavity.soundholeV = sv;
        out.holes.push_back({su, sv, src.cavity.soundholeRadiusM});
    }

    if (rotate90 && src.stringNetwork.enabled) {
        const double bu = src.stringNetwork.bridgeU;
        const double bv = src.stringNetwork.bridgeV;
        out.stringNetwork.bridgeU = bv;
        out.stringNetwork.bridgeV = 1.0 - bu;
        const double au = src.stringNetwork.anchorU;
        const double av = src.stringNetwork.anchorV;
        out.stringNetwork.anchorU = av;
        out.stringNetwork.anchorV = 1.0 - au;
    }

    out.support.mode = (src.boundary == BoundaryCondition::FreeFree) ? SupportMode::Free : SupportMode::Rim;
    return out;
}

MeshData buildSpecimenBar(double lengthM, double widthM, double thicknessM, int nx, int ny, int nz) {
    MeshData mesh;
    mesh.topology = MeshTopologyKind::SolidTet;
    nx = std::max(nx, 1);
    ny = std::max(ny, 1);
    nz = std::max(nz, 1);
    auto vid = [&](int ix, int iy, int iz) { return (ix * (ny + 1) + iy) * (nz + 1) + iz; };
    mesh.vertices.resize(static_cast<size_t>((nx + 1) * (ny + 1) * (nz + 1)));
    for (int ix = 0; ix <= nx; ++ix) {
        for (int iy = 0; iy <= ny; ++iy) {
            for (int iz = 0; iz <= nz; ++iz) {
                mesh.vertices[static_cast<size_t>(vid(ix, iy, iz))] = {
                    (static_cast<double>(ix) / nx - 0.5) * lengthM,
                    (static_cast<double>(iy) / ny - 0.5) * thicknessM,
                    (static_cast<double>(iz) / nz - 0.5) * widthM};
            }
        }
    }
    for (int ix = 0; ix < nx; ++ix) {
        for (int iy = 0; iy < ny; ++iy) {
            for (int iz = 0; iz < nz; ++iz) {
                addHexAs6Tets(mesh, {vid(ix, iy, iz), vid(ix + 1, iy, iz), vid(ix, iy + 1, iz),
                                     vid(ix + 1, iy + 1, iz), vid(ix, iy, iz + 1), vid(ix + 1, iy, iz + 1),
                                     vid(ix, iy + 1, iz + 1), vid(ix + 1, iy + 1, iz + 1)});
            }
        }
    }
    extractBoundaryFacesFromTets(mesh);
    mesh.recomputeNormalsAndBounds();
    populateUVsFromBBox(mesh);
    mesh.pinnedVertices.assign(mesh.vertices.size(), 0);
    return mesh;
}

SpecimenDivisions suggestSpecimenBarDivisions(double lengthM, double widthM, double thicknessM, int refine) {
    refine = std::clamp(refine, 1, 4);
    const double t = std::max(thicknessM, 1e-6);
    SpecimenDivisions d;
    d.ny = 2 * refine;
    const double dy = t / d.ny;
    // Linear bricks put an error of about (k h)^2 / 12 on a bending mode of wavenumber k, so the divisions along the bar
    // matter more than the ones through it: bricks about three times longer than they are thick for a slender bar, and
    // never fewer than 80 per refinement step, which keeps the first ten bending modes of any bar within a few tenths of a
    // percent. A few divisions across the width keep the torsion and width-bending modes honest for a wide, thick strip.
    d.nx = std::clamp(static_cast<int>(std::lround(lengthM / (3.0 * dy))), 80 * refine, 160 * refine);
    d.nz = std::clamp(static_cast<int>(std::lround(widthM / (3.0 * dy))), 4 * refine, 24 * refine);
    return d;
}

MeshData buildSpecimenPlate(double lengthM, double widthM, double thicknessM, int nx, int nz) {
    MeshData mesh;
    mesh.topology = MeshTopologyKind::ThinShellAndRibs;
    nx = std::max(nx, 1);
    nz = std::max(nz, 1);
    auto vid = [&](int ix, int iz) { return ix * (nz + 1) + iz; };
    mesh.vertices.resize(static_cast<size_t>((nx + 1) * (nz + 1)));
    mesh.uvCoords.resize(mesh.vertices.size());
    mesh.pinnedVertices.assign(mesh.vertices.size(), 0);
    for (int ix = 0; ix <= nx; ++ix) {
        for (int iz = 0; iz <= nz; ++iz) {
            const double u = static_cast<double>(ix) / nx;
            const double v = static_cast<double>(iz) / nz;
            mesh.vertices[static_cast<size_t>(vid(ix, iz))] = {(u - 0.5) * lengthM, 0.0, (v - 0.5) * widthM};
            mesh.uvCoords[static_cast<size_t>(vid(ix, iz))] = {static_cast<float>(u), static_cast<float>(v)};
        }
    }
    auto addTri = [&](int a, int b, int c) {
        mesh.shellTriangles.push_back({{a, b, c}, thicknessM});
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
    mesh.recomputeNormalsAndBounds();
    return mesh;
}

SpecimenDivisions suggestSpecimenPlateDivisions(double lengthM, double widthM, double thicknessM, int refine) {
    (void)thicknessM;
    refine = std::clamp(refine, 1, 4);
    const double longSide = std::max(lengthM, widthM);
    const double cell = longSide / (36.0 * refine);
    SpecimenDivisions d;
    d.nx = std::clamp(static_cast<int>(std::lround(lengthM / cell)), 6, 160);
    d.nz = std::clamp(static_cast<int>(std::lround(widthM / cell)), 6, 160);
    return d;
}


MeshData buildParametricInstrumentMesh(const InstrumentSpec& spec) {
    MeshData mesh;
    switch (spec.bodyType) {
        case BodyGeneratorType::GrandSoundboard:
            buildGrandOrPlateShell(spec, mesh, true);
            break;
        case BodyGeneratorType::RectangularPlate:
            buildGrandOrPlateShell(spec, mesh, false);
            break;
        case BodyGeneratorType::RevolvedBell:
            if (!spec.latheRadii.empty()) {
                buildLatheBody(spec, mesh);
            } else {
                buildRevolvedBell(spec, mesh);
            }
            break;
        case BodyGeneratorType::LatheBody:
            buildLatheBody(spec, mesh);
            break;
        case BodyGeneratorType::ArchMarimbaBar:
            buildArchMarimbaBar(spec, mesh);
            break;
        case BodyGeneratorType::HollowBox:
        case BodyGeneratorType::CustomMesh:
            buildHollowBox(spec, mesh);
            break;
        case BodyGeneratorType::TubularBore:
            buildTubularBore(spec, mesh);
            break;
        case BodyGeneratorType::AcousticGuitarBody:
            buildAcousticGuitarBody(spec, mesh);
            break;
        case BodyGeneratorType::ArchedViolinBody:
            buildArchedViolinBody(spec, mesh);
            break;
        case BodyGeneratorType::OutlineShell:
            buildOutlineShell(spec, mesh);
            break;
    }

    // Universal fallback: allow attaching custom string sets to any body (bars, boxes, plates, bells, etc.)
    if (spec.stringNetwork.enabled && mesh.visualStrings.empty() && !mesh.vertices.empty()) {
        int count = std::clamp(spec.stringNetwork.numDisplayStrings, 1, 24);
        int bridgeVert = mesh.findNearestVertex(spec.stringNetwork.bridgeU, spec.stringNetwork.bridgeV);
        Vec3 bPos = mesh.vertices[static_cast<size_t>(std::clamp(bridgeVert, 0, static_cast<int>(mesh.vertices.size()) - 1))];
        double xMin = mesh.bbox.min.x;
        double xMax = mesh.bbox.max.x;
        double yTop = mesh.bbox.max.y + 0.016;
        double spanZ = std::max(mesh.bbox.max.z - mesh.bbox.min.z, 0.04);
        double spread = std::min(spanZ * 0.65, 0.08 + 0.015 * count);
        for (int s = 0; s < count; ++s) {
            double frac = count > 1 ? (static_cast<double>(s) / (count - 1) - 0.5) : 0.0;
            double zOff = frac * spread;
            Vec3 p0{xMin + (xMax - xMin) * 0.06, yTop, bPos.z * 0.4 + zOff};
            Vec3 p1{xMax - (xMax - xMin) * 0.06, yTop, bPos.z * 0.4 + zOff * 0.85};
            mesh.visualStrings.push_back({p0, p1, bridgeVert});
        }
    }
    return mesh;
}

} // namespace ff
