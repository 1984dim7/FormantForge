#include "Mesh3D.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

namespace ff {

namespace {

double signedTetVolume(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) {
    return (b - a).dot((c - a).cross(d - a)) / 6.0;
}

void addTetSafe(TetMesh& mesh, int i0, int i1, int i2, int i3) {
    double vol = signedTetVolume(mesh.vertices[i0], mesh.vertices[i1],
                                 mesh.vertices[i2], mesh.vertices[i3]);
    if (std::abs(vol) < 1e-16) return;
    if (vol < 0.0) {
        std::swap(i2, i3);
    }
    mesh.tets.push_back(Tet{{i0, i1, i2, i3}});
}

// Conformal Kuhn 6-tetrahedra decomposition of a hexahedron.
// Vertex numbering:
//   v000 = c[0], v100 = c[1], v010 = c[2], v110 = c[3]
//   v001 = c[4], v101 = c[5], v011 = c[6], v111 = c[7]
void addHexAs6Tets(TetMesh& mesh, const std::array<int, 8>& c) {
    // 6 permutations of (x, y, z) paths from 000 to 111
    addTetSafe(mesh, c[0], c[1], c[3], c[7]); // x, y, z
    addTetSafe(mesh, c[0], c[1], c[5], c[7]); // x, z, y
    addTetSafe(mesh, c[0], c[2], c[3], c[7]); // y, x, z
    addTetSafe(mesh, c[0], c[2], c[6], c[7]); // y, z, x
    addTetSafe(mesh, c[0], c[4], c[5], c[7]); // z, x, y
    addTetSafe(mesh, c[0], c[4], c[6], c[7]); // z, y, x
}

struct FaceKey {
    int a, b, c;
    FaceKey(int i, int j, int k) {
        std::array<int, 3> arr = {i, j, k};
        std::sort(arr.begin(), arr.end());
        a = arr[0]; b = arr[1]; c = arr[2];
    }
    bool operator<(const FaceKey& o) const {
        if (a != o.a) return a < o.a;
        if (b != o.b) return b < o.b;
        return c < o.c;
    }
};

struct RawTri {
    Vec3 a, b, c;
};

bool rayIntersectsTriangle(const Vec3& orig, const Vec3& dir,
                           const RawTri& tri, double& tOut) {
    const double eps = 1e-11;
    Vec3 e1 = tri.b - tri.a;
    Vec3 e2 = tri.c - tri.a;
    Vec3 h = dir.cross(e2);
    double det = e1.dot(h);
    if (std::abs(det) < eps) return false;
    double invDet = 1.0 / det;
    Vec3 s = orig - tri.a;
    double u = invDet * s.dot(h);
    if (u < 0.0 || u > 1.0) return false;
    Vec3 q = s.cross(e1);
    double v = invDet * dir.dot(q);
    if (v < 0.0 || u + v > 1.0) return false;
    double t = invDet * e2.dot(q);
    if (t > eps) {
        tOut = t;
        return true;
    }
    return false;
}

double pointToTriangleDistSq(const Vec3& p, const RawTri& tri) {
    Vec3 ab = tri.b - tri.a;
    Vec3 ac = tri.c - tri.a;
    Vec3 ap = p - tri.a;
    double d1 = ab.dot(ap);
    double d2 = ac.dot(ap);
    if (d1 <= 0.0 && d2 <= 0.0) return ap.lengthSq();

    Vec3 bp = p - tri.b;
    double d3 = ab.dot(bp);
    double d4 = ac.dot(bp);
    if (d3 >= 0.0 && d4 <= d3) return bp.lengthSq();

    double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        double v = d1 / (d1 - d3);
        return (p - (tri.a + ab * v)).lengthSq();
    }

    Vec3 cp = p - tri.c;
    double d5 = ab.dot(cp);
    double d6 = ac.dot(cp);
    if (d6 >= 0.0 && d5 <= d6) return cp.lengthSq();

    double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        double w = d2 / (d2 - d6);
        return (p - (tri.a + ac * w)).lengthSq();
    }

