#include "voxel_mesher.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <iostream>
#include <iterator>
#include <random>
#include <set>
#include <stdexcept>
#include <string>

namespace {
using namespace meshing;
using Face = std::array<int, 5>; // World voxel x/y/z, direction, material.
using Faces = std::set<Face>;
using Point = std::array<int, 3>;
constexpr std::array<Point, 6> Directions{{{-1, 0, 0}, {1, 0, 0}, {0, -1, 0},
                                        {0, 1, 0}, {0, 0, -1}, {0, 0, 1}}};
int checks = 0;

void Check(bool condition, std::string const& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

Point Position(Float3 const& p) {
    Point result{};
    float values[]{p.x, p.y, p.z};
    for (int axis = 0; axis < 3; ++axis) {
        Check(std::isfinite(values[axis]) && values[axis] == std::round(values[axis]), "Non-integral vertex");
        Check(values[axis] >= 0 && values[axis] <= Chunk::Size, "Vertex outside chunk");
        result[axis] = static_cast<int>(values[axis]);
    }
    return result;
}

Faces ReferenceFaces(Map const& map, Chunk const& chunk) {
    Faces faces;
    auto size = map.VoxelCounts();
    // Deliberately enumerate each voxel and its six unit faces, independently
    // of the mask layout, rectangle growth, and vertex emission implementation.
    for (int x = 0; x < Chunk::Size; ++x) for (int y = 0; y < Chunk::Size; ++y)
    for (int z = 0; z < Chunk::Size; ++z) {
        int const material = chunk.GetVoxel(x, y, z);
        if (material == 0) continue;
        Point world{x + chunk.position.x * 32, y + chunk.position.y * 32, z + chunk.position.z * 32};
        for (int direction = 0; direction < 6; ++direction) {
            auto neighbor = world;
            auto localNeighbor = Point{x, y, z};
            for (int axis = 0; axis < 3; ++axis) {
                neighbor[axis] += Directions[direction][axis];
                localNeighbor[axis] += Directions[direction][axis];
            }
            bool const chunkBoundary = localNeighbor[0] < 0 || localNeighbor[0] >= 32
                || localNeighbor[1] < 0 || localNeighbor[1] >= 32
                || localNeighbor[2] < 0 || localNeighbor[2] >= 32;
            bool const outside = neighbor[0] < 0 || neighbor[0] >= size.x
                || neighbor[1] < 0 || neighbor[1] >= size.y
                || neighbor[2] < 0 || neighbor[2] >= size.z;
            bool const visible = (chunkBoundary && map.MeshBetweenChunks())
                || (outside ? map.MeshExterior() : map.GetVoxel(neighbor[0], neighbor[1], neighbor[2]) == 0);
            if (visible) faces.insert({world[0], world[1], world[2], direction, material});
        }
    }
    return faces;
}

Faces ExpandMesh(Chunk const& chunk, std::vector<VoxelVertex> const& vertices) {
    Faces faces;
    Check(vertices.size() % 6 == 0, "Mesh has incomplete rectangle");
    constexpr std::array<Float2, 3> expectedBary{{{0, 0}, {0, 1}, {1, 0}}};
    for (std::size_t base = 0; base < vertices.size(); base += 6) {
        std::array<Point, 6> points;
        int direction = -1;
        auto const& normal = vertices[base].normal;
        for (int d = 0; d < 6; ++d) {
            if (normal.x == Directions[d][0] && normal.y == Directions[d][1]
                && normal.z == Directions[d][2]) direction = d;
        }
        Check(direction >= 0, "Invalid face normal");
        int const axis = direction / 2, sign = direction % 2 ? 1 : -1;
        int const u = (axis + 1) % 3, v = (axis + 2) % 3;
        auto minimum = Point{32, 32, 32}, maximum = Point{0, 0, 0};
        for (int i = 0; i < 6; ++i) {
            auto const& vertex = vertices[base + i];
            points[i] = Position(vertex.position);
            Check(vertex.normal.x == normal.x && vertex.normal.y == normal.y && vertex.normal.z == normal.z,
                "Rectangle mixes normals");
            Check(vertex.material > 0 && vertex.material <= 255
                && vertex.material == vertices[base].material, "Rectangle mixes materials");
            Check(vertex.bary.x == expectedBary[i % 3].x && vertex.bary.y == expectedBary[i % 3].y,
                "Incorrect barycentric vertex data");
            for (int d = 0; d < 3; ++d) {
                minimum[d] = std::min(minimum[d], points[i][d]);
                maximum[d] = std::max(maximum[d], points[i][d]);
            }
        }
        Check(minimum[axis] == maximum[axis] && minimum[u] < maximum[u] && minimum[v] < maximum[v],
            "Degenerate or nonplanar rectangle");
        for (int triangle = 0; triangle < 2; ++triangle) {
            auto const& a = points[triangle * 3];
            auto const& b = points[triangle * 3 + 1];
            auto const& c = points[triangle * 3 + 2];
            Point ab{}, ac{};
            for (int d = 0; d < 3; ++d) { ab[d] = b[d] - a[d]; ac[d] = c[d] - a[d]; }
            Point cross{ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2],
                ab[0] * ac[1] - ab[1] * ac[0]};
            int const area = (maximum[u] - minimum[u]) * (maximum[v] - minimum[v]);
            Check(cross[axis] == sign * area && cross[u] == 0 && cross[v] == 0,
                "Triangle winding or area disagrees with normal");
        }
        std::set<Point> first{points[0], points[1], points[2]};
        std::set<Point> second{points[3], points[4], points[5]};
        std::vector<Point> shared;
        std::set_intersection(first.begin(), first.end(), second.begin(), second.end(), std::back_inserter(shared));
        Check(shared.size() == 2 && shared[0][u] != shared[1][u] && shared[0][v] != shared[1][v],
            "Triangles do not share a rectangle diagonal");
        for (int a = minimum[u]; a < maximum[u]; ++a) for (int b = minimum[v]; b < maximum[v]; ++b) {
            Point voxel = minimum;
            voxel[axis] -= sign > 0 ? 1 : 0;
            voxel[u] = a; voxel[v] = b;
            Check(voxel[axis] >= 0 && voxel[axis] < 32, "Face lies outside source chunk");
            voxel[0] += chunk.position.x * 32;
            voxel[1] += chunk.position.y * 32;
            voxel[2] += chunk.position.z * 32;
            Check(faces.insert({voxel[0], voxel[1], voxel[2], direction, vertices[base].material}).second,
                "Greedy rectangles overlap");
        }
    }
    return faces;
}

void Verify(Map const& map, std::string const& label) {
    std::vector<VoxelVertex> vertices;
    for (auto const& chunk : map.Chunks()) {
        if (!chunk) continue;
        bool const dirty = chunk->dirty;
        Mesher::Generate(map, *chunk, vertices);
        Check(chunk->dirty == dirty, "CPU generation changed dirty flag");
        auto reference = ReferenceFaces(map, *chunk);
        Check(ExpandMesh(*chunk, vertices) == reference, label + ": surface mismatch");
        auto snapshot = MeshSnapshot::Capture(map, *chunk);
        Mesher::Generate(snapshot, vertices);
        Check(ExpandMesh(snapshot.chunk, vertices) == reference, label + ": snapshot surface mismatch");
    }
}

void BasicGeometry() {
    Map map(32, 32, 32);
    map.SetVoxel(1, 1, 1, 0);
    Check(map.Chunks().size() == 1 && !map.GetChunk(0, 0, 0), "Chunk allocation is not lazy");
    map.SetVoxel(1, 2, 3, 7);
    auto chunk = map.GetChunk(0, 0, 0);
    Check(chunk && map.GetVoxel(1, 2, 3) == 7 && map.GetVoxel(2, 1, 3) == 0, "Voxel indexing mismatch");
    std::vector<VoxelVertex> vertices;
    Mesher::Generate(map, *chunk, vertices);
    Check(vertices.size() == 36, "Single voxel must have six rectangles");
    Verify(map, "single voxel");
    auto const capacity = vertices.capacity();
    map.SetVoxel(1, 2, 3, 0);
    Mesher::Generate(map, *chunk, vertices);
    Check(vertices.empty() && vertices.capacity() == capacity, "Empty generation must clear size and preserve capacity");
    Verify(map, "empty chunk");

    for (int x = 0; x < 32; ++x) for (int y = 0; y < 32; ++y) for (int z = 0; z < 32; ++z)
        map.SetVoxel(x, y, z, 1);
    Mesher::Generate(map, *chunk, vertices);
    Check(vertices.size() == 36, "Solid chunk must merge to six rectangles");
    Verify(map, "solid chunk");
    map.SetMeshExterior(false);
    Mesher::Generate(map, *chunk, vertices);
    Check(vertices.empty(), "Closed exterior must hide map shell");
    Verify(map, "closed exterior");
    map.SetMeshBetweenChunks(true);
    Mesher::Generate(map, *chunk, vertices);
    Check(vertices.size() == 36, "Forced chunk surfaces must override exterior setting");
    Verify(map, "forced chunk boundaries");

    Map materials(32, 32, 32);
    materials.SetVoxel(3, 3, 3, 1);
    materials.SetVoxel(4, 3, 3, 255);
    Verify(materials, "adjacent different materials");
    Mesher::Generate(materials, *materials.GetChunk(0, 0, 0), vertices);
    Check(vertices.size() == 60, "Different materials must not merge or expose internal faces");

    Map checkerboard(32, 32, 32);
    for (int x = 0; x < 32; ++x) for (int y = 0; y < 32; ++y) for (int z = 0; z < 32; ++z)
        if ((x + y + z) % 2 == 0) checkerboard.SetVoxel(x, y, z, 1);
    Verify(checkerboard, "full checkerboard");
    Mesher::Generate(checkerboard, *checkerboard.GetChunk(0, 0, 0), vertices);
    Check(vertices.size() == 16384u * 36u, "Checkerboard must retain every exposed face");
}

void BoundaryRegressions() {
    for (int direction = 0; direction < 6; ++direction) {
        Map map(96, 96, 96);
        int const axis = direction / 2, sign = direction % 2 ? 1 : -1;
        // The original implementation's broken second growth axis was Z for
        // X/Y faces and X for Z faces. Exercise those exact six regressions.
        int const tangent = axis == 2 ? 0 : 2;
        Point a{40, 40, 40};
        a[axis] = sign > 0 ? 63 : 32;
        auto b = a; ++b[tangent];
        auto blocker = b; blocker[axis] += sign;
        map.SetVoxel(a[0], a[1], a[2], 1);
        map.SetVoxel(b[0], b[1], b[2], 1);
        map.SetVoxel(blocker[0], blocker[1], blocker[2], 1);
        Verify(map, "six-direction nonuniform neighbor regression " + std::to_string(direction));
        std::vector<VoxelVertex> vertices;
        auto chunk = map.GetChunk(1, 1, 1);
        Mesher::Generate(map, *chunk, vertices);
        auto faces = ExpandMesh(*chunk, vertices);
        Check(faces.contains({a[0], a[1], a[2], direction, 1}), "Visible boundary unit face missing");
        Check(!faces.contains({b[0], b[1], b[2], direction, 1}), "Occluded boundary unit face emitted");
        map.SetMeshBetweenChunks(true);
        Verify(map, "forced six-direction boundary");
    }
    Map solidPair(64, 32, 32);
    for (int x = 0; x < 64; ++x) for (int y = 0; y < 32; ++y) for (int z = 0; z < 32; ++z)
        solidPair.SetVoxel(x, y, z, 2);
    Verify(solidPair, "adjacent solid chunks");
}

void HeightmapsAndDirty() {
    Map map(96, 96, 96);
    map.SetVoxel(40, 35, 40, 1);
    map.SetVoxel(40, 41, 40, 1);
    map.SetVoxel(40, 52, 40, 1);
    auto chunk = map.GetChunk(1, 1, 1);
    auto const column = 8 + 8 * 32;
    Check(chunk->minAltitude[column] == 3 && chunk->maxAltitude[column] == 20, "Initial column bounds incorrect");
    map.SetVoxel(40, 35, 40, 0);
    Check(chunk->minAltitude[column] == 9, "Deleting minimum must find next voxel");
    map.SetVoxel(40, 52, 40, 0);
    Check(chunk->maxAltitude[column] == 9, "Deleting maximum must find previous voxel");
    map.SetVoxel(40, 41, 40, 0);
    Check(chunk->minAltitude[column] == 32 && chunk->maxAltitude[column] == 0, "Empty column sentinel incorrect");
    map.SetVoxel(40, 32, 40, 3);
    map.SetVoxel(40, 63, 40, 3);
    map.SetVoxel(40, 63, 40, 0);
    Check(chunk->minAltitude[column] == 0 && chunk->maxAltitude[column] == 0, "Remaining y=0 voxel lost");
    map.SetVoxel(40, 32, 40, 0);
    Check(chunk->minAltitude[column] == 32, "Deleting final bottom voxel failed");

    for (auto const& offset : Directions) {
        int const cx = 1 + offset[0], cy = 1 + offset[1], cz = 1 + offset[2];
        map.SetVoxel(cx * 32 + 8, cy * 32 + 8, cz * 32 + 8, 1);
    }
    auto clearDirty = [&] { for (auto const& item : map.Chunks()) if (item) item->dirty = false; };
    clearDirty();
    map.SetVoxel(40, 40, 40, 2);
    Check(chunk->dirty, "Interior edit must dirty own chunk");
    for (auto const& offset : Directions)
        Check(!map.GetChunk(1 + offset[0], 1 + offset[1], 1 + offset[2])->dirty,
            "Interior edit dirtied unrelated chunk");
    clearDirty();
    map.SetVoxel(40, 40, 40, 2);
    Check(!chunk->dirty, "No-op material edit should not trigger rebuild");
    for (int direction = 0; direction < 6; ++direction) {
        clearDirty();
        Point p{40, 40, 40};
        p[direction / 2] = direction % 2 ? 63 : 32;
        map.SetVoxel(p[0], p[1], p[2], 5);
        auto const& offset = Directions[direction];
        Check(chunk->dirty && map.GetChunk(1 + offset[0], 1 + offset[1], 1 + offset[2])->dirty,
            "Boundary edit failed to dirty both chunks");
        clearDirty();
        map.SetVoxel(p[0], p[1], p[2], 0);
        Check(chunk->dirty && map.GetChunk(1 + offset[0], 1 + offset[1], 1 + offset[2])->dirty,
            "Boundary removal failed to dirty both chunks");
    }
    clearDirty();
    map.SetMeshExterior(false);
    for (auto const& item : map.Chunks()) if (item) Check(item->dirty, "Exterior policy change must invalidate meshes");
    clearDirty();
    map.SetMeshBetweenChunks(true);
    for (auto const& item : map.Chunks()) if (item) Check(item->dirty, "Chunk policy change must invalidate meshes");
    Verify(map, "dirty edits and bounds");
}

void RandomizedOracle() {
    std::mt19937 random(0xBADC0DEu);
    for (int seed = 0; seed < 4; ++seed) {
        Map map(64, 64, 64);
        // Dense region straddles all three chunk boundaries; other edits cover
        // sparse columns, exterior faces, and previously unallocated chunks.
        for (int x = 27; x < 38; ++x) for (int y = 27; y < 38; ++y) for (int z = 27; z < 38; ++z)
            map.SetVoxel(x, y, z, static_cast<std::uint8_t>(random() % 5));
        for (int i = 0; i < 1500; ++i) {
            int const x = random() % 64, y = random() % 64, z = random() % 64;
            map.SetVoxel(x, y, z, static_cast<std::uint8_t>(random() % 4));
        }
        Verify(map, "random multi-chunk " + std::to_string(seed));
        map.SetMeshExterior(false);
        Verify(map, "random closed exterior");
        map.SetMeshBetweenChunks(true);
        Verify(map, "random forced boundaries");
        for (int i = 0; i < 1000; ++i) {
            int const x = 27 + random() % 11, y = 27 + random() % 11, z = 27 + random() % 11;
            map.SetVoxel(x, y, z, static_cast<std::uint8_t>(random() % 4));
        }
        Verify(map, "random repeated editing");
        for (auto const& item : map.Chunks()) if (item) {
            for (int x = 0; x < 32; ++x) for (int z = 0; z < 32; ++z) {
                int minimum = 32, maximum = 0;
                for (int y = 0; y < 32; ++y) if (item->GetVoxel(x, y, z)) {
                    minimum = std::min(minimum, y); maximum = std::max(maximum, y);
                }
                Check(item->minAltitude[x + z * 32] == minimum && item->maxAltitude[x + z * 32] == maximum,
                    "Random edits corrupted exact column bounds");
            }
        }
    }
}

void HeightmapInitialization() {
    constexpr int width = 64, height = 96, depth = 32;
    std::vector<int> heights(width * depth);
    constexpr std::array<int, 10> levels{0, 1, 31, 32, 33, 63, 64, 65, 95, 96};
    for (int z = 0; z < depth; ++z) for (int x = 32; x < width; ++x)
        heights[x + z * width] = levels[(x / 4 + z / 4) % levels.size()];
    Map initialized(width, height, depth), reference(width, height, depth);
    initialized.InitializeHeightmap(heights, 255);
    for (int z = 0; z < depth; ++z) for (int x = 0; x < width; ++x)
        for (int y = 0; y < heights[x + z * width]; ++y) reference.SetVoxel(x, y, z, 255);
    for (int z = 0; z < depth; ++z) for (int x = 0; x < width; ++x)
        for (int y = 0; y < height; ++y)
            Check(initialized.GetVoxel(x, y, z) == reference.GetVoxel(x, y, z),
                "Bulk heightmap differs from voxel-by-voxel initialization");
    for (std::size_t i = 0; i < initialized.Chunks().size(); ++i) {
        auto const a = initialized.Chunks()[i].get(), b = reference.Chunks()[i].get();
        Check(bool(a) == bool(b), "Bulk heightmap allocated an empty chunk");
        if (a) Check(a->minAltitude == b->minAltitude && a->maxAltitude == b->maxAltitude,
            "Bulk heightmap column bounds differ from edited bounds");
    }
    Check(initialized.ResidentChunkIndices() == std::vector<std::size_t>{3, 4, 5},
        "Bulk heightmap resident chunk indices are incomplete or duplicated");
    Verify(initialized, "bulk heightmap surfaces");

    // An invalid height at the end must not leave earlier columns allocated.
    for (int invalidHeight : {-1, height + 1}) {
        Map invalid(width, height, depth);
        auto invalidHeights = heights;
        invalidHeights.back() = invalidHeight;
        bool rejected = false;
        try { invalid.InitializeHeightmap(invalidHeights); }
        catch (std::invalid_argument const&) { rejected = true; }
        Check(rejected && invalid.ResidentChunkIndices().empty(), "Invalid heightmap wrote partial terrain");
    }
    Map empty(width, height, depth);
    bool rejected = false;
    try { empty.InitializeHeightmap(std::span<int const>(heights).first(heights.size() - 1)); }
    catch (std::invalid_argument const&) { rejected = true; }
    Check(rejected && empty.ResidentChunkIndices().empty(), "Heightmap with wrong size was accepted");
    empty.InitializeHeightmap(heights, 0);
    Check(empty.ResidentChunkIndices().empty(), "Air heightmap allocated chunks");
    empty.InitializeHeightmap(std::vector<int>(heights.size()));
    Check(empty.ResidentChunkIndices().empty(), "Zero-height map allocated chunks");
    rejected = false;
    try { initialized.InitializeHeightmap(heights); }
    catch (std::logic_error const&) { rejected = true; }
    Check(rejected && initialized.GetVoxel(40, 0, 20) == reference.GetVoxel(40, 0, 20),
        "Bulk initialization overwrote an allocated map");

    auto const identity = initialized.Id();
    Map moved(std::move(initialized));
    Check(moved.Id() == identity && moved.ResidentChunkIndices() == std::vector<std::size_t>{3, 4, 5},
        "Map move construction lost resident chunk indices");
    Map assigned(32, 32, 32);
    assigned.SetVoxel(0, 0, 0, 1);
    assigned = std::move(moved);
    Check(assigned.Id() == identity && assigned.ResidentChunkIndices() == std::vector<std::size_t>{3, 4, 5},
        "Map move assignment lost or retained old resident chunk indices");
    assigned.SetVoxel(1, 2, 3, 7);
    assigned.SetVoxel(1, 3, 3, 7);
    assigned.SetVoxel(1, 2, 3, 0);
    Check(assigned.ResidentChunkIndices() == std::vector<std::size_t>{3, 4, 5, 0},
        "New voxel edits failed to append exactly one resident chunk");
    // Direct initialization must leave normal dynamic edits and snapshots valid.
    assigned.SetVoxel(32, 31, 15, 0);
    assigned.SetVoxel(31, 32, 15, 2);
    Verify(assigned, "bulk heightmap after moves and boundary edits");
}

void DimensionsAndLifetime() {
    for (int invalid : {-32, 0, 1, 31, 33, 4128}) {
        for (int axis = 0; axis < 3; ++axis) {
            Point dimensions{32, 32, 32}; dimensions[axis] = invalid;
            bool threw = false;
            try { Map map(dimensions[0], dimensions[1], dimensions[2]); }
            catch (std::invalid_argument const&) { threw = true; }
            Check(threw, "Invalid map dimensions accepted");
        }
    }
    Map rectangular(64, 96, 32);
    Check(rectangular.ChunkCounts() == Int3{2, 3, 1} && rectangular.Chunks().size() == 6,
        "Rectangular map must use compact chunk slots");
    for (int cx = 0; cx < 2; ++cx) for (int cy = 0; cy < 3; ++cy) {
        rectangular.SetVoxel(cx * 32 + 3, cy * 32 + 7, 11, static_cast<std::uint8_t>(cx * 3 + cy + 1));
    }
    for (int cx = 0; cx < 2; ++cx) for (int cy = 0; cy < 3; ++cy) {
        Check(rectangular.GetVoxel(cx * 32 + 3, cy * 32 + 7, 11) == cx * 3 + cy + 1
            && rectangular.GetChunk(cx, cy, 0)->position == Int3{cx, cy, 0},
            "Rectangular chunk indexing aliases another slot");
    }
    Verify(rectangular, "rectangular compact map");
    Map maximum(4096, 4096, 4096);
    Check(maximum.ChunkCounts() == Int3{128, 128, 128} && maximum.Chunks().size() == 2097152,
        "Maximum map dimensions rejected");
    maximum.SetVoxel(4095, 4095, 4095, 255);
    Check(maximum.GetVoxel(4095, 4095, 4095) == 255 && maximum.GetChunk(127, 127, 127),
        "Maximum map coordinate incorrect");
    maximum.SetVoxel(-1, 0, 0, 1);
    maximum.SetVoxel(4096, 0, 0, 1);
    Check(maximum.GetVoxel(-1, 0, 0) == 0 && maximum.GetVoxel(4096, 0, 0) == 0
        && !maximum.GetChunk(-1, 0, 0) && !maximum.GetChunk(128, 0, 0), "Out-of-bounds access incorrect");
    Verify(maximum, "maximum dimensions");

    Map terrain(4096, 512, 4096);
    Check(terrain.VoxelCounts() == Int3{4096, 512, 4096}
        && terrain.ChunkCounts() == Int3{128, 16, 128} && terrain.Chunks().size() == 262144,
        "Large terrain must retain its rectangular dimensions and compact slots");
    for (int x : {0, 4095}) for (int y : {0, 511}) for (int z : {0, 4095}) {
        auto const material = static_cast<std::uint8_t>(1 + (x != 0) + 2 * (y != 0) + 4 * (z != 0));
        terrain.SetVoxel(x, y, z, material);
    }
    for (int x : {0, 4095}) for (int y : {0, 511}) for (int z : {0, 4095}) {
        auto const material = static_cast<std::uint8_t>(1 + (x != 0) + 2 * (y != 0) + 4 * (z != 0));
        auto const chunk = terrain.GetChunk(x / 32, y / 32, z / 32);
        Check(terrain.GetVoxel(x, y, z) == material && chunk
            && chunk->position == Int3{x / 32, y / 32, z / 32},
            "Large terrain corner coordinates alias another chunk");
    }
    // Eight neighboring chunks meet here, well beyond the old 1024 limit.
    // Shared unit faces must disappear in both live-map and snapshot meshes.
    for (int x : {4031, 4032}) for (int y : {479, 480}) for (int z : {4031, 4032})
        terrain.SetVoxel(x, y, z, 9);
    for (Point outside : {Point{-1, 0, 0}, Point{4096, 0, 0}, Point{0, -1, 0},
        Point{0, 512, 0}, Point{0, 0, -1}, Point{0, 0, 4096}}) {
        terrain.SetVoxel(outside[0], outside[1], outside[2], 255);
        Check(terrain.GetVoxel(outside[0], outside[1], outside[2]) == 0,
            "Large rectangular terrain accepted an out-of-bounds voxel");
    }
    Check(std::count_if(terrain.Chunks().begin(), terrain.Chunks().end(),
        [](auto const& chunk) { return static_cast<bool>(chunk); }) == 16,
        "Large terrain allocated chunks outside its sparse edits");
    Verify(terrain, "large terrain corners and high-coordinate seams");
    for (int i = 0; i < 30; ++i) {
        Map map(64, 32, 32);
        map.SetVoxel(31, 7, 7, 1); map.SetVoxel(32, 7, 7, 2);
        Verify(map, "repeated map lifetime");
    }
}

} // namespace

int main() {
    try {
        BasicGeometry();
        BoundaryRegressions();
        HeightmapsAndDirty();
        RandomizedOracle();
        HeightmapInitialization();
        DimensionsAndLifetime();
        std::cout << "All meshing CPU tests passed (" << checks << " checks).\n";
        return 0;
    } catch (std::exception const& e) {
        std::cerr << "Meshing CPU test failure: " << e.what() << '\n';
        return 1;
    }
}
