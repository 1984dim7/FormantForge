#include "formant/fem/AcousticRadiation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <queue>
#include <set>
#include <utility>

namespace ff {

namespace {

uint64_t makeEdgeKey(int a, int b) noexcept {
    const uint32_t u0 = static_cast<uint32_t>(std::min(a, b));
    const uint32_t u1 = static_cast<uint32_t>(std::max(a, b));
    return (static_cast<uint64_t>(u0) << 32) | static_cast<uint64_t>(u1);
}

double pointToSegmentDistSq(const Vec3& p, const Vec3& a, const Vec3& b) noexcept {
    const Vec3 ab = b - a;
    const double abLenSq = ab.dot(ab);
    if (abLenSq <= 1e-18) {
        const Vec3 pa = p - a;
        return pa.dot(pa);
    }
    const double t = std::clamp((p - a).dot(ab) / abLenSq, 0.0, 1.0);
    const Vec3 proj = a + ab * t;
    const Vec3 diff = p - proj;
    return diff.dot(diff);
}

template <typename NormalVelFn>
std::complex<double> evaluateTransfer(const MeshData& mesh,
                                      const RadiationPatchData& patches,
                                      double omega,
                                      const Vec3& micPos,
                                      double rhoAir,
                                      double cAir,
                                      NormalVelFn&& getTriVn) {
    if (omega <= 0.0 || cAir <= 0.0 || rhoAir <= 0.0) {
        return {0.0, 0.0};
    }
    const size_t nTri = mesh.surfaceTriangles.size();
    if (patches.triCentroids.size() != nTri ||
        patches.triNormals.size() != nTri ||
        patches.triDipoleLengthM.size() != nTri) {
        return {0.0, 0.0};
    }

    const double k = omega / cAir;
    std::complex<double> pTotal(0.0, 0.0);

    for (size_t t = 0; t < nTri; ++t) {
        const SurfaceTriangle& st = mesh.surfaceTriangles[t];
        if (!st.isRadiatingStructural || st.area <= 1e-12) continue;

        const double vn = getTriVn(st, t);
        if (vn == 0.0) continue;

        const Vec3 dVec = micPos - patches.triCentroids[t];
        const double R = std::max(dVec.norm(), 0.01);
        const Vec3& nHat = patches.triNormals[t];
        const double cosTheta = dVec.dot(nHat) / R;
        const double lDip = patches.triDipoleLengthM[t];

        const std::complex<double> expKr = std::polar(1.0, -k * R);
        const std::complex<double> G = expKr / (4.0 * kPi * R);
        const std::complex<double> dGdn = std::complex<double>(1.0 / R, k) * cosTheta * G;
        const std::complex<double> denom(1.0, k * lDip);

        if (patches.isOpenSheet) {
            const std::complex<double> deltaP = std::complex<double>(0.0, omega * rhoAir * vn * (2.0 * lDip)) / denom;
            pTotal += deltaP * dGdn * st.area;
        } else {
            const std::complex<double> pSurf = std::complex<double>(0.0, omega * rhoAir * vn * lDip) / denom;
            pTotal += (pSurf * dGdn + std::complex<double>(0.0, omega * rhoAir * vn) * G) * st.area;
        }
    }
    return pTotal;
}

} // namespace

RadiationPatchData precomputeRadiationPatches(const MeshData& mesh) {
    RadiationPatchData data;
    const size_t nTri = mesh.surfaceTriangles.size();
    data.triCentroids.resize(nTri);
    data.triNormals.resize(nTri);
    data.triDipoleLengthM.assign(nTri, 0.0);
    if (nTri == 0) {
        data.isOpenSheet = (mesh.topology == MeshTopologyKind::ThinShellAndRibs);
        return data;
    }

    const int nVerts = static_cast<int>(mesh.vertices.size());
    std::map<uint64_t, std::vector<size_t>> edgeToTris;

    for (size_t t = 0; t < nTri; ++t) {
        const SurfaceTriangle& st = mesh.surfaceTriangles[t];
        const Vec3 v0 = (st.v[0] >= 0 && st.v[0] < nVerts) ? mesh.vertices[static_cast<size_t>(st.v[0])] : Vec3{};
        const Vec3 v1 = (st.v[1] >= 0 && st.v[1] < nVerts) ? mesh.vertices[static_cast<size_t>(st.v[1])] : Vec3{};
        const Vec3 v2 = (st.v[2] >= 0 && st.v[2] < nVerts) ? mesh.vertices[static_cast<size_t>(st.v[2])] : Vec3{};

        data.triCentroids[t] = (v0 + v1 + v2) * (1.0 / 3.0);
        if (st.normal.norm() > 1e-9) {
            data.triNormals[t] = st.normal.normalized();
        } else {
            data.triNormals[t] = (v1 - v0).cross(v2 - v0).normalized();
        }

        if (!st.isRadiatingStructural) continue;
        for (int e = 0; e < 3; ++e) {
            const int a = st.v[e];
            const int b = st.v[(e + 1) % 3];
            if (a >= 0 && b >= 0) {
                edgeToTris[makeEdgeKey(a, b)].push_back(t);
            }
        }
    }

    size_t boundaryEdgeCount = 0;
    std::set<uint64_t> creaseEdges;
    const bool isThinShell = (mesh.topology == MeshTopologyKind::ThinShellAndRibs);

    for (const auto& [eKey, tris] : edgeToTris) {
        if (tris.size() == 1) {
            ++boundaryEdgeCount;
            creaseEdges.insert(eKey);
        } else if (!isThinShell && tris.size() >= 2) {
            bool isCrease = false;
            for (size_t i = 0; i < tris.size() && !isCrease; ++i) {
                for (size_t j = i + 1; j < tris.size(); ++j) {
                    if (data.triNormals[tris[i]].dot(data.triNormals[tris[j]]) < 0.7) {
                        isCrease = true;
                        break;
                    }
                }
            }
            if (isCrease) {
                creaseEdges.insert(eKey);
            }
        }
    }

    data.isOpenSheet = isThinShell && (boundaryEdgeCount > 0);

    // Partition surface triangles into connected smooth patches separated by boundary/crease edges.
    std::vector<int> triPatch(nTri, -1);
    std::vector<std::vector<size_t>> patches;
    std::queue<size_t> q;

    for (size_t start = 0; start < nTri; ++start) {
        if (!mesh.surfaceTriangles[start].isRadiatingStructural || triPatch[start] >= 0) continue;
        const int patchId = static_cast<int>(patches.size());
        patches.emplace_back();
        triPatch[start] = patchId;
        q.push(start);

        while (!q.empty()) {
            const size_t t = q.front();
            q.pop();
            patches[static_cast<size_t>(patchId)].push_back(t);

            const SurfaceTriangle& st = mesh.surfaceTriangles[t];
            for (int e = 0; e < 3; ++e) {
                const int a = st.v[e];
                const int b = st.v[(e + 1) % 3];
                if (a < 0 || b < 0) continue;
                const uint64_t eKey = makeEdgeKey(a, b);
                if (creaseEdges.count(eKey) != 0) continue;

                const auto& nbrs = edgeToTris[eKey];
                for (size_t nt : nbrs) {
                    if (triPatch[nt] < 0) {
                        triPatch[nt] = patchId;
                        q.push(nt);
                    }
                }
            }
        }
    }

    for (const auto& patchTris : patches) {
        std::set<std::pair<int, int>> patchBoundaryEdges;
        for (size_t t : patchTris) {
            const SurfaceTriangle& st = mesh.surfaceTriangles[t];
            for (int e = 0; e < 3; ++e) {
                const int a = st.v[e];
                const int b = st.v[(e + 1) % 3];
                if (a < 0 || b < 0) continue;
                const uint64_t eKey = makeEdgeKey(a, b);
                if (creaseEdges.count(eKey) != 0) {
                    patchBoundaryEdges.emplace(std::min(a, b), std::max(a, b));
                }
            }
        }

        if (!patchBoundaryEdges.empty()) {
            std::vector<double> dEdge(patchTris.size(), 0.0);
            double dMax = 0.0;
            for (size_t idx = 0; idx < patchTris.size(); ++idx) {
                const Vec3& c = data.triCentroids[patchTris[idx]];
                double minDistSq = 1e30;
                for (const auto& edge : patchBoundaryEdges) {
                    if (edge.first >= nVerts || edge.second >= nVerts) continue;
                    const Vec3& va = mesh.vertices[static_cast<size_t>(edge.first)];
                    const Vec3& vb = mesh.vertices[static_cast<size_t>(edge.second)];
                    minDistSq = std::min(minDistSq, pointToSegmentDistSq(c, va, vb));
                }
                const double d = std::sqrt(std::max(minDistSq, 0.0));
                dEdge[idx] = d;
                dMax = std::max(dMax, d);
            }
            for (size_t idx = 0; idx < patchTris.size(); ++idx) {
                const double d = dEdge[idx];
                data.triDipoleLengthM[patchTris[idx]] = std::sqrt(std::max(0.0, d * (2.0 * dMax - d)));
            }
        } else {
            double patchArea = 0.0;
            for (size_t t : patchTris) {
                patchArea += std::max(mesh.surfaceTriangles[t].area, 0.0);
            }
            const double aEff = std::sqrt(std::max(patchArea, 1e-12) / (4.0 * kPi));
            for (size_t t : patchTris) {
                data.triDipoleLengthM[t] = aEff;
            }
        }
    }

    return data;
}

std::complex<double> computeUnbaffledModeTransfer(const MeshData& mesh,
                                                 const RadiationPatchData& patches,
                                                 const std::vector<Vec3f>& vertexDisp3D,
                                                 double omega,
                                                 const Vec3& micPos,
                                                 double rhoAir,
                                                 double cAir) {
    const int nDisp = static_cast<int>(vertexDisp3D.size());
    return evaluateTransfer(mesh, patches, omega, micPos, rhoAir, cAir,
                            [&](const SurfaceTriangle& st, size_t t) -> double {
                                Vec3 uAvg{};
                                int cnt = 0;
                                for (int k = 0; k < 3; ++k) {
                                    const int vid = st.v[k];
                                    if (vid >= 0 && vid < nDisp) {
                                        const Vec3f& u = vertexDisp3D[static_cast<size_t>(vid)];
                                        uAvg.x += static_cast<double>(u.x);
                                        uAvg.y += static_cast<double>(u.y);
                                        uAvg.z += static_cast<double>(u.z);
                                        ++cnt;
                                    }
                                }
                                if (cnt == 0) return 0.0;
                                uAvg = uAvg * (1.0 / static_cast<double>(cnt));
                                return uAvg.dot(patches.triNormals[t]);
                            });
}

std::complex<double> computeUnbaffledModeTransferScalar(const MeshData& mesh,
                                                       const RadiationPatchData& patches,
                                                       const std::vector<float>& vertexNormalVel,
                                                       double omega,
                                                       const Vec3& micPos,
                                                       double rhoAir,
                                                       double cAir) {
    const int nVel = static_cast<int>(vertexNormalVel.size());
    return evaluateTransfer(mesh, patches, omega, micPos, rhoAir, cAir,
                            [&](const SurfaceTriangle& st, size_t /*t*/) -> double {
                                double sum = 0.0;
                                int cnt = 0;
                                for (int k = 0; k < 3; ++k) {
                                    const int vid = st.v[k];
                                    if (vid >= 0 && vid < nVel) {
                                        sum += static_cast<double>(vertexNormalVel[static_cast<size_t>(vid)]);
                                        ++cnt;
                                    }
                                }
                                return (cnt > 0) ? (sum / static_cast<double>(cnt)) : 0.0;
                            });
}

} // namespace ff