    double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) {
        double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return (p - (tri.b + (tri.c - tri.b) * w)).lengthSq();
    }

    double denom = 1.0 / (va + vb + vc);
    double v = vb * denom;
    double w = vc * denom;
    return (p - (tri.a + ab * v + ac * w)).lengthSq();
}

std::vector<RawTri> loadObjTriangles(const std::string& path) {
    std::ifstream in(path);
    std::vector<Vec3> verts;
    std::vector<RawTri> tris;
    if (!in) return tris;

    std::string line;
    while (std::getline(in, line)) {
        if (line.size() < 2) continue;
        std::istringstream iss(line);
        std::string tag;
        iss >> tag;
        if (tag == "v") {
            double x, y, z;
            if (iss >> x >> y >> z) verts.push_back({x, y, z});
        } else if (tag == "f") {
            std::vector<int> idx;
            std::string tok;
            while (iss >> tok) {
                size_t slash = tok.find('/');
                std::string numStr = (slash == std::string::npos) ? tok : tok.substr(0, slash);
                if (numStr.empty()) continue;
                int vIdx = std::stoi(numStr);
                if (vIdx < 0) vIdx = static_cast<int>(verts.size()) + vIdx;
                else vIdx -= 1;
                if (vIdx >= 0 && vIdx < static_cast<int>(verts.size())) {
                    idx.push_back(vIdx);
                }
            }
            for (size_t i = 1; i + 1 < idx.size(); ++i) {
                tris.push_back({verts[idx[0]], verts[idx[i]], verts[idx[i + 1]]});
            }
        }
    }
    return tris;
}

std::vector<RawTri> loadStlTriangles(const std::string& path) {
    std::vector<RawTri> tris;
    std::ifstream in(path, std::ios::binary);
    if (!in) return tris;

    in.seekg(0, std::ios::end);
    std::streamoff fileSize = in.tellg();
    in.seekg(0, std::ios::beg);

    if (fileSize >= 84) {
        char header[80];
        in.read(header, 80);
        uint32_t triCount = 0;
        in.read(reinterpret_cast<char*>(&triCount), 4);
        std::streamoff expectedBinarySize = 84 + static_cast<std::streamoff>(triCount) * 50;
        if (expectedBinarySize == fileSize && triCount > 0 && triCount < 10000000) {
            tris.reserve(triCount);
            for (uint32_t i = 0; i < triCount; ++i) {
                float buf[12];
                uint16_t attr;
                in.read(reinterpret_cast<char*>(buf), 48);
                in.read(reinterpret_cast<char*>(&attr), 2);
                tris.push_back({
                    {buf[3], buf[4], buf[5]},
                    {buf[6], buf[7], buf[8]},
                    {buf[9], buf[10], buf[11]}
                });
            }
            return tris;
        }
    }

    // Fallback: ASCII STL
    in.clear();
    in.seekg(0, std::ios::beg);
    std::string line;
    std::vector<Vec3> cur;
    while (std::getline(in, line)) {
        std::istringstream iss(line);
        std::string tok;
        iss >> tok;
        if (tok == "vertex") {
            double x, y, z;
            if (iss >> x >> y >> z) {
                cur.push_back({x, y, z});
                if (cur.size() == 3) {
                    tris.push_back({cur[0], cur[1], cur[2]});
                    cur.clear();
                }
            }
        }
    }
    return tris;
}

} // namespace

