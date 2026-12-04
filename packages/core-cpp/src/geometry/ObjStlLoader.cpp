#include "formant/geometry/ObjStlLoader.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <sstream>
#include <vector>

namespace ff {

namespace {

struct RawTri {
    Vec3 a, b, c;
};

int addHexAs6Tets(MeshData& mesh, const std::array<int, 8>& c) {
    HexElementData hex;
    for (int i = 0; i < 8; ++i) hex.v[i] = c[static_cast<size_t>(i)];
    mesh.hexes.push_back(hex);
    static constexpr int kTets[6][4] = {
        {0, 1, 3, 7}, {0, 1, 7, 5}, {0, 4, 5, 7},
        {0, 4, 7, 6}, {0, 2, 6, 7}, {0, 2, 3, 7}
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

double pointToTriangleDistSq(const Vec3& p, const RawTri& t) {
    Vec3 ab = t.b - t.a;
    Vec3 ac = t.c - t.a;
    Vec3 ap = p - t.a;
    double d1 = ab.dot(ap), d2 = ac.dot(ap);
    if (d1 <= 0.0 && d2 <= 0.0) return (p - t.a).normSq();

    Vec3 bp = p - t.b;
    double d3 = ab.dot(bp), d4 = ac.dot(bp);
    if (d3 >= 0.0 && d4 <= d3) return (p - t.b).normSq();

    double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        double v = d1 / (d1 - d3);
        return (p - (t.a + ab * v)).normSq();
    }

    Vec3 cp = p - t.c;
    double d5 = ab.dot(cp), d6 = ac.dot(cp);
    if (d6 >= 0.0 && d5 <= d6) return (p - t.c).normSq();

    double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        double w = d2 / (d2 - d6);
        return (p - (t.a + ac * w)).normSq();
    }

    double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) {
        double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return (p - (t.b + (t.c - t.b) * w)).normSq();
    }

    double denom = 1.0 / (va + vb + vc);
    double v = vb * denom;
    double w = vc * denom;
    Vec3 proj = t.a + ab * v + ac * w;
    return (p - proj).normSq();
}

bool rayIntersectsTriangle(const Vec3& orig, const Vec3& dir, const RawTri& t) {
    constexpr double eps = 1e-10;
    Vec3 e1 = t.b - t.a;
    Vec3 e2 = t.c - t.a;
    Vec3 pvec = dir.cross(e2);
    double det = e1.dot(pvec);
    if (std::abs(det) < eps) return false;
    double invDet = 1.0 / det;
    Vec3 tvec = orig - t.a;
    double u = tvec.dot(pvec) * invDet;
    if (u < 0.0 || u > 1.0) return false;
    Vec3 qvec = tvec.cross(e1);
    double v = dir.dot(qvec) * invDet;
    if (v < 0.0 || u + v > 1.0) return false;
    double dist = e2.dot(qvec) * invDet;
    return dist > eps;
}

std::vector<RawTri> parseObj(const std::string& text) {
    std::vector<Vec3> verts;
    std::vector<RawTri> tris;
    std::istringstream iss(text);
    std::string line;

    while (std::getline(iss, line)) {
        if (line.size() < 2) continue;
        if (line[0] == 'v' && std::isspace(static_cast<unsigned char>(line[1]))) {
            std::istringstream ls(line.substr(2));
            Vec3 p;
            if (ls >> p.x >> p.y >> p.z) verts.push_back(p);
        } else if (line[0] == 'f' && std::isspace(static_cast<unsigned char>(line[1]))) {
            std::istringstream ls(line.substr(2));
            std::vector<int> idx;
            std::string tok;
            while (ls >> tok) {
                size_t slash = tok.find('/');
                std::string numStr = (slash == std::string::npos) ? tok : tok.substr(0, slash);
                if (numStr.empty()) continue;
                int vi = std::stoi(numStr);
                if (vi < 0) vi = static_cast<int>(verts.size()) + vi;
                else vi -= 1;
                if (vi >= 0 && vi < static_cast<int>(verts.size())) idx.push_back(vi);
            }
            for (size_t k = 1; k + 1 < idx.size(); ++k) {
                tris.push_back({verts[idx[0]], verts[idx[k]], verts[idx[k + 1]]});
            }
        }
    }
    return tris;
}

std::vector<RawTri> parseStl(const uint8_t* data, size_t size) {
    std::vector<RawTri> tris;
    if (size >= 84) {
        uint32_t count = 0;
        std::memcpy(&count, data + 80, 4);
        size_t expected = 84 + static_cast<size_t>(count) * 50;
        if (expected == size && count > 0 && count < 500000) {
            tris.reserve(count);
            for (uint32_t i = 0; i < count; ++i) {
                const uint8_t* rec = data + 84 + static_cast<size_t>(i) * 50;
                float f[12];
                std::memcpy(f, rec, 48);
                tris.push_back({
                    {f[3], f[4], f[5]},
                    {f[6], f[7], f[8]},
                    {f[9], f[10], f[11]}
                });
            }
            return tris;
        }
    }

    // ASCII STL fallback
    std::string text(reinterpret_cast<const char*>(data), size);
    std::istringstream iss(text);
    std::string word;
    std::vector<Vec3> vtx;
    while (iss >> word) {
        if (word == "vertex") {
            Vec3 p;
            if (iss >> p.x >> p.y >> p.z) {
                vtx.push_back(p);
                if (vtx.size() == 3) {
                    tris.push_back({vtx[0], vtx[1], vtx[2]});
                    vtx.clear();
                }
            }
        }
    }
    return tris;
}

} // namespace

