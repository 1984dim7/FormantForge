#include "formant/geometry/ParametricBuilders.hpp"
#include <algorithm>
#include <cmath>
#include <map>

namespace ff {

namespace {

int addHexAs6Tets(MeshData& mesh, const std::array<int, 8>& c) {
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

void applyBoundaryCondition(MeshData& mesh, BoundaryCondition bc) {
    mesh.pinnedVertices.assign(mesh.vertices.size(), 0);
    const Vec3 sz = mesh.bbox.size();
    const double epsX = std::max(sz.x * 0.055, 1e-4);
    const double epsY = std::max(sz.y * 0.08, 1e-4);
    const double epsZ = std::max(sz.z * 0.055, 1e-4);

    if (bc == BoundaryCondition::FreeFree) return;

    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        const Vec3& p = mesh.vertices[i];
        bool pin = false;
        if (bc == BoundaryCondition::ClampedRim || bc == BoundaryCondition::PinnedEdges) {
            if (std::abs(p.x - mesh.bbox.min.x) < epsX || std::abs(p.x - mesh.bbox.max.x) < epsX ||
                std::abs(p.z - mesh.bbox.min.z) < epsZ || std::abs(p.z - mesh.bbox.max.z) < epsZ) {
                pin = true;
            }
        } else if (bc == BoundaryCondition::MarimbaNodes) {
            double u = (p.x - mesh.bbox.min.x) / std::max(sz.x, 1e-6);
            if (std::abs(u - 0.224) < 0.032 || std::abs(u - 0.776) < 0.032) {
                pin = true;
            }
        } else if (bc == BoundaryCondition::BottomMount) {
            // For revolved bell/bowl: top crown or bottom foot mount
            if (std::abs(p.y - mesh.bbox.max.y) < epsY * 1.1) {
                pin = true;
            }
        }
        mesh.pinnedVertices[i] = pin ? 1 : 0;
    }
}

void addGridRibSegments(MeshData& mesh,
                        const std::vector<std::vector<int>>& grid,
                        int nx,
                        int nz,
                        const std::vector<RibSpec>& ribs,
                        double stiffnessScale) {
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
                mesh.ribSegments.push_back({prevV, curV, r.width, r.height, stiffnessScale});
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
                double localThick = std::max(0.0012, spec.thicknessM * (1.0 + (taper - 1.0) * rNormSq));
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
    if (spec.boundary != BoundaryCondition::FreeFree) {
        for (int ix = 0; ix <= nx; ++ix) {
            for (int iz = 0; iz <= nz; ++iz) {
                bool onRim = (ix == 0 || ix == nx || iz == 0 || iz == nz);
                if (onRim) {
                    mesh.pinnedVertices[grid[ix][iz]] = 1;
                }
            }
        }
    }

    // Add structural ribs along diagonal spruce soundboard lines
    std::vector<RibSpec> ribs = spec.ribs.empty() ? generateDefaultRibs(spec) : spec.ribs;
    addGridRibSegments(mesh, grid, nx, nz, ribs, spec.ribStiffnessScale);

    // Add coupled visual strings spanning from anchor rim to soundboard bridge
    if (spec.stringNetwork.enabled) {
        int count = std::clamp(spec.stringNetwork.numDisplayStrings, 4, 48);
        for (int s = 0; s < count; ++s) {
            double frac = static_cast<double>(s) / std::max(count - 1, 1);
            // Bass strings longer (left), treble strings shorter (right)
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
}

void buildRevolvedBell(const InstrumentSpec& spec, MeshData& mesh) {
    mesh.topology = MeshTopologyKind::SolidTet;
    const double H = std::max(spec.lengthM, 0.12);
    const double R = std::max(spec.widthM * 0.5, 0.06);
    const double wall = std::clamp(spec.thicknessM, 0.005, R * 0.32);
    const int nTheta = std::clamp(spec.meshDensity + 2, 12, 24);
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
    populateUVsFromBBox(mesh);
    applyBoundaryCondition(mesh, spec.boundary);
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
        double localT = T * (1.0 - undercut * archSpan);
        for (int iy = 0; iy <= ny; ++iy) {
            double v = static_cast<double>(iy) / ny;
            double y = (T * 0.5) - (1.0 - v) * localT;
            for (int iz = 0; iz <= nz; ++iz) {
                double w = static_cast<double>(iz) / nz;
                double z = (w - 0.5) * W;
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

    const int nTheta = std::clamp(spec.meshDensity, 10, 18);
    const int nLen = std::clamp(spec.meshDensity, 12, 18);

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
            if (topStrip && (il == 2 || il == nLen / 2 || il == nLen / 2 + 2 || il == nLen - 4)) {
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
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        if (!used[i]) mesh.pinnedVertices[i] = 1;
    }

    if (bc != BoundaryCondition::FreeFree) {
        for (int ix = 0; ix <= nx; ++ix) {
            for (int iz = 0; iz <= nz; ++iz) {
                if (ix == 0 || ix == nx || iz == 0 || iz == nz) {
                    mesh.pinnedVertices[static_cast<size_t>(grid[ix][iz])] = 1;
                }
            }
        }
    }
}

void buildAcousticGuitarBody(const InstrumentSpec& spec, MeshData& mesh) {
    mesh.topology = MeshTopologyKind::ThinShellAndRibs;
    const int nx = std::clamp(spec.meshDensity + 6, 16, 26);
    const int nz = std::clamp(spec.meshDensity + 2, 12, 20);
    const double L = std::max(spec.lengthM, 0.25);
    const double W = std::max(spec.widthM, 0.20);
    const double arch = spec.archHeightM;
    const double waist = std::clamp(spec.waistCurve, 0.0, 1.0);

    std::vector<std::vector<int>> grid(nx + 1, std::vector<int>(nz + 1, -1));
    for (int ix = 0; ix <= nx; ++ix) {
        double u = static_cast<double>(ix) / nx;
        // Figure-8 acoustic guitar outline: wide lower bout (u~0.28), pinched waist (u~0.62), upper bout (u~0.84)
        double lowerBout = std::exp(-std::pow((u - 0.28) / 0.21, 2.0));
        double upperBout = 0.78 * std::exp(-std::pow((u - 0.82) / 0.16, 2.0));
        double shoulder = std::pow(std::sin(kPi * std::clamp(u, 0.01, 0.99)), 0.34);
        double halfWidthFactor = shoulder * (0.42 + 0.58 * std::max(lowerBout, upperBout));
        double waistPinch = 1.0 - (0.34 * waist) * std::exp(-std::pow((u - 0.62) / 0.11, 2.0));
        double localW = W * std::clamp(halfWidthFactor * waistPinch, 0.24, 1.02);

        for (int iz = 0; iz <= nz; ++iz) {
            double v = static_cast<double>(iz) / nz;
            double x = (u - 0.5) * L;
            double z = (v - 0.5) * localW;
            double rNorm = std::hypot((u - 0.46) * 1.7, (v - 0.5) * 1.7);
            double y = arch * std::max(0.0, 1.0 - rNorm * rNorm);

            int vid = static_cast<int>(mesh.vertices.size());
            mesh.vertices.push_back({x, y, z});
            mesh.uvCoords.push_back({static_cast<float>(u), static_cast<float>(v)});
            grid[ix][iz] = vid;
        }
    }

    const bool hasHole = spec.cavity.enabled && spec.cavity.soundholeRadiusM > 0.005;
    const double holeU = (spec.cavity.soundholeU > 0.05 && spec.cavity.soundholeU < 0.95) ? spec.cavity.soundholeU : 0.63;
    const double holeV = (spec.cavity.soundholeV > 0.10 && spec.cavity.soundholeV < 0.90) ? spec.cavity.soundholeV : 0.50;
    const double holeR = spec.cavity.soundholeRadiusM;
    const double hx = (holeU - 0.5) * L;
    const double hz = (holeV - 0.5) * W;

    for (int ix = 0; ix < nx; ++ix) {
        for (int iz = 0; iz < nz; ++iz) {
            int a = grid[ix][iz];
            int b = grid[ix + 1][iz];
            int c = grid[ix + 1][iz + 1];
            int d = grid[ix][iz + 1];

            auto addTri = [&](int v0, int v1, int v2) {
                if (hasHole) {
                    double cx = (mesh.vertices[v0].x + mesh.vertices[v1].x + mesh.vertices[v2].x) / 3.0;
                    double cz = (mesh.vertices[v0].z + mesh.vertices[v1].z + mesh.vertices[v2].z) / 3.0;
                    if (std::hypot(cx - hx, cz - hz) < holeR) return;
                }
                double uMid = (mesh.uvCoords[v0][0] + mesh.uvCoords[v1][0] + mesh.uvCoords[v2][0]) / 3.0;
                double vMid = (mesh.uvCoords[v0][1] + mesh.uvCoords[v1][1] + mesh.uvCoords[v2][1]) / 3.0;
                double rNormSq = std::min(1.0, ((uMid - 0.5) * (uMid - 0.5) + (vMid - 0.5) * (vMid - 0.5)) * 4.0);
                double taper = std::clamp(spec.edgeTaperRatio, 0.35, 1.2);
                double localThick = std::max(0.0012, spec.thicknessM * (1.0 + (taper - 1.0) * rNormSq));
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
    addGridRibSegments(mesh, grid, nx, nz, ribs, spec.ribStiffnessScale);
    finalizeShellBoundaryAndOrphans(mesh, grid, nx, nz, spec.boundary);

    if (spec.stringNetwork.enabled) {
        int count = std::clamp(spec.stringNetwork.numDisplayStrings, 4, 12);
        for (int s = 0; s < count; ++s) {
            double frac = static_cast<double>(s) / std::max(count - 1, 1);
            double uBridge = std::clamp(spec.stringNetwork.bridgeU, 0.15, 0.55);
            double vBridge = std::clamp(spec.stringNetwork.bridgeV + (frac - 0.5) * 0.14, 0.15, 0.85);
            double uNeck = 0.96;
            double vNeck = std::clamp(0.50 + (frac - 0.5) * 0.10, 0.20, 0.80);

            int va = grid[std::clamp(static_cast<int>(std::round(uBridge * nx)), 0, nx)]
                         [std::clamp(static_cast<int>(std::round(vBridge * nz)), 0, nz)];
            int vb = grid[std::clamp(static_cast<int>(std::round(uNeck * nx)), 0, nx)]
                         [std::clamp(static_cast<int>(std::round(vNeck * nz)), 0, nz)];
            Vec3 p0 = mesh.vertices[va] + Vec3{0.0, 0.012, 0.0};
            Vec3 p1 = mesh.vertices[vb] + Vec3{0.0, 0.014, 0.0};
            mesh.visualStrings.push_back({p0, p1, va});
        }
    }
}

void buildArchedViolinBody(const InstrumentSpec& spec, MeshData& mesh) {
    mesh.topology = MeshTopologyKind::ThinShellAndRibs;
    const int nx = std::clamp(spec.meshDensity, 10, 22);
    const int nz = std::clamp(spec.meshDensity - 2, 8, 18);
    const double L = std::max(spec.lengthM, 0.22);
    const double W = std::max(spec.widthM, 0.14);
    const double arch = std::max(spec.archHeightM, 0.008);
    const double waist = std::clamp(spec.waistCurve, 0.0, 1.0);

    std::vector<std::vector<int>> grid(nx + 1, std::vector<int>(nz + 1, -1));
    for (int ix = 0; ix <= nx; ++ix) {
        double u = static_cast<double>(ix) / nx;
        // Violin/cello outline: rounded lower bout (u~0.24), deep C-bout waist (u~0.51), upper bout (u~0.80)
        double lowerBout = std::exp(-std::pow((u - 0.24) / 0.18, 2.0));
        double upperBout = 0.80 * std::exp(-std::pow((u - 0.80) / 0.16, 2.0));
        double cBoutDip = 1.0 - (0.48 * waist + 0.12) * std::exp(-std::pow((u - 0.51) / 0.10, 2.0));
        double shoulder = std::pow(std::sin(kPi * std::clamp(u, 0.01, 0.99)), 0.30);
        double localW = W * std::clamp(shoulder * (0.36 + 0.64 * std::max(lowerBout, upperBout)) * cBoutDip, 0.24, 1.04);

        for (int iz = 0; iz <= nz; ++iz) {
            double v = static_cast<double>(iz) / nz;
            double x = (u - 0.5) * L;
            double z = (v - 0.5) * localW;
            // Carved spruce belly arch
            double archLong = std::pow(std::sin(kPi * u), 0.85);
            double archCross = std::pow(std::max(0.0, std::cos(kPi * (v - 0.5))), 1.15);
            double y = arch * archLong * archCross;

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
                    // Dual symmetric f-hole slots flanking the bridge in UV space
                    bool inUpperF = (uMid > 0.41 && uMid < 0.58) && (std::abs(vMid - (0.29 - (uMid - 0.49) * 0.25)) < 0.042);
                    bool inLowerF = (uMid > 0.41 && uMid < 0.58) && (std::abs(vMid - (0.71 + (uMid - 0.49) * 0.25)) < 0.042);
                    if (inUpperF || inLowerF) return;
                }
                double rNormSq = std::min(1.0, ((uMid - 0.5) * (uMid - 0.5) + (vMid - 0.5) * (vMid - 0.5)) * 4.0);
                double taper = std::clamp(spec.edgeTaperRatio, 0.35, 1.2);
                double localThick = std::max(0.0012, spec.thicknessM * (1.0 + (taper - 1.0) * rNormSq));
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
    addGridRibSegments(mesh, grid, nx, nz, ribs, spec.ribStiffnessScale);
    finalizeShellBoundaryAndOrphans(mesh, grid, nx, nz, spec.boundary);

    if (spec.stringNetwork.enabled) {
        int count = std::clamp(spec.stringNetwork.numDisplayStrings, 4, 8);
        for (int s = 0; s < count; ++s) {
            double frac = static_cast<double>(s) / std::max(count - 1, 1);
            double uTail = 0.14;
            double vTail = std::clamp(0.50 + (frac - 0.5) * 0.09, 0.25, 0.75);
            double uBridge = std::clamp(spec.stringNetwork.bridgeU, 0.35, 0.62);
            double vBridge = std::clamp(spec.stringNetwork.bridgeV + (frac - 0.5) * 0.14, 0.25, 0.75);
            double uNeck = 0.96;
            double vNeck = std::clamp(0.50 + (frac - 0.5) * 0.08, 0.25, 0.75);

            int vt = grid[std::clamp(static_cast<int>(std::round(uTail * nx)), 0, nx)]
                         [std::clamp(static_cast<int>(std::round(vTail * nz)), 0, nz)];
            int vb = grid[std::clamp(static_cast<int>(std::round(uBridge * nx)), 0, nx)]
                         [std::clamp(static_cast<int>(std::round(vBridge * nz)), 0, nz)];
            int vn = grid[std::clamp(static_cast<int>(std::round(uNeck * nx)), 0, nx)]
                         [std::clamp(static_cast<int>(std::round(vNeck * nz)), 0, nz)];
            Vec3 pTail = mesh.vertices[vt] + Vec3{0.0, 0.010, 0.0};
            Vec3 pBridge = mesh.vertices[vb] + Vec3{0.0, 0.022, 0.0};
            Vec3 pNeck = mesh.vertices[vn] + Vec3{0.0, 0.014, 0.0};
            mesh.visualStrings.push_back({pTail, pBridge, vb});
            mesh.visualStrings.push_back({pBridge, pNeck, vb});
        }
    }
}

} // namespace

int MeshData::findNearestVertex(double u, double v) const {
    if (vertices.empty()) return 0;
    int best = 0;
    double bestDist = 1e18;
    for (size_t i = 0; i < uvCoords.size() && i < vertices.size(); ++i) {
        double du = uvCoords[i][0] - u;
        double dv = uvCoords[i][1] - v;
        double d2 = du * du + dv * dv;
        if (d2 < bestDist) {
            bestDist = d2;
            best = static_cast<int>(i);
        }
    }
    return best;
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
            buildRevolvedBell(spec, mesh);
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
    }
    return mesh;
}

} // namespace ff