void TetMesh::computeBoundsAndSurface() {
    if (vertices.empty()) return;

    bboxMin = vertices[0];
    bboxMax = vertices[0];
    for (const auto& v : vertices) {
        bboxMin.x = std::min(bboxMin.x, v.x);
        bboxMin.y = std::min(bboxMin.y, v.y);
        bboxMin.z = std::min(bboxMin.z, v.z);
        bboxMax.x = std::max(bboxMax.x, v.x);
        bboxMax.y = std::max(bboxMax.y, v.y);
        bboxMax.z = std::max(bboxMax.z, v.z);
    }

    struct FaceInfo {
        int count = 0;
        std::array<int, 3> tri{};
        int oppositeVertex = -1;
    };

    std::map<FaceKey, FaceInfo> faceMap;
    static const int tetFaces[4][4] = {
        {0, 1, 2, 3},
        {0, 1, 3, 2},
        {0, 2, 3, 1},
        {1, 2, 3, 0}
    };

    for (const auto& t : tets) {
        for (int f = 0; f < 4; ++f) {
            int i0 = t.v[tetFaces[f][0]];
            int i1 = t.v[tetFaces[f][1]];
            int i2 = t.v[tetFaces[f][2]];
            int opp = t.v[tetFaces[f][3]];
            FaceKey key(i0, i1, i2);
            auto& info = faceMap[key];
            info.count++;
            info.tri = {i0, i1, i2};
            info.oppositeVertex = opp;
        }
    }

    surfaceTris.clear();
    std::set<int> surfVertSet;

    for (const auto& [key, info] : faceMap) {
        if (info.count != 1) continue;
        int i0 = info.tri[0];
        int i1 = info.tri[1];
        int i2 = info.tri[2];
        Vec3 a = vertices[i0];
        Vec3 b = vertices[i1];
        Vec3 c = vertices[i2];
        Vec3 opp = vertices[info.oppositeVertex];

        Vec3 cross = (b - a).cross(c - a);
        double area = 0.5 * cross.length();
        if (area < 1e-14) continue;
        Vec3 normal = cross / (2.0 * area);

        // Ensure outward normal (pointing away from opposite tet vertex)
        Vec3 centroid = (a + b + c) / 3.0;
        if (normal.dot(centroid - opp) < 0.0) {
            std::swap(i1, i2);
            normal = normal * -1.0;
        }

        Tri tri;
        tri.v = {i0, i1, i2};
        tri.normal = normal;
        tri.centroid = centroid;
        tri.area = area;
        surfaceTris.push_back(tri);

        surfVertSet.insert(i0);
        surfVertSet.insert(i1);
        surfVertSet.insert(i2);
    }

    surfaceVertexIndices.assign(surfVertSet.begin(), surfVertSet.end());
    if (fixedVertices.size() != vertices.size()) {
        fixedVertices.assign(vertices.size(), false);
    }
}

void TetMesh::applyBoundaryCondition(BoundaryCondition bc, ShapeType type) {
    fixedVertices.assign(vertices.size(), false);
    if (bc == BoundaryCondition::Free || vertices.empty()) return;

    Vec3 extent = bboxMax - bboxMin;
    double epsX = std::max(extent.x * 0.04, 1e-4);
    double epsY = std::max(extent.y * 0.04, 1e-4);
    double epsZ = std::max(extent.z * 0.04, 1e-4);

    for (size_t i = 0; i < vertices.size(); ++i) {
        const auto& v = vertices[i];
        if (bc == BoundaryCondition::Cantilever) {
            if (type == ShapeType::Bell) {
                // Clamp crown (top) of the bell
                if (v.z >= bboxMax.z - epsZ) fixedVertices[i] = true;
            } else {
                if (v.x <= bboxMin.x + epsX) fixedVertices[i] = true;
            }
        } else if (bc == BoundaryCondition::TwoEnds) {
            if (type == ShapeType::Bell) {
                if (v.z >= bboxMax.z - epsZ) fixedVertices[i] = true;
            } else {
                if (v.x <= bboxMin.x + epsX || v.x >= bboxMax.x - epsX) {
                    fixedVertices[i] = true;
                }
            }
        } else if (bc == BoundaryCondition::ClampedRim) {
            if (type == ShapeType::Bell) {
                if (v.z >= bboxMax.z - epsZ) fixedVertices[i] = true;
            } else {
                if (v.x <= bboxMin.x + epsX || v.x >= bboxMax.x - epsX ||
                    v.y <= bboxMin.y + epsY || v.y >= bboxMax.y - epsY) {
                    fixedVertices[i] = true;
                }
            }
        }
    }
}

int TetMesh::findNearestSurfaceVertex(const Vec3& worldPos) const {
    if (surfaceVertexIndices.empty()) return 0;
    int best = surfaceVertexIndices[0];
    double bestDistSq = std::numeric_limits<double>::max();
    for (int idx : surfaceVertexIndices) {
        double d2 = (vertices[idx] - worldPos).lengthSq();
        if (d2 < bestDistSq) {
            bestDistSq = d2;
            best = idx;
        }
    }
    return best;
}