bool loadObjOrStlFromMemory(const uint8_t* data,
                            size_t sizeBytes,
                            const std::string& filenameHint,
                            double targetSizeM,
                            int voxelResolution,
                            BoundaryCondition bc,
                            MeshData& outMesh,
                            std::string& outError) {
    outMesh = MeshData{};
    outMesh.topology = MeshTopologyKind::SolidTet;

    if (!data || sizeBytes == 0) {
        outError = "Empty mesh buffer";
        return false;
    }

    std::string lower = filenameHint;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    std::vector<RawTri> tris;
    if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".stl") {
        tris = parseStl(data, sizeBytes);
    } else {
        std::string txt(reinterpret_cast<const char*>(data), sizeBytes);
        tris = parseObj(txt);
    }

    if (tris.empty()) {
        outError = "No triangles parsed from OBJ/STL file";
        return false;
    }

    BoundingBox rawBox;
    for (const auto& t : tris) {
        rawBox.expand(t.a);
        rawBox.expand(t.b);
        rawBox.expand(t.c);
    }
    Vec3 ext = rawBox.size();
    double maxDim = std::max({ext.x, ext.y, ext.z, 1e-9});
    double scale = std::max(targetSizeM, 0.05) / maxDim;
    Vec3 center = rawBox.center();

    for (auto& t : tris) {
        t.a = (t.a - center) * scale;
        t.b = (t.b - center) * scale;
        t.c = (t.c - center) * scale;
    }

    Vec3 scaledExt = ext * scale;
    int res = std::clamp(voxelResolution, 5, 16);
    double h = (maxDim * scale) / static_cast<double>(res);
    int nx = std::max(2, static_cast<int>(std::ceil(scaledExt.x / h)));
    int ny = std::max(2, static_cast<int>(std::ceil(scaledExt.y / h)));
    int nz = std::max(2, static_cast<int>(std::ceil(scaledExt.z / h)));

    Vec3 origin = scaledExt * -0.5;
    double dx = scaledExt.x / nx;
    double dy = scaledExt.y / ny;
    double dz = scaledExt.z / nz;
    double shellThreshSq = 0.58 * (dx * dx + dy * dy + dz * dz);
    Vec3 rayDir = Vec3{1.0, 0.314159, 0.271828}.normalized();

    // Detect whether the triangle soup forms a closed 2-manifold so solid meshes avoid ~0.76 voxel dilation.
    bool isClosedManifold = false;
    {
        using QVert = std::array<int64_t, 3>;
        const double invQ = 1.0e5 / std::max(maxDim * scale, 1e-9);
        auto quant = [&](const Vec3& v) -> QVert {
            return {
                static_cast<int64_t>(std::llround(v.x * invQ)),
                static_cast<int64_t>(std::llround(v.y * invQ)),
                static_cast<int64_t>(std::llround(v.z * invQ))
            };
        };
        std::map<std::pair<QVert, QVert>, int> edgeCount;
        for (const auto& t : tris) {
            const QVert qv[3] = {quant(t.a), quant(t.b), quant(t.c)};
            for (int e = 0; e < 3; ++e) {
                QVert a = qv[e];
                QVert b = qv[(e + 1) % 3];
                if (b < a) std::swap(a, b);
                if (a != b) edgeCount[{a, b}]++;
            }
        }
        if (!edgeCount.empty()) {
            isClosedManifold = true;
            for (const auto& kv : edgeCount) {
                if (kv.second != 2) {
                    isClosedManifold = false;
                    break;
                }
            }
        }
    }

    std::map<std::array<int, 3>, int> vMap;
    auto getVert = [&](int ix, int iy, int iz) -> int {
        std::array<int, 3> key{ix, iy, iz};
        auto it = vMap.find(key);
        if (it != vMap.end()) return it->second;
        int id = static_cast<int>(outMesh.vertices.size());
        outMesh.vertices.push_back({
            origin.x + ix * dx,
            origin.y + iy * dy,
            origin.z + iz * dz
        });
        vMap[key] = id;
        return id;
    };

    auto voxelize = [&](bool useShellBand) {
        outMesh.vertices.clear();
        outMesh.hexes.clear();
        outMesh.tets.clear();
        vMap.clear();
        for (int ix = 0; ix < nx; ++ix) {
            for (int iy = 0; iy < ny; ++iy) {
                for (int iz = 0; iz < nz; ++iz) {
                    Vec3 p{
                        origin.x + (ix + 0.5) * dx,
                        origin.y + (iy + 0.5) * dy,
                        origin.z + (iz + 0.5) * dz
                    };
                    bool occupied = false;
                    if (useShellBand) {
                        for (const auto& t : tris) {
                            if (pointToTriangleDistSq(p, t) <= shellThreshSq) {
                                occupied = true;
                                break;
                            }
                        }
                    }
                    if (!occupied) {
                        int hits = 0;
                        for (const auto& t : tris) {
                            if (rayIntersectsTriangle(p, rayDir, t)) hits++;
                        }
                        if ((hits % 2) == 1) occupied = true;
                    }
                    if (!occupied) continue;

                    std::array<int, 8> c = {
                        getVert(ix, iy, iz),     getVert(ix + 1, iy, iz),
                        getVert(ix, iy + 1, iz), getVert(ix + 1, iy + 1, iz),
                        getVert(ix, iy, iz + 1), getVert(ix + 1, iy, iz + 1),
                        getVert(ix, iy + 1, iz + 1), getVert(ix + 1, iy + 1, iz + 1)
                    };
                    addHexAs6Tets(outMesh, c);
                }
            }
        }
    };

    voxelize(!isClosedManifold);
    if (isClosedManifold && outMesh.tets.empty()) {
        voxelize(true);
    }

    if (outMesh.tets.empty()) {
        outError = "Voxel tetrahedralization produced zero elements";
        return false;
    }

    // Extract boundary triangles
    struct FaceKey {
        int v[3];
        bool operator<(const FaceKey& o) const {
            if (v[0] != o.v[0]) return v[0] < o.v[0];
            if (v[1] != o.v[1]) return v[1] < o.v[1];
            return v[2] < o.v[2];
        }
    };
    struct FaceEntry { int v[3]; int opp; int count = 0; };
    std::map<FaceKey, FaceEntry> faceMap;
    static constexpr int kFaces[4][4] = {{0,2,1,3},{0,1,3,2},{1,2,3,0},{0,3,2,1}};

    for (const auto& tet : outMesh.tets) {
        for (int f = 0; f < 4; ++f) {
            int a = tet.v[kFaces[f][0]], b = tet.v[kFaces[f][1]], c = tet.v[kFaces[f][2]], opp = tet.v[kFaces[f][3]];
            int s[3] = {a, b, c};
            std::sort(s, s + 3);
            auto& entry = faceMap[FaceKey{{s[0], s[1], s[2]}}];
            if (entry.count == 0) { entry.v[0]=a; entry.v[1]=b; entry.v[2]=c; entry.opp=opp; }
            entry.count++;
        }
    }
    for (const auto& kv : faceMap) {
        if (kv.second.count != 1) continue;
        int a = kv.second.v[0], b = kv.second.v[1], c = kv.second.v[2], opp = kv.second.opp;
        Vec3 n = (outMesh.vertices[b] - outMesh.vertices[a]).cross(outMesh.vertices[c] - outMesh.vertices[a]);
        if (n.dot(outMesh.vertices[opp] - outMesh.vertices[a]) > 0.0) { std::swap(b, c); n = n * -1.0; }
        double area = 0.5 * n.norm();
        if (area > 1e-14) {
            outMesh.surfaceTriangles.push_back({{a, b, c}, n * (0.5 / area), area});
        }
    }

    outMesh.recomputeNormalsAndBounds();
    outMesh.uvCoords.resize(outMesh.vertices.size());
    Vec3 sz = outMesh.bbox.size();
    for (size_t i = 0; i < outMesh.vertices.size(); ++i) {
        outMesh.uvCoords[i] = {
            static_cast<float>((outMesh.vertices[i].x - outMesh.bbox.min.x) / std::max(sz.x, 1e-6)),
            static_cast<float>((outMesh.vertices[i].z - outMesh.bbox.min.z) / std::max(sz.z, 1e-6))
        };
    }

    outMesh.pinnedVertices.assign(outMesh.vertices.size(), 0);
    if (bc != BoundaryCondition::FreeFree) {
        double epsY = std::max(sz.y * 0.1, 1e-4);
        for (size_t i = 0; i < outMesh.vertices.size(); ++i) {
            if (std::abs(outMesh.vertices[i].y - outMesh.bbox.max.y) < epsY) {
                outMesh.pinnedVertices[i] = 1;
            }
        }
    }
    return true;
}

} // namespace ff