int TetMesh::findSurfaceVertexByUV(double u, double v) const {
    u = std::clamp(u, 0.0, 1.0);
    v = std::clamp(v, 0.0, 1.0);
    Vec3 target{
        bboxMin.x + u * (bboxMax.x - bboxMin.x),
        bboxMin.y + v * (bboxMax.y - bboxMin.y),
        bboxMax.z
    };
    return findNearestSurfaceVertex(target);
}

TetMesh MeshGenerator::generate(const ShapeParams& params) {
    TetMesh mesh;
    switch (params.type) {
        case ShapeType::Bar:
            mesh = generateBar(params.length, params.width, params.thickness,
                               params.archDepth, params.resolution);
            break;
        case ShapeType::Plate:
            mesh = generatePlate(params.length, params.width, params.thickness,
                                 params.resolution);
            break;
        case ShapeType::Bell:
            mesh = generateBell(params.length, params.width, params.thickness,
                                params.archDepth, params.resolution);
            break;
        case ShapeType::Tube:
            mesh = generateTube(params.length, params.width, params.thickness,
                                params.resolution);
            break;
        case ShapeType::HollowBox:
            mesh = generateHollowBox(params.length, params.width,
                                     std::max(params.width * 0.45, params.thickness * 3.0),
                                     params.thickness, params.resolution);
            break;
        case ShapeType::CustomMesh:
            if (!params.customMeshPath.empty()) {
                int vox = (params.resolution == 0) ? 7 : (params.resolution == 1 ? 9 : 11);
                mesh = loadAndTetrahedralize(params.customMeshPath, params.length, vox);
            }
            if (mesh.tets.empty()) {
                mesh = generateBar(params.length, params.width, params.thickness, 0.0, 1);
            }
            break;
    }
    mesh.computeBoundsAndSurface();
    mesh.applyBoundaryCondition(params.boundary, params.type);
    return mesh;
}

TetMesh MeshGenerator::generateBar(double length, double width, double thickness,
                                   double archDepth, int resolution) {
    TetMesh mesh;
    length = std::max(length, 0.04);
    width = std::max(width, 0.01);
    thickness = std::max(thickness, 0.003);
    archDepth = std::clamp(archDepth, 0.0, 0.65);

    int nx = (resolution == 0) ? 14 : (resolution == 1 ? 20 : 28);
    int ny = (resolution == 0) ? 3 : (resolution == 1 ? 4 : 5);
    int nz = (resolution == 0) ? 2 : (resolution == 1 ? 2 : 3);

    auto vid = [&](int ix, int iy, int iz) {
        return (ix * (ny + 1) + iy) * (nz + 1) + iz;
    };

    mesh.vertices.resize((nx + 1) * (ny + 1) * (nz + 1));
    for (int ix = 0; ix <= nx; ++ix) {
        double ux = static_cast<double>(ix) / nx;
        double x = (ux - 0.5) * length;

        // Marimba arch undercut along bottom surface in center span
        double centerFactor = std::sin(kPi * ux);
        double undercut = archDepth * thickness * std::pow(std::max(0.0, centerFactor), 2.2);
        double zMin = -0.5 * thickness + undercut;
        double zMax = 0.5 * thickness;

        for (int iy = 0; iy <= ny; ++iy) {
            double uy = static_cast<double>(iy) / ny;
            double y = (uy - 0.5) * width;
            for (int iz = 0; iz <= nz; ++iz) {
                double uz = static_cast<double>(iz) / nz;
                double z = zMin + uz * (zMax - zMin);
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
    return mesh;
}

TetMesh MeshGenerator::generatePlate(double length, double width, double thickness,
                                     int resolution) {
    TetMesh mesh;
    length = std::max(length, 0.05);
    width = std::max(width, 0.05);
    thickness = std::max(thickness, 0.002);

    int nx = (resolution == 0) ? 8 : (resolution == 1 ? 11 : 14);
    int ny = (resolution == 0) ? 7 : (resolution == 1 ? 9 : 12);
    int nz = (resolution == 0) ? 1 : (resolution == 1 ? 2 : 2);

    auto vid = [&](int ix, int iy, int iz) {
        return (ix * (ny + 1) + iy) * (nz + 1) + iz;
    };

    mesh.vertices.resize((nx + 1) * (ny + 1) * (nz + 1));
    for (int ix = 0; ix <= nx; ++ix) {
        double x = (static_cast<double>(ix) / nx - 0.5) * length;
        for (int iy = 0; iy <= ny; ++iy) {
            double y = (static_cast<double>(iy) / ny - 0.5) * width;
            for (int iz = 0; iz <= nz; ++iz) {
                double z = (static_cast<double>(iz) / nz - 0.5) * thickness;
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
    return mesh;
}

TetMesh MeshGenerator::generateBell(double diameter, double height, double wallThickness,
                                    double flare, int resolution) {
    TetMesh mesh;
    double baseRadius = std::max(diameter * 0.5, 0.03);
    height = std::max(height, 0.04);
    wallThickness = std::clamp(wallThickness, 0.002, baseRadius * 0.4);
    flare = std::clamp(flare, 0.0, 0.8);

    int nTheta = (resolution == 0) ? 16 : (resolution == 1 ? 20 : 26);
    int nHeight = (resolution == 0) ? 6 : (resolution == 1 ? 8 : 10);
    int nThick = 1; // Single radial shell layer keeps DOF compact and responsive

    auto vid = [&](int it, int ih, int ir) {
        int tWrap = ((it % nTheta) + nTheta) % nTheta;
        return (tWrap * (nHeight + 1) + ih) * (nThick + 1) + ir;
    };

    mesh.vertices.resize(nTheta * (nHeight + 1) * (nThick + 1));

    for (int it = 0; it < nTheta; ++it) {
        double theta = kTwoPi * static_cast<double>(it) / nTheta;
        double ct = std::cos(theta);
        double st = std::sin(theta);

        for (int ih = 0; ih <= nHeight; ++ih) {
            double u = static_cast<double>(ih) / nHeight; // 0 = rim (bottom), 1 = crown (top)
            // Classic bell profile: flared sound bow at bottom, tapering toward crown
            double profile = (0.42 + 0.58 * std::pow(1.0 - u, 1.35))
                           + flare * 0.35 * std::pow(1.0 - u, 3.0);
            double rOuter = baseRadius * profile;
            double localWall = wallThickness * (1.0 + 0.45 * std::pow(1.0 - u, 2.5));
            double rInner = std::max(rOuter - localWall, rOuter * 0.35);
            double z = (u - 0.5) * height;

            for (int ir = 0; ir <= nThick; ++ir) {
                double r = (ir == 0) ? rInner : rOuter;
                mesh.vertices[vid(it, ih, ir)] = {r * ct, r * st, z};
            }
        }
    }

    for (int it = 0; it < nTheta; ++it) {
        for (int ih = 0; ih < nHeight; ++ih) {
            std::array<int, 8> c = {
                vid(it, ih, 0),     vid(it + 1, ih, 0),
                vid(it, ih + 1, 0), vid(it + 1, ih + 1, 0),
                vid(it, ih, 1),     vid(it + 1, ih, 1),
                vid(it, ih + 1, 1), vid(it + 1, ih + 1, 1)
            };
            addHexAs6Tets(mesh, c);
        }
    }

    // Close crown cap with center inner/outer vertices so bell has realistic top stiffness
    int capInner = static_cast<int>(mesh.vertices.size());
    mesh.vertices.push_back({0.0, 0.0, 0.5 * height - wallThickness});
    int capOuter = static_cast<int>(mesh.vertices.size());
    mesh.vertices.push_back({0.0, 0.0, 0.5 * height});

    for (int it = 0; it < nTheta; ++it) {
        int i0 = vid(it, nHeight, 0);
        int i1 = vid(it + 1, nHeight, 0);
        int o0 = vid(it, nHeight, 1);
        int o1 = vid(it + 1, nHeight, 1);
        // Split triangular prism into 3 tets
        addTetSafe(mesh, capInner, i0, i1, capOuter);
        addTetSafe(mesh, i0, i1, o0, capOuter);
        addTetSafe(mesh, i1, o0, o1, capOuter);
    }

    return mesh;
}

TetMesh MeshGenerator::generateTube(double length, double outerDiameter, double wallThickness,
                                    int resolution) {
    TetMesh mesh;
    length = std::max(length, 0.08);
    double rOuter = std::max(outerDiameter * 0.5, 0.01);
    wallThickness = std::clamp(wallThickness, 0.0015, rOuter * 0.6);
    double rInner = std::max(rOuter - wallThickness, rOuter * 0.2);

    int nTheta = (resolution == 0) ? 12 : (resolution == 1 ? 16 : 20);
    int nLen = (resolution == 0) ? 10 : (resolution == 1 ? 14 : 18);

    auto vid = [&](int it, int il, int ir) {
        int tWrap = ((it % nTheta) + nTheta) % nTheta;
        return (tWrap * (nLen + 1) + il) * 2 + ir;
    };

    mesh.vertices.resize(nTheta * (nLen + 1) * 2);
    for (int it = 0; it < nTheta; ++it) {
        double theta = kTwoPi * static_cast<double>(it) / nTheta;
        double ct = std::cos(theta);
        double st = std::sin(theta);
        for (int il = 0; il <= nLen; ++il) {
            double x = (static_cast<double>(il) / nLen - 0.5) * length;
            mesh.vertices[vid(it, il, 0)] = {x, rInner * ct, rInner * st};
            mesh.vertices[vid(it, il, 1)] = {x, rOuter * ct, rOuter * st};
        }
    }

    for (int it = 0; it < nTheta; ++it) {
        for (int il = 0; il < nLen; ++il) {
            std::array<int, 8> c = {
                vid(it, il, 0),     vid(it + 1, il, 0),
                vid(it, il + 1, 0), vid(it + 1, il + 1, 0),
                vid(it, il, 1),     vid(it + 1, il, 1),
                vid(it, il + 1, 1), vid(it + 1, il + 1, 1)
            };
            addHexAs6Tets(mesh, c);
        }
    }
    return mesh;
}

TetMesh MeshGenerator::generateHollowBox(double length, double width, double height,
                                         double wallThickness, int resolution) {
    TetMesh mesh;
    length = std::max(length, 0.08);
    width = std::max(width, 0.06);
    height = std::max(height, 0.04);
    (void)wallThickness;

    int nx = (resolution == 0) ? 6 : (resolution == 1 ? 7 : 9);
    int ny = (resolution == 0) ? 5 : (resolution == 1 ? 6 : 7);
    int nz = (resolution == 0) ? 4 : (resolution == 1 ? 5 : 6);

    // Keep outer shell cells, hollow out interior (leaving a sound hole on top face!)
    std::map<std::array<int, 3>, int> vMap;
    auto getVert = [&](int ix, int iy, int iz) -> int {
        std::array<int, 3> key = {ix, iy, iz};
        auto it = vMap.find(key);
        if (it != vMap.end()) return it->second;
        int id = static_cast<int>(mesh.vertices.size());
        double x = (static_cast<double>(ix) / nx - 0.5) * length;
        double y = (static_cast<double>(iy) / ny - 0.5) * width;
        double z = (static_cast<double>(iz) / nz - 0.5) * height;
        mesh.vertices.push_back({x, y, z});
        vMap[key] = id;
        return id;
    };

    for (int ix = 0; ix < nx; ++ix) {
        for (int iy = 0; iy < ny; ++iy) {
            for (int iz = 0; iz < nz; ++iz) {
                bool onShell = (ix == 0 || ix == nx - 1 ||
                                iy == 0 || iy == ny - 1 ||
                                iz == 0 || iz == nz - 1);
                if (!onShell) continue;
                // Carve central soundhole on top face (iz == nz - 1)
                if (iz == nz - 1 &&
                    ix == nx / 2 && iy == ny / 2) {
                    continue;
                }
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
    return mesh;
}

TetMesh MeshGenerator::loadAndTetrahedralize(const std::string& filePath,
                                             double targetMaxDim,
                                             int voxelGridMax) {
    TetMesh mesh;
    std::string lower = filePath;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);

    std::vector<RawTri> tris;
    if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".stl") {
        tris = loadStlTriangles(filePath);
    } else {
        tris = loadObjTriangles(filePath);
    }
    if (tris.empty()) return mesh;

    // Normalize bounding box to targetMaxDim centered at origin
    Vec3 bmin = tris[0].a;
    Vec3 bmax = tris[0].a;
    for (const auto& t : tris) {
        for (const auto& p : {t.a, t.b, t.c}) {
            bmin.x = std::min(bmin.x, p.x); bmax.x = std::max(bmax.x, p.x);
            bmin.y = std::min(bmin.y, p.y); bmax.y = std::max(bmax.y, p.y);
            bmin.z = std::min(bmin.z, p.z); bmax.z = std::max(bmax.z, p.z);
        }
    }
    Vec3 extent = bmax - bmin;
    double maxDim = std::max({extent.x, extent.y, extent.z, 1e-9});
    double scale = std::max(targetMaxDim, 0.05) / maxDim;
    Vec3 center = (bmin + bmax) * 0.5;

    for (auto& t : tris) {
        t.a = (t.a - center) * scale;
        t.b = (t.b - center) * scale;
        t.c = (t.c - center) * scale;
    }

    Vec3 scaledExt = extent * scale;
    double h = (maxDim * scale) / std::max(voxelGridMax, 4);
    int nx = std::max(2, static_cast<int>(std::ceil(scaledExt.x / h)));
    int ny = std::max(2, static_cast<int>(std::ceil(scaledExt.y / h)));
    int nz = std::max(2, static_cast<int>(std::ceil(scaledExt.z / h)));

    Vec3 origin = scaledExt * -0.5;
    double dx = scaledExt.x / nx;
    double dy = scaledExt.y / ny;
    double dz = scaledExt.z / nz;
    double shellThreshSq = 0.55 * (dx * dx + dy * dy + dz * dz);

    // Non-axis-aligned ray direction reduces edge-hit degeneracies
    Vec3 rayDir = Vec3{1.0, 0.314159, 0.271828}.normalized();

    std::map<std::array<int, 3>, int> vMap;
    auto getVert = [&](int ix, int iy, int iz) -> int {
        std::array<int, 3> key = {ix, iy, iz};
        auto it = vMap.find(key);
        if (it != vMap.end()) return it->second;
        int id = static_cast<int>(mesh.vertices.size());
        mesh.vertices.push_back({
            origin.x + ix * dx,
            origin.y + iy * dy,
            origin.z + iz * dz
        });
        vMap[key] = id;
        return id;
    };

    for (int ix = 0; ix < nx; ++ix) {
        for (int iy = 0; iy < ny; ++iy) {
            for (int iz = 0; iz < nz; ++iz) {
                Vec3 p{
                    origin.x + (ix + 0.5) * dx,
                    origin.y + (iy + 0.5) * dy,
                    origin.z + (iz + 0.5) * dz
                };

                bool occupied = false;
                // Surface proximity check (captures thin shells and open meshes)
                for (const auto& t : tris) {
                    if (pointToTriangleDistSq(p, t) <= shellThreshSq) {
                        occupied = true;
                        break;
                    }
                }
                // Interior ray-parity check (captures solid volumes)
                if (!occupied) {
                    int hits = 0;
                    for (const auto& t : tris) {
                        double tHit = 0.0;
                        if (rayIntersectsTriangle(p, rayDir, t, tHit)) {
                            hits++;
                        }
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
                addHexAs6Tets(mesh, c);
            }
        }
    }

    return mesh;
}

bool MeshGenerator::exportSurfaceOBJ(const TetMesh& mesh, const std::string& path) {
    std::ofstream out(path);
    if (!out) return false;
    out << "# FormantForge Surface Mesh\n";
    for (const auto& v : mesh.vertices) {
        out << "v " << v.x << " " << v.y << " " << v.z << "\n";
    }
    for (const auto& t : mesh.surfaceTris) {
        out << "f " << (t.v[0] + 1) << " " << (t.v[1] + 1) << " " << (t.v[2] + 1) << "\n";
    }
    return out.good();
}

} // namespace ff
