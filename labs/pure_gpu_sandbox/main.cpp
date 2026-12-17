#include <xx_dx12.h>
#include <windowsx.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <format>
#include <vector>
#include "shaders.h"

namespace {
using namespace xx;
constexpr int width = 800;
struct Brush {
    int x = -100, y = -100, radius = 18;
    UINT buttons = 0;
    bool pause = false, reset = false, clear = false, single = false, quit = false;
} brush;

constexpr UINT sceneId = 100, formatId = 200, passesId = 300, gridId = 1000;
constexpr UINT stateId = 244, stateCompareId = 18, soaId = 245, sparseId = 246, indirectId = 247, adaptiveId = 248, reactionId = 249, lookupId = 250, classId = 251, thermalId = 252, onceId = 253, twiceId = 254, hybridId = 255, uniformId = 256, nibbleId = 257, sharedId = 258, reuseId = 261, maskId = 262, candidateId = 263, groupStateId = 264, localStateId = 265, localTempId = 266, exactTempId = 267, soaCompareId = 19;
constexpr UINT tableId = 243, tableCompareId = 17, paintId = 600;

// Entry bits 0..6 are density, bit 7 permits lateral flow, and the remaining
// bits select the palette. The ID itself is opaque to the simulation.
constexpr UINT materialId(UINT slot) { return slot * 73 % 255; }
constexpr auto makeMaterials() {
    std::array<UINT, 256> table{};
    table[0] = 128;
    table[255] = 127 | (240 << 8);
    for (UINT slot = 1; slot <= 254; ++slot) {
        UINT rank = 1 + (slot-1)/16;
        UINT palette = slot-1+16;
        bool liquid = rank <= 7;
        if (slot > 224) {
            rank = 15 + (slot-225)/2;
            liquid = (slot & 1) != 0;
            palette = 256 + slot-225;
        }
        table[materialId(slot)] = rank | (liquid ? 128 : 0) | (palette << 8);
    }
    return table;
}
constexpr auto materialTable = makeMaterials();
constexpr UINT densityId = 242, densityCompareId = 16, brushId = 400;
constexpr UINT oilId = 241, oilCompareId = 15;
constexpr UINT waterCompareId = 14, waterId = 240, compareId = 10, pauseId = 11, stepId = 12, resetId = 13;
constexpr UINT sizes[]{512,1024,2048,4096,6144,8192,10240,12288,14336,15360,16384};
std::vector<UINT> commands;

HMENU makeMenu(UINT size, UINT passes) {
    HMENU bar = CreateMenu();
    auto popup = [&](wchar_t const* label) {
        HMENU sub = CreatePopupMenu();
        AppendMenuW(bar, MF_POPUP, UINT_PTR(sub), label);
        return sub;
    };
    auto scene = popup(L"&Scene");
    AppendMenuW(scene, MF_STRING, sceneId+14, L"Lava, steam and burning wood");
    AppendMenuW(scene, MF_STRING, sceneId+12, L"Mostly settled sand + active strip");
    AppendMenuW(scene, MF_STRING, sceneId+10, L"256 ID palette");
    AppendMenuW(scene, MF_STRING, sceneId+11, L"256 ID loop");
    AppendMenuW(scene, MF_STRING, sceneId+8, L"14 density layers");
    AppendMenuW(scene, MF_STRING, sceneId+9, L"14-material loop");
    AppendMenuW(scene, MF_STRING, sceneId+6, L"Oil separation basin");
    AppendMenuW(scene, MF_STRING, sceneId+7, L"Sand + water + oil loop");
    AppendMenuW(scene, MF_STRING, sceneId+4, L"Sand + water basin");
    AppendMenuW(scene, MF_STRING, sceneId+5, L"25% sand + 25% water loop");
    AppendMenuW(scene, MF_STRING, sceneId+1, L"Sand ramps");
    AppendMenuW(scene, MF_STRING, sceneId+2, L"50% density loop");
    AppendMenuW(scene, MF_STRING, sceneId+3, L"Empty sandbox\tC");
    AppendMenuW(scene, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(scene, MF_STRING, resetId, L"Restart\tR");
    AppendMenuW(scene, MF_STRING, pauseId, L"Pause\tSpace");
    AppendMenuW(scene, MF_STRING, stepId, L"Single step\tN");
    auto format = popup(L"&Storage");
    AppendMenuW(format, MF_STRING, stateId, L"AoS 16-bit ID + state");
    AppendMenuW(format, MF_STRING, soaId, L"SoA separate ID and state");
    AppendMenuW(format, MF_STRING, sharedId, L"24-bit dense groupshared x2");
    AppendMenuW(format, MF_STRING, sharedId+1, L"24-bit dense groupshared x4");
    AppendMenuW(format, MF_STRING, sharedId+2, L"24-bit dense groupshared x8");
    AppendMenuW(format, MF_STRING, nibbleId, L"Auto tiles: 8-bit ID + 4-bit state + 4-bit temperature");
    AppendMenuW(format, MF_STRING, groupStateId, L"24-bit auto tiles + uniform skip + group State skip");
    AppendMenuW(format, MF_STRING, localTempId, L"Local State + equal temperature skip");
    AppendMenuW(format, MF_STRING, exactTempId, L"Local State + conduction threshold + selective writes");
    AppendMenuW(format, MF_STRING, localStateId, L"24-bit auto tiles + uniform skip + local State skip");
    AppendMenuW(format, MF_STRING, candidateId, L"24-bit auto tiles + uniform skip + filtered reaction masks");
    AppendMenuW(format, MF_STRING, maskId, L"24-bit auto tiles + uniform skip + reaction masks");
    AppendMenuW(format, MF_STRING, reuseId, L"24-bit auto tiles + uniform skip + single material lookup");
    AppendMenuW(format, MF_STRING, uniformId, L"Auto tiles + uniform temperature skip");
    AppendMenuW(format, MF_STRING, hybridId, L"Automatic motion / heat / fused tiles");
    AppendMenuW(format, MF_STRING, onceId, L"Split heat: 1 pass/frame");
    AppendMenuW(format, MF_STRING, twiceId, L"Split heat: 2 passes/frame");
    AppendMenuW(format, MF_STRING, thermalId, L"SoA 32 classes + temperature");
    AppendMenuW(format, MF_STRING, classId, L"SoA adaptive + 32 reaction classes");
    AppendMenuW(format, MF_STRING, lookupId, L"SoA adaptive + reaction table");
    AppendMenuW(format, MF_STRING, reactionId, L"SoA adaptive + reactions");
    AppendMenuW(format, MF_STRING, adaptiveId, L"SoA adaptive (GPU)");
    AppendMenuW(format, MF_STRING, indirectId, L"SoA active tiles (ExecuteIndirect)");
    AppendMenuW(format, MF_STRING, sparseId, L"SoA skip idle state accesses");
    AppendMenuW(format, MF_STRING, tableId, L"8-bit ID + property table");
    AppendMenuW(format, MF_STRING, densityId, L"4+4 generic density");
    AppendMenuW(format, MF_STRING, oilId, L"8-bit sand + water + oil (Ctrl + left for oil)");
    AppendMenuW(format, MF_STRING, waterId, L"8-bit sand + water (Shift + left to pour)");
    AppendMenuW(format, MF_STRING, formatId+8, L"8-bit packed");
    AppendMenuW(format, MF_STRING, formatId+32, L"32-bit reference");
    auto grid = popup(L"&Grid");
    auto addSize = [&](UINT n) {
        AppendMenuW(grid, MF_STRING, gridId+n, std::format(L"{} x {}", n, n).c_str());
    };
    addSize(width);
    for (UINT n : sizes) addSize(n);
    if (size && GetMenuState(grid, gridId+size, MF_BYCOMMAND) == UINT(-1)) addSize(size);
    auto steps = popup(L"&Passes");
    for (UINT n : {1,2,4,8,16,32})
        AppendMenuW(steps, MF_STRING, passesId+n, std::to_wstring(n).c_str());
    if (passes & (passes-1))
        AppendMenuW(steps, MF_STRING, passesId+passes, std::to_wstring(passes).c_str());
    auto tests = popup(L"&Compare");
    AppendMenuW(tests, MF_STRING, stateCompareId, L"8-bit ID vs 16-bit ID + state");
    AppendMenuW(tests, MF_STRING, tableCompareId, L"4+4 vs 8-bit ID lookup");
    AppendMenuW(tests, MF_STRING, soaCompareId, L"AoS vs SoA ID + state");
    AppendMenuW(tests, MF_STRING, densityCompareId, L"Sand + water + oil vs 4+4");
    AppendMenuW(tests, MF_STRING, oilCompareId, L"8-bit water vs oil rules");
    AppendMenuW(tests, MF_STRING, waterCompareId, L"8-bit sand vs water rules");
    AppendMenuW(tests, MF_STRING, compareId, L"32 vs 8-bit sand");
    auto results = popup(L"&Results");
    AppendMenuW(results, MF_GRAYED, 0, L"Run Compare to measure the selected grid");
    auto ranks = popup(L"&Brush");
    for (UINT rank = 1; rank <= 14; ++rank) {
        auto label = std::format(L"{}   {}{}", rank, rank < 8 ? L"Liquid" : L"Granular",
            rank == 2 ? L" (oil)" : rank == 5 ? L" (water)" : rank == 10 ? L" (sand)" : L"");
        AppendMenuW(ranks, MF_STRING, brushId+rank, label.c_str());
    }
    auto ids = popup(L"Material &ID");
    for (UINT first = 0; first < 256; first += 16) {
        auto group = CreatePopupMenu();
        AppendMenuW(ids, MF_POPUP, UINT_PTR(group), std::format(L"{} - {}", first, first+15).c_str());
        for (UINT id = first; id < first+16; ++id) {
            UINT attr = materialTable[id];
            auto kind = id == 0 ? L"Air" : id == 255 ? L"Wall" :
                attr & 128 ? L"Liquid" : L"Granular";
            auto label = std::format(L"{}   {}   density {}", id, kind, attr & 127);
            AppendMenuW(group, MF_STRING, paintId+id, label.c_str());
        }
    }
    auto chemistry = popup(L"Reactions");
    constexpr wchar_t const* names[]{L"Lava", L"Wood", L"Fire", L"Steam", L"Rock", L"Water", L"Oil", L"Sand"};
    for (UINT i = 0; i < std::size(names); ++i)
        AppendMenuW(chemistry, MF_STRING, 900+i, names[i]);
    AppendMenuW(chemistry, MF_STRING, 910, L"Heat brush (240)");
    AppendMenuW(chemistry, MF_STRING, 911, L"Cold brush (0)");
    return bar;
}

void pump() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

LRESULT CALLBACK WindowProc(HWND window, UINT msg, WPARAM key, LPARAM data) {
    switch (msg) {
    case WM_COMMAND:
        if (!data && !HIWORD(key)) commands.push_back(LOWORD(key));
        return 0;
    case WM_CLOSE: brush.quit = true; return 0;
    case WM_KEYDOWN:
        if (data & (1 << 30)) return 0;
        if (key == VK_ESCAPE) brush.quit = true;
        if (key == VK_SPACE) brush.pause = !brush.pause;
        if (key == 'R') brush.reset = true;
        if (key == 'C') brush.clear = true;
        if (key == 'N') brush.single = true;
        return 0;
    case WM_MOUSEWHEEL:
        brush.radius = std::clamp(brush.radius + GET_WHEEL_DELTA_WPARAM(key)/30, 2, 100);
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
        brush.x = GET_X_LPARAM(data);
        brush.y = GET_Y_LPARAM(data);
        brush.buttons = UINT(key) & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON);
        if (brush.buttons & MK_LBUTTON) brush.buttons |= UINT(key) & (MK_SHIFT | MK_CONTROL);
        if (brush.buttons) SetCapture(window);
        else if (GetCapture() == window) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED: brush.buttons = 0; return 0;
    }
    return DefWindowProcW(window, msg, key, data);
}

enum class Fluid { None, Water, Oil, Density, Table };
enum class Layout { Interleaved, Separate, SkipIdle, Indirect, Adaptive };

enum class Chemistry { None, Inert, Enabled, Lookup, Classes, Thermal, SplitHeat, Hybrid, Uniform, Nibbles, Reuse, Mask, Candidates, GroupState, LocalState, LocalTemp, ExactTemp };

// Reserve singleton classes for the five source IDs in the current rules.
// All other IDs share density classes, with the highest ranks in class 26.
constexpr UINT reactionClass(UINT id) {
    switch (id) {
    case 229: return 27;
    case 248: return 28;
    case 40: return 29;
    case 249: return 30;
    case 250: return 31;
    case 251: case 252: return 26;
    default: return std::min(26u, materialTable[id] & 127u);
    }
}

struct ReactionTable {
    std::vector<UINT> entries = std::vector<UINT>(256*256);

    void add(uint8_t a, uint8_t b, uint8_t productA, uint8_t productB) {
        entries[a*256+b] = (a ^ productA) | ((b ^ productB) << 8);
        if (a != b) entries[b*256+a] = (b ^ productB) | ((a ^ productA) << 8);
    }
};

ReactionTable defaultReactions() {
    ReactionTable rules;
    rules.add(229, 248, 251, 252); // Water and lava produce steam and rock.
    rules.add(40, 250, 250, 250);  // Oil ignites.
    rules.add(249, 250, 250, 250); // Wood ignites.
    return rules;
}

// Low bytes hold absolute products. The upper bytes select which
// endpoints to replace, so a shared class can preserve any original ID.
using ReactionMasks = std::array<UINT,32>;
using ClassRules = std::array<UINT, 32*32>;
ClassRules classRules(ReactionTable const& rules) {
    ClassRules result{};
    std::array<bool, 32*32> assigned{};
    for (UINT a = 0; a < 256; ++a) {
        for (UINT b = 0; b < 256; ++b) {
            UINT delta = rules.entries[a*256+b];
            UINT mask = ((delta & 255) ? 255u : 0u) | ((delta >> 8) ? 65280u : 0u);
            UINT rule = (mask << 16) | (((a | (b << 8)) ^ delta) & mask);
            UINT key = reactionClass(a)*32 + reactionClass(b);
            if (assigned[key] && result[key] != rule)
                throw std::runtime_error("Incompatible reactions in shared class");
            assigned[key] = true;
            result[key] = rule;
        }
    }
    return result;
}

constexpr auto reactiveMaterials() {
    auto table = materialTable;
    table[248] = 128 | 9;
    for (UINT id : {249,250,251,252}) table[id] = 127;
    return table;
}

// The low two bytes store motion and the XOR correction for a conversion.
// Bits 16..26 hold the palette and bits 27..31 hold the reaction class.
auto singleLookupTable(ReactionTable const& rules) {
    auto table = reactiveMaterials();
    std::array<UINT,256> corrections{};
    std::array<bool,256> assigned{};
    auto product = [&](UINT from, UINT to) {
        if (from == to) return;
        UINT correction = (table[from]^table[to]) & 255;
        if (assigned[from] && corrections[from] != correction)
            throw std::runtime_error("Single lookup requires one product motion byte per source ID");
        corrections[from] = correction;
        assigned[from] = true;
    };
    // Include phase changes and ignition as well as contact rules.
    product(229,251); product(251,229);
    product(248,252); product(252,248);
    product(40,250); product(249,250);
    for (UINT key=0; key<rules.entries.size(); ++key) {
        UINT delta = rules.entries[key];
        if (!delta) continue;
        UINT a = key >> 8, b = key & 255;
        product(a,a^(delta&255));
        product(b,b^(delta>>8));
    }
    for (UINT id=0; id<256; ++id) {
        UINT palette = table[id] >> 8;
        if (palette > 2047) throw std::runtime_error("Single lookup palette overflow");
        table[id] = (table[id]&255) | (corrections[id]<<8) | (palette<<16) | (reactionClass(id)<<27);
    }
    return table;
}

struct World {
    DX12Compute edit, step, fullStep, selectSchedule;
    DX12Pipeline render;
    DX12Buffer temperature, cells, stateCells, materials, activeList, indirectArgs, changed, fullArgs;
    DX12Compute activeBuild, heatBuild, heatStep;
    DX12Buffer heatList, heatArgs, bothArgs;
    DX12Compute bothStep, batches[3];
    DX12Buffer scratch;
    bool compiled[3]{};
    UINT batchSize = 1;
    std::string densePrefix, combinedPrefix;
    bool dense() const { return chemistry == Chemistry::Thermal && layout == Layout::SkipIdle; }
    bool nibbles() const { return chemistry == Chemistry::Nibbles; }
    bool reuse() const { return chemistry == Chemistry::Reuse; }
    bool filtered() const { return chemistry == Chemistry::Candidates; }
    bool masked() const { return chemistry == Chemistry::Mask || filtered(); }
    bool localTemp() const { return chemistry == Chemistry::LocalTemp || chemistry == Chemistry::ExactTemp; }
    bool lazyState() const { return chemistry == Chemistry::GroupState || chemistry == Chemistry::LocalState || localTemp(); }
    bool uniformSkip() const { return chemistry == Chemistry::Uniform || reuse() || masked() || lazyState(); }
    bool countState{};
    bool hybrid() const { return chemistry == Chemistry::Hybrid || uniformSkip() || nibbles(); }
    UINT heatPhase{}, heatPasses = 1;
    bool verifyAllTiles{};
    bool separateHeat() const { return chemistry == Chemistry::SplitHeat; }
    UINT cols{}, rows{}, bandPercent = 100;
    UINT forceWake{}, heatBrush{};
    bool thermal() const { return chemistry == Chemistry::Thermal || separateHeat() || hybrid(); }
    bool tiled() const { return layout == Layout::Indirect || layout == Layout::Adaptive; }
    UINT n = 0, phase = 0;

    UINT brushRank = 10, brushMaterial = materialId(153);
    const UINT bits, lanes;

    const Fluid fluid;

    const Layout layout;
    const Chemistry chemistry;
    bool split() const { return layout != Layout::Interleaved; }

    explicit World(UINT bits, Fluid fluid = Fluid::None, Layout layout = Layout::Interleaved, Chemistry chemistry = Chemistry::None, bool count = false)
        : bits(bits), lanes(layout == Layout::Interleaved ? 32/bits : 4), fluid(fluid), layout(layout), chemistry(chemistry) {
        countState = count;
        std::string prefix;
        if (bits < 32) {
            UINT packedBits = 32/lanes;
            prefix = std::format("#define PACKED 1\n#define LANES {}\n#define CELL_BITS {}\n#define CELL_MASK {}u\n",
                lanes, packedBits, (1u << packedBits)-1);
        }
        if (split()) prefix += "#define SOA 1\n";
        else if (bits == 16) prefix += "#define CELL_STATE 1\n";
        if (layout == Layout::SkipIdle || tiled()) prefix += "#define SKIP_IDLE 1\n";
        if (fluid == Fluid::Table) {
            prefix += "#define MATERIAL_IDS 1\n";
            // Append the matrix to t0 to keep t1 available for active tile indices.
            bool grouped = chemistry == Chemistry::Classes || thermal();
            if (nibbles()) prefix += "#define NIBBLES 1\n";
            if (thermal()) prefix += "#define THERMAL 1\n";
            bool lookup = grouped || chemistry == Chemistry::Lookup;
            materials.Init(sizeof(materialTable) + (masked() ? sizeof(ReactionMasks) : 0) + (grouped ? sizeof(ClassRules) : lookup ? 256*256*sizeof(UINT) : 0));
            auto table = materialTable;
            if (chemistry != Chemistry::None) {
                prefix += "#define CHEM_TABLE 1\n";
                if (lookup || chemistry == Chemistry::Enabled) prefix += "#define REACTIONS 1\n";
                table = reactiveMaterials();
            }
            if (grouped) {
                prefix += "#define CLASS_RULES 1\n";
                for (UINT id = 0; id < 256; ++id) table[id] |= reactionClass(id) << 24;
            }
            if (filtered()) prefix += "#define MASK_CANDIDATES 1\n";
            if (masked()) prefix += "#define MASK_RULES 1\n";
            else if (reuse()) prefix += "#define REUSE_PROPERTIES 1\n";
            else materials.Upload(table.data(), sizeof(table));
            if (lookup) {
                prefix += "#define RULE_TABLE 1\n";
                uploadReactions(defaultReactions());
            }
        }
        if (fluid == Fluid::Table || fluid == Fluid::Density) prefix += "#define DENSITY 1\n";
        if (fluid == Fluid::Oil) prefix += "#define OIL 1\n";
        if (fluid != Fluid::None) prefix += "#define WATER 1\n";
        if (lazyState()) prefix += "#define LAZY_STATE 1\n";
        if (chemistry == Chemistry::GroupState) prefix += "#define GROUP_STATE 1\n";
        if (countState) prefix += "#define COUNT_STATE 1\n";
        if (localTemp()) prefix += "#define LOCAL_TEMP 1\n";
        if (chemistry == Chemistry::ExactTemp) prefix += "#define EXACT_TEMP 1\n";
        if (dense() || masked() || chemistry == Chemistry::Uniform || localTemp()) densePrefix = prefix;
        if (hybrid()) {
            fullStep.Init(prefix + shader::packedStep);
            std::string flags = uniformSkip() ? "#define UNIFORM_HEAT 1\n" : "";
            activeBuild.Init(flags + shader::classify);
            prefix += flags;
            selectSchedule.Init(std::string("#define BY_TYPE 1\n") + shader::selectSchedule);
            prefix += "#define INDIRECT 1\n#define SPLIT_HEAT 1\n#define BY_TYPE 1\n";
            heatStep.Init(prefix + "#define HEAT_ONLY 1\n#define LIST_SEGMENT 1\n" + shader::packedStep);
            combinedPrefix = prefix + "#define COMBINED 1\n#define LIST_SEGMENT 2\n";
            bothStep.Init(combinedPrefix + shader::packedStep);
            prefix += "#define LIST_SEGMENT 0\n";
        }
        if (separateHeat()) prefix += "#define SPLIT_HEAT 1\n";
        if (tiled() && !hybrid()) {
            if (layout == Layout::Adaptive) {
                fullStep.Init(prefix + shader::packedStep);
                selectSchedule.Init(shader::selectSchedule);
                activeBuild.Init(std::string("#define ADAPTIVE 1\n") + shader::buildActive);
            } else activeBuild.Init(shader::buildActive);
            prefix += "#define INDIRECT 1\n";
        }
        if (separateHeat()) {
            heatBuild.Init(std::string("#define HEAT_LIST 1\n") + shader::buildActive);
            heatStep.Init(prefix + "#define HEAT_ONLY 1\n" + shader::packedStep);
        }
        edit.Init(prefix + shader::edit);
        step.Init(prefix + (bits < 32 ? shader::packedStep : shader::step));
        render.Init(shader::vertex, prefix + shader::pixel);
        if (materials) render.SetBuffer(1, materials);
        DX12SetBlend({1, 0, 0x8006});
    }

    void uploadReactions(ReactionTable const& rules) {
        if (chemistry == Chemistry::Classes || thermal()) {
            auto matrix = classRules(rules);
            if (masked()) {
                ReactionMasks masks{};
                UINT participants = 0;
                for (UINT i=0; i<matrix.size(); ++i) {
                    if (!matrix[i]) continue;
                    masks[i/32] |= 1u << (i%32);
                    participants |= (1u << (i/32)) | (1u << (i%32));
                }
                auto table = reactiveMaterials();
                for (UINT id=0; id<256; ++id) {
                    UINT cls = reactionClass(id);
                    table[id] |= cls << 24;
                    if (participants & (1u << cls)) table[id] |= 0x80000000u;
                }
                materials.Upload(table.data(),sizeof(table));
                materials.Upload(masks.data(),sizeof(masks),sizeof(materialTable)+sizeof(matrix));
            }
            if (reuse()) {
                auto table = singleLookupTable(rules);
                materials.Upload(table.data(),sizeof(table));
            }
            materials.Upload(matrix.data(), sizeof(matrix), sizeof(materialTable));
        } else {
            materials.Upload(rules.entries.data(), UINT(rules.entries.size()*sizeof(UINT)), sizeof(materialTable));
        }
        forceWake = 4;
    }

    void release() {
        render.SetBuffer(0, {});
        cells = {};
        if (split()) render.SetBuffer(2, {});
        if (thermal()) render.SetBuffer(3, {});
        temperature = {};
        scratch = {};
        stateCells = {};
        heatList = {}; heatArgs = {}; bothArgs = {};
        activeList = {}; indirectArgs = {}; changed = {}; fullArgs = {};
        n = 0;
    }

    void resize(UINT size) {
        if (size == n) return;
        release();
        n = size;
        if (thermal() && !nibbles()) {
            temperature.Init(n*n, true);
            render.SetBuffer(3, temperature);
        }
        cells.Init(n*n*(split() ? 1 : bits/8), true);
        if (split()) stateCells.Init(n*n, true);
        if (tiled()) {
            cols = (n/4+31)/32;
            rows = (n+63)/64;
            activeList.Init(cols*rows*(hybrid() ? 12 : 4), true);
            changed.Init(cols*rows*(uniformSkip() ? 24 : (separateHeat() || hybrid()) ? 16 : 8) + (countState ? 8 : 0), true);
            if (hybrid()) {
                heatArgs.Init(12,true);
                bothArgs.Init(12,true);
            }
            if (separateHeat()) {
                heatList.Init(cols*rows*4, true);
                heatArgs.Init(12, true);
            }
            indirectArgs.Init(uniformSkip() ? 16 : 12, true);
            if (layout == Layout::Adaptive) fullArgs.Init(16, true);
        }
        render.SetBuffer(0, cells);
        if (split()) render.SetBuffer(2, stateCells);
    }

    void paint(UINT mode, UINT seed = 0, Brush const& tool = brush) {
        if (mode) {
            phase = heatPhase = 0;
            if (heatList || hybrid()) {
                std::vector<UINT> zero(cols*rows*(uniformSkip() ? 6 : 4) + (countState ? 2 : 0));
                changed.Upload(zero.data(), UINT(zero.size()*sizeof(UINT)));
            }
            forceWake = 4;
            if (fullArgs) {
                UINT reset[4]{};
                fullArgs.Upload(reset, sizeof(reset));
            }
        }
        int r = std::max(1, int(n)*tool.radius/width);
        UINT material = tool.buttons & MK_RBUTTON ? 0 : tool.buttons & MK_MBUTTON ? 1 :
            fluid == Fluid::Oil && (tool.buttons & MK_CONTROL) ? 254 :
            fluid != Fluid::None && (tool.buttons & MK_SHIFT) ? 255 : 2;
        if (fluid == Fluid::Density)
            material = tool.buttons & MK_RBUTTON ? 0 : tool.buttons & MK_MBUTTON ? 15 :
                tool.buttons & MK_CONTROL ? 2 : tool.buttons & MK_SHIFT ? 5 : brushRank;
        if (fluid == Fluid::Table)
            material = tool.buttons & MK_RBUTTON ? 0 : tool.buttons & MK_MBUTTON ? 255 :
                tool.buttons & MK_CONTROL ? materialId(25) : tool.buttons & MK_SHIFT ? materialId(73) : brushMaterial;
        if (mode == 13 || mode == 15 || mode == 16 || mode == 18) material = (n/4*bandPercent+50)/100;
        struct Params { UINT size, mode, radius, material; int x, y; UINT seed, wakePhase, heatBrush, heatPhase; };
        Params p{n, mode, UINT(r), material, tool.x*int(n)/width, tool.y*int(n)/width, seed, phase, tool.buttons == MK_LBUTTON ? heatBrush : 0, hybrid() ? phase : heatPhase};
        UINT groups = ((mode ? n : 2*r+1) + 15)/16;
        if (nibbles()) edit.Dispatch(std::min(groups, (n/4+15)/16), groups, {}, {cells, stateCells, changed}, &p, sizeof(p));
        else if (thermal() && tiled()) edit.Dispatch(std::min(groups, (n/4+15)/16), groups, {}, {cells, stateCells, temperature, changed}, &p, sizeof(p));
        else if (thermal()) edit.Dispatch(std::min(groups, (n/4+15)/16), groups, {}, {cells, stateCells, temperature}, &p, sizeof(p));
        else if (tiled()) edit.Dispatch(std::min(groups, (n/4+15)/16), groups, {}, {cells, stateCells, changed}, &p, sizeof(p));
        else if (split()) edit.Dispatch(std::min(groups, (n/4+15)/16), groups, {}, {cells, stateCells}, &p, sizeof(p));
        else edit.Dispatch(std::min(groups, (n/lanes+15)/16), groups, {}, {cells}, &p, sizeof(p));
    }

    void conductHeat() {
        UINT args[]{0,2,1};
        heatArgs.Upload(args, sizeof(args));
        UINT build[]{cols, rows, heatPhase, verifyAllTiles || heatPhase < 4};
        heatBuild.Dispatch((cols*rows+63)/64, 1, {changed}, {heatList, heatArgs}, build, sizeof(build));
        UINT params[]{n, heatPhase++, phase, cols*rows*2};
        heatStep.DispatchIndirect(heatArgs, {materials, heatList}, {cells, stateCells, temperature, changed}, params, sizeof(params));
    }

    void classifyStep() {
        UINT args[]{0,2,1};
        UINT motion[]{0,2,1,0};
        indirectArgs.Upload(motion,uniformSkip() ? sizeof(motion) : sizeof(args));
        for (auto buffer : {&heatArgs,&bothArgs}) buffer->Upload(args,sizeof(args));
        UINT build[]{cols,rows,phase,forceWake};
        if (forceWake) --forceWake;
        activeBuild.Dispatch((cols*rows+63)/64,1,{changed,fullArgs},
            {activeList,indirectArgs,heatArgs,bothArgs},build,sizeof(build));
        UINT select[]{cols,rows,phase,n/32};
        selectSchedule.Dispatch(1,1,{}, {bothArgs,fullArgs},select,sizeof(select));
        UINT params[]{n,phase,phase+1,cols*rows*2};
        if (countState) fullStep.DispatchIndirect(fullArgs,{materials},{cells,stateCells,temperature,changed},params,sizeof(params));
        else if (nibbles()) fullStep.DispatchIndirect(fullArgs,{materials},{cells,stateCells},params,sizeof(params));
        else fullStep.DispatchIndirect(fullArgs,{materials},{cells,stateCells,temperature},params,sizeof(params));
        auto dispatch = [&](DX12Compute& kernel, DX12Buffer const& counts) {
            if (nibbles()) kernel.DispatchIndirect(counts,{materials,activeList},{cells,stateCells,changed},params,sizeof(params));
            else kernel.DispatchIndirect(counts,{materials,activeList},{cells,stateCells,temperature,changed},params,sizeof(params));
        };
        dispatch(step,indirectArgs);
        dispatch(heatStep,heatArgs);
        dispatch(bothStep,bothArgs);
        ++phase;
    }

    // Alternate three SoA planes with a single planar scratch UAV. Each dispatch
    // reads an immutable snapshot, including halos owned by neighboring groups.
    void simulateBatch(UINT passes) {
        UINT index = batchSize == 2 ? 0 : batchSize == 4 ? 1 : 2;
        auto& kernel = batches[index];
        if (!scratch) scratch.Init(3*n*n,true);
        if (!compiled[index]) {
            kernel.Init(densePrefix + std::format("#define BATCH {}\n", batchSize) + shader::packedStep);
            compiled[index] = true;
        }
        UINT reverse = 0;
        while (passes >= batchSize) {
            UINT args[]{n,phase,reverse,0};
            kernel.Dispatch((n/4+31)/32,n/32,{materials},{cells,stateCells,temperature,scratch},args,sizeof(args));
            reverse ^= 1;
            phase += batchSize;
            passes -= batchSize;
        }
        if (reverse) {
            cells.CopyFrom(scratch,n*n);
            stateCells.CopyFrom(scratch,n*n,0,n*n);
            temperature.CopyFrom(scratch,n*n,0,2*n*n);
        }
        if (passes) simulate(passes);
    }

    void simulate(UINT passes) {
        if (batchSize > 1 && n >= 128 && passes >= batchSize) {
            simulateBatch(passes);
            return;
        }
        for (UINT i = 0; i < passes; ++i) {
            if (hybrid()) { classifyStep(); continue; }
            UINT params[]{n, phase++, heatPhase, cols*rows*2};
            UINT groups = (n/lanes+31)/32;
            if (tiled()) {
                UINT args[]{0, 2, 1};
                indirectArgs.Upload(args, sizeof(args));
                UINT build[]{cols, rows, params[1], verifyAllTiles ? 1u : forceWake};
                if (forceWake) --forceWake;
                if (fullArgs) {
                    activeBuild.Dispatch((cols*rows+63)/64, 1, {changed}, {activeList, indirectArgs, fullArgs}, build, sizeof(build));
                    UINT select[]{cols, rows, params[1], n/32};
                    selectSchedule.Dispatch(1, 1, {}, {indirectArgs, fullArgs}, select, sizeof(select));
                    if (separateHeat()) fullStep.DispatchIndirect(fullArgs, {materials}, {cells, stateCells, temperature, changed}, params, sizeof(params));
                    else if (thermal()) fullStep.DispatchIndirect(fullArgs, {materials}, {cells, stateCells, temperature}, params, sizeof(params));
                    else fullStep.DispatchIndirect(fullArgs, {materials}, {cells, stateCells}, params, sizeof(params));
                } else {
                    activeBuild.Dispatch((cols*rows+63)/64, 1, {changed}, {activeList, indirectArgs}, build, sizeof(build));
                }
                if (thermal()) step.DispatchIndirect(indirectArgs, {materials, activeList}, {cells, stateCells, temperature, changed}, params, sizeof(params));
                else step.DispatchIndirect(indirectArgs, {materials, activeList}, {cells, stateCells, changed}, params, sizeof(params));
            } else if (thermal()) step.Dispatch(groups, n/32, {materials}, {cells, stateCells, temperature}, params, sizeof(params));
            else if (split()) step.Dispatch(groups, n/32, {materials}, {cells, stateCells}, params, sizeof(params));
            else if (materials) step.Dispatch(groups, n/32, {materials}, {cells}, params, sizeof(params));
            else step.Dispatch(groups, n/32, {}, {cells}, params, sizeof(params));
        }
    }

    // Evenly interleave heat updates while advancing the two block phases independently.
    void frame(UINT passes, DX12Buffer* trace = nullptr, UINT offset = 0) {
        if (!separateHeat() && !trace) { simulate(passes); return; }
        UINT ticks = separateHeat() ? heatPasses : 0;
        for (UINT i = 0; i < passes; ++i) {
            simulate(1);
            if (trace) {
                trace->CopyFrom(indirectArgs,4,offset);
                trace->CopyFrom(fullArgs,4,offset+4);
                offset += 8;
            }
            for (UINT j = i*ticks/passes; j < (i+1)*ticks/passes; ++j) {
                conductHeat();
                if (trace) {
                    trace->CopyFrom(heatArgs,4,offset);
                    offset += 4;
                }
            }
        }
    }

    void draw(bool cursor) {
        DX12BindBackBuffer();
        struct View { UINT size; float extent, x, y, radius; };
        View view{n, width, float(brush.x), float(brush.y), cursor ? float(brush.radius) : 0.f};
        render.SetConstants(0, &view, sizeof(view), false, true);
        render.Bind();
        render.Draw(3);
    }

    std::vector<UINT> snapshot() {
        std::vector<UINT> result(n*n);
        if (bits == 32) cells.Read(result.data(), n*n*4);
        else {
            UINT span = n/lanes, stride = 32/lanes;
            std::vector<UINT> words(n*span);
            auto unpack = [&](DX12Buffer const& plane, UINT shift) {
                plane.Read(words.data(), n*span*4);
                for (UINT y = 0; y < n; ++y)
                    for (UINT x = 0; x < n; ++x) {
                        UINT value = words[y*span+x%span] >> (stride*(x/span));
                        result[y*n+x] |= (value & ((1u << stride)-1)) << shift;
                    }
            };
            unpack(cells, 0);
            if (split()) unpack(stateCells, 8);
            if (temperature) unpack(temperature, 16);
        }
        return result;
    }

    void verify() {
        resize(128);
        paint(1);
        auto before = snapshot();
        simulate(64);
        auto after = snapshot();
        long long descent = 0;
        for (UINT i = 0; i < n*n; ++i) {
            if ((before[i] == 1) != (after[i] == 1)) throw std::runtime_error("Wall moved");
            descent += ((after[i] > 1) - (before[i] > 1)) * int(i/n);
        }
        std::sort(before.begin(), before.end());
        std::sort(after.begin(), after.end());
        if (before != after || descent <= 0) throw std::runtime_error("Conservation or gravity failed");
        paint(2);
        after = snapshot();
        if (std::count_if(after.begin(), after.end(), [](UINT v){return v > 1;}) != 126*126/2)
            throw std::runtime_error("Density failed");
        paint(3);
        auto centerPixel = [&](UINT buttons) {
            paint(0, 0, Brush{width/2, width/2, 18, buttons});
            draw(false);
            DX12Compose();
            BYTE pixel[4]{};
            DX12GetOutputTexture().Read(pixel, 4, width/2, width/2, 1, 1);
            return pixel[0];
        };
        if (centerPixel(MK_LBUTTON) < 200 || centerPixel(MK_MBUTTON) < 60 ||
            centerPixel(MK_RBUTTON) > 40)
            throw std::runtime_error("Brush or SDR output failed");
        puts("PASS gravity, conservation, fixed walls, benchmark density, brushes and SDR output");
    }
};

void compareCells(World& a, World& b) {
    for (UINT n : {32, 96, 256, 800}) {
        for (World* w : {&a, &b}) {
            w->resize(n);
            w->paint(2, 412);
            w->paint(0, 123, Brush{200, 400, 55, MK_LBUTTON});
            w->paint(0, 0, Brush{603, 403, 23, MK_MBUTTON});
            w->paint(0, 0, Brush{2, 100, 60, MK_RBUTTON});
        }
        for (UINT steps : {0, 1, 1, 1, 1, 63}) {
            a.simulate(steps);
            b.simulate(steps);
            if (a.snapshot() != b.snapshot()) throw std::runtime_error("8/32-bit grid mismatch");
        }
    }
    puts("PASS exact 8/32-bit grid equivalence including seams and brushes");
}

void verifyWater(World& wet, World& dry) {
    constexpr UINT n = 128;
    wet.resize(n);
    dry.resize(n);
    wet.paint(2, 531);
    dry.paint(2, 531);
    wet.simulate(37);
    dry.simulate(37);
    if (wet.snapshot() != dry.snapshot()) throw std::runtime_error("Dry behavior changed");

    // Isolate one vertical exchange and one supported lateral flow in phase zero.
    wet.paint(3);
    wet.paint(0, 0, Brush{200, 207, 7, MK_LBUTTON | MK_SHIFT});
    wet.paint(0, 0, Brush{200, 194, 7, MK_LBUTTON});
    wet.paint(0, 0, Brush{400, 795, 7, MK_LBUTTON | MK_SHIFT});
    auto original = wet.snapshot();
    wet.simulate(1);
    auto moved = wet.snapshot();
    UINT top = 32*n+32, floor = (n-2)*n+64;
    if (original[top] < 2 || original[top] == 255 || original[top+n] != 255 ||
        moved[top] != 255 || moved[top+n] != original[top])
        throw std::runtime_error("Sand did not displace water");
    if (original[floor] != 255 || original[floor+1] || moved[floor] || moved[floor+1] != 255)
        throw std::runtime_error("Water did not spread");

    for (UINT scene : {4,5}) {
        wet.paint(scene);
        auto before = wet.snapshot();
        wet.simulate(256);
        auto after = wet.snapshot();
        int descent = 0;
        auto sand = [](UINT v) { return v > 1 && v < 255; };
        for (UINT i = 0; i < n*n; ++i) {
            if ((before[i] == 1) != (after[i] == 1)) throw std::runtime_error("Wet wall moved");
            descent += (sand(after[i])-sand(before[i])) * int(i/n);
        }
        std::sort(before.begin(), before.end());
        std::sort(after.begin(), after.end());
        if (before != after || descent <= 0) throw std::runtime_error("Wet conservation or gravity failed");
        if (scene == 5 && (std::count(after.begin(), after.end(), 255u) != 3969 ||
            std::count_if(after.begin(), after.end(), sand) != 3969))
            throw std::runtime_error("Mixed density failed");
    }
    puts("PASS dry parity, sinking, lateral flow, walls, mixed density and conservation");
}

void verifyOil(World& oily, World& wet) {
    constexpr UINT n = 128, span = n/4;
    oily.resize(n);
    wet.resize(n);
    // Enumerate all 5^4 local configurations using a synthetic test fixture.
    // The interactive and timed scenes are generated entirely on the GPU.
    constexpr UINT materials[]{0, 1, 123, 254, 255};
    std::vector<UINT> words(n*span);
    auto base = [](UINT k) { return (2+2*(k/25))*n + 2+2*(k%25); };
    for (UINT k = 0; k < 625; ++k) {
        UINT pattern = k;
        for (UINT offset : {0u, 1u, n, n+1}) {
            UINT i = base(k)+offset;
            words[(i/n)*span+i%span] |= materials[pattern%5] << (8*((i%n)/span));
            pattern /= 5;
        }
    }
    oily.cells.Upload(words.data(), n*n);
    oily.phase = 0;
    auto before = oily.snapshot();
    oily.simulate(1);
    auto after = oily.snapshot();
    auto density = [](UINT v) { return v == 0 ? 0 : v == 254 ? 1 : v == 255 ? 2 : 3; };
    for (UINT k = 0; k < 625; ++k) {
        UINT i = base(k);
        auto sorted = [i](auto const& cells) {
            std::array<UINT,4> block{cells[i], cells[i+1], cells[i+n], cells[i+n+1]};
            std::sort(block.begin(), block.end());
            return block;
        };
        if (sorted(before) != sorted(after)) throw std::runtime_error("Oil block conservation failed");
        for (UINT j : {i, i+1}) {
            UINT a = before[j], c = before[j+n];
            if ((a == 1) != (after[j] == 1) || (c == 1) != (after[j+n] == 1))
                throw std::runtime_error("Oil wall moved");
            if (a != 1 && c != 1 && density(a) > density(c) && (after[j] != c || after[j+n] != a))
                throw std::runtime_error("Vertical density priority failed");
        }
    }
    wet.paint(5, 123);
    oily.paint(5, 123);
    wet.simulate(64);
    oily.simulate(64);
    if (wet.snapshot() != oily.snapshot()) throw std::runtime_error("Water behavior changed");
    oily.paint(3);
    oily.paint(0, 0, Brush{400, 400, 10, MK_LBUTTON | MK_CONTROL});
    if (oily.snapshot()[64*n+64] != 254) throw std::runtime_error("Oil brush failed");
    for (UINT scene : {6, 7}) {
        oily.paint(scene);
        before = oily.snapshot();
        oily.simulate(256);
        after = oily.snapshot();
        int rise = 0;
        for (UINT i = 0; i < n*n; ++i) {
            if ((before[i] == 1) != (after[i] == 1)) throw std::runtime_error("Oil border moved");
            rise += ((before[i] == 254)-(after[i] == 254))*int(i/n);
        }
        std::sort(before.begin(), before.end());
        std::sort(after.begin(), after.end());
        if (before != after || (scene == 6 && rise <= 0)) throw std::runtime_error("Oil separation failed");
        if (scene == 7 && (std::count(after.begin(), after.end(), 254u) != 1984 ||
            std::count(after.begin(), after.end(), 255u) != 1985))
            throw std::runtime_error("Oil density failed");
    }
    puts("PASS 625 local cases, density swaps, water parity, oil brush, rise and conservation");
}

void verifyDensity(World& generic, World& oily) {
    // Exercise every 2x2 rank combination. Give cells distinct state bits so
    // equal-density swaps and damage to the low nibble are observable.
    constexpr UINT n = 512, span = n/4;
    generic.resize(n);
    std::vector<UINT> words(n*span), expected(n*n);
    // Bits 6 and 7 of the block index choose its packed byte lane.
    for (UINT lane = 0; lane < 4; ++lane) {
        std::fill(words.begin(), words.end(), 0);
        for (UINT k = 0; k < 65536; ++k) {
            UINT i = (k/256)*2*n + (k%256)*2;
            UINT shifts = k ^ (lane << 6);
            for (UINT offset : {0u, 1u, n, n+1}) {
                UINT j = i+offset;
                UINT v = ((shifts & 15) << 4) | ((k+offset%2+2*(offset/n)) & 15);
                expected[j] = v;
                words[(j/n)*span+j%span] |= v << (8*((j%n)/span));
                shifts >>= 4;
            }
            auto& a = expected[i];
            auto& b = expected[i+1];
            auto& c = expected[i+n];
            auto& d = expected[i+n+1];
            auto rank = [](UINT v){ return v >> 4; };
            auto sinks = [&](UINT top, UINT bottom) {
                return rank(top) != 15 && rank(top) > rank(bottom);
            };
            bool left = sinks(a,c), right = sinks(b,d);
            if (left) std::swap(a,c);
            if (right) std::swap(b,d);
            if (left || right) continue;
            if (sinks(a,b) && sinks(a,d)) std::swap(a,d);
            else if (sinks(b,a) && sinks(b,c)) std::swap(b,c);
            else if (rank(a) < 8 && rank(b) < 8 && (!rank(a) != !rank(b))) std::swap(a,b);
        }
        generic.cells.Upload(words.data(), n*n);
        generic.phase = 0;
        generic.simulate(1);
        if (generic.snapshot() != expected) throw std::runtime_error("Packed rank or state mismatch");
    }

    oily.resize(n);
    for (UINT scene : {6,7}) {
        generic.paint(scene, 713);
        oily.paint(scene, 713);
        for (UINT steps : {0, 1, 3, 3, 57, 192}) {
            generic.simulate(steps);
            oily.simulate(steps);
            auto a = generic.snapshot(), b = oily.snapshot();
            for (UINT i = 0; i < n*n; ++i) {
                UINT type = b[i] == 0 ? 0 : b[i] == 1 ? 15 : b[i] == 254 ? 2 : b[i] == 255 ? 5 : 10;
                if ((a[i] >> 4) != type) {
                    throw std::runtime_error(std::format("Parity mismatch at {},{} scene {} phase {} expected {} got {}", i%n,i/n,scene,generic.phase,type,a[i]>>4));
                }
            }
        }
    }
    generic.paint(9, 713);
    auto before = generic.snapshot();
    generic.simulate(256);
    auto after = generic.snapshot();
    std::sort(before.begin(), before.end());
    std::sort(after.begin(), after.end());
    if (before != after) throw std::runtime_error("Density or state conservation failed");
    puts("PASS 65536 rank patterns in all four lanes, byte state, 3-material parity and 14-material conservation");
}

void simulateReference(std::vector<UINT>& expected, UINT n, UINT passes) {
    auto rank = [](UINT id) { return materialTable[id & 255] & 127; };
    auto sinks = [&](UINT a, UINT b) { return rank(a) != 127 && rank(a) > rank(b); };
    for (UINT phase = 0; phase < passes; ++phase) {
        UINT dx = (phase ^ (phase >> 1)) & 1;
        for (UINT y = phase & 1; y+1 < n; y += 2) {
            for (UINT x = dx; x+1 < n; x += 2) {
                UINT i = y*n+x;
                auto& a = expected[i];
                auto& b = expected[i+1];
                auto& c = expected[i+n];
                auto& d = expected[i+n+1];
                bool left = sinks(a,c), right = sinks(b,d);
                if (left) std::swap(a,c);
                if (right) std::swap(b,d);
                if (left || right) continue;
                if (sinks(a,b) && sinks(a,d)) std::swap(a,d);
                else if (sinks(b,a) && sinks(b,c)) std::swap(b,c);
                else if ((!rank(a) && rank(b) && (materialTable[b & 255]&128)) ||
                         (!rank(b) && rank(a) && (materialTable[a & 255]&128)))
                    std::swap(a,b);
            }
        }
    }
}

void verifyNibbles(World& compact, World& uniform) {
    constexpr UINT n = 512, span = n/4;
    for (auto w : {&compact,&uniform}) w->resize(n);
    if (compact.temperature) throw std::runtime_error("Unexpected third cell plane");
    for (UINT scene : {11,15,16,18}) {
        for (auto w : {&compact,&uniform}) w->paint(scene,27);
        auto check = [&] {
            auto raw = compact.snapshot(), ref = uniform.snapshot();
            for (UINT i = 0; i < raw.size(); ++i) {
                UINT id = ref[i]&255, t = ((ref[i]>>16)+8)/17;
                UINT state = id == 250 ? 15 : (ref[i]>>12)&15;
                if (raw[i] != (id | (state<<8) | (t<<12)))
                    throw std::runtime_error("ID or nibble mismatch");
            }
        };
        check();
        if (scene == 15) {
            for (UINT steps : {5,32,96}) {
                for (auto w : {&compact,&uniform}) w->simulate(steps);
                check();
            }
        }
    }
    compact.paint(3);
    std::vector<UINT> ids(n*span,0xffffffffu), aux(n*span);
    auto set = [&](UINT x, UINT y, UINT id, UINT temp, UINT state = 0) {
        UINT i = y*span+x%span, shift = 8*(x/span), keep = ~(255u<<shift);
        ids[i] = (ids[i]&keep) | (id<<shift);
        aux[i] = (aux[i]&keep) | ((state | temp<<4)<<shift);
    };
    set(10,10,252,12);
    set(12,10,248,11);
    set(14,10,229,6);
    set(16,10,251,5);
    set(18,10,40,8);
    set(20,10,249,9);
    set(22,10,204,10,13);
    set(22,11,0,2);
    set(127,63,252,9,7);
    set(128,63,252,1,8);
    set(128,64,252,1,9);
    compact.cells.Upload(ids.data(),UINT(ids.size()*4));
    compact.stateCells.Upload(aux.data(),UINT(aux.size()*4));
    compact.simulate(1);
    auto cells = compact.snapshot();
    auto expect = [&](UINT x, UINT y, UINT id, UINT t, UINT state = 0) {
        if (cells[y*n+x] != (id | state<<8 | t<<12))
            throw std::runtime_error(std::format("Bad packed cell at {},{} got {}",x,y,cells[y*n+x]));
    };
    expect(10,10,248,12);
    expect(12,10,252,11);
    expect(14,10,251,6);
    expect(16,10,229,5);
    expect(18,10,250,15,15);
    expect(20,10,250,15,15);
    expect(22,10,0,4);
    expect(22,11,204,8,13);
    compact.simulate(1);
    cells = compact.snapshot();
    expect(127,63,252,7,7);
    expect(128,63,252,2,8);
    expect(128,64,252,2,9);
    compact.simulate(61);
    cells = compact.snapshot();
    expect(18,10,250,15);
    compact.simulate(1);
    cells = compact.snapshot();
    expect(18,10,0,15);
    compact.paint(18);
    compact.simulate(40);
    compact.heatBrush = 1;
    compact.paint(0,0,Brush{200,600,18,MK_LBUTTON});
    compact.heatBrush = 0;
    compact.simulate(12);
    cells = compact.snapshot();
    expect(128,384,248,14);
    compact.release();
    uniform.release();
    puts("PASS packed seeds, motion parity, phase changes, ignition, expiry, heat brush and packed seams");
}

void verifyLazyState(World& full, World& group, World& local) {
    constexpr UINT n=1024;
    auto worlds = {&full,&group,&local};
    for (auto w : worlds) w->resize(n);
    auto compare = [&] {
        auto ref = full.snapshot();
        for (auto w : {&group,&local}) {
            auto got = w->snapshot();
            for (UINT i=0; i<ref.size(); ++i) {
                // Non-fire state is intentionally unspecified and never rendered.
                UINT mask = (ref[i]&255)==250 ? 0xffffffu : 0xff00ffu;
                if ((ref[i]^got[i])&mask)
                    throw std::runtime_error(std::format("Lazy state mismatch at {} phase {}",i,w->phase));
            }
        }
    };
    for (UINT scene : {15,11,16,14,18}) {
        for (auto w : worlds) w->paint(scene,27);
        for (UINT steps : {1,3,1,4,24,32,64}) {
            for (auto w : worlds) w->simulate(steps);
            compare();
        }
    }
    // A moving fire-free field must leave even nonuniform stale bytes untouched.
    std::vector<UINT> poison(n*n/4), result(poison.size());
    for (UINT i=0; i<poison.size(); ++i) poison[i] = i*0x9e3779b9u;
    for (auto w : {&group,&local}) {
        w->paint(15,27);
        w->stateCells.Upload(poison.data(),n*n);
        w->simulate(16);
        w->stateCells.Read(result.data(),n*n);
        if (result != poison) throw std::runtime_error("Unnecessary state writes");
    }
    // Cross a packed strip seam and a 64-row tile boundary with oil and heat.
    for (auto w : worlds) {
        w->paint(3);
        w->simulate(8);
        w->brushMaterial = 40;
        w->paint(0,0,Brush{200,200,16,MK_LBUTTON});
        if (w->lazyState()) w->stateCells.Upload(poison.data(),n*n);
        w->heatBrush = 1;
        w->paint(0,0,Brush{200,200,12,MK_LBUTTON});
        w->heatBrush = 0;
        w->brushMaterial = materialId(153);
        w->simulate(1);
    }
    compare();
    auto hot = full.snapshot();
    if (std::ranges::none_of(hot,[](UINT v){return (v&255)==250;}))
        throw std::runtime_error("Heat brush produced no fire");
    for (UINT steps : {1,3,59,1,32}) {
        for (auto w : worlds) w->simulate(steps);
        compare();
    }
    for (auto w : worlds) w->release();
    puts("PASS lazy state ID, temperature, untouched idle state, fire lifetime, ignition and seams");
}

// Count logical state accesses in a separate replay with instrumented kernels.
void measureStateCoverage(UINT n) {
    for (auto chem : {Chemistry::Uniform,Chemistry::GroupState,Chemistry::LocalState}) {
        World w(16,Fluid::Table,Layout::Adaptive,chem,true);
        w.resize(n);
        for (UINT scene : {15,11,16}) {
            w.paint(scene,16*7919);
            if (scene!=11) w.frame(8);
            UINT counts[2]{}, offset = w.cols*w.rows*24;
            w.changed.Upload(counts,sizeof(counts),offset);
            for (UINT f=0; f<16; ++f) {
                w.frame(8);
                DX12Submit();
            }
            w.changed.Read(counts,sizeof(counts),offset);
            double groups = 128.0*w.cols*(n/32);
            double blocks = 128.0*(n/8)*(n/2-0.5);
            if (counts[0]>groups || counts[1]>blocks || (scene==15 && w.lazyState() && counts[1]))
                throw std::runtime_error("Invalid state coverage");
            printf("coverage %u %s groups=%.5f blocks=%.5f\n",scene,
                chem==Chemistry::Uniform ? "uniform" : chem==Chemistry::GroupState ? "group" : "local",
                counts[0]*100.0/groups,counts[1]*100.0/blocks);
        }
    }
}

void verifyLocalHeat(World& control, World& equal, World& exact) {
    constexpr UINT n=512, span=n/4;
    std::vector<UINT> ids(n*span,0xffffffffu), temps(n*span,0x18181818u);
    // Each strip has a different uniform temperature. Phase changes and
    // ignition must still run, even inside a locally isothermal footprint.
    for (UINT y : {2,3}) for (UINT x : {2,3}) {
        ids[y*span+x] = 229u | (251u<<8) | (252u<<16) | (40u<<24);
        temps[y*span+x] = 125u | (24u<<8) | (240u<<16) | (160u<<24);
    }
    ids[4*span+4] = 0xccccccccu;
    ids[5*span+4] = 0;
    temps[4*span+4] = 0x19191919u;
    // Differences 3 and 4 exercise opposite sides of integer conduction.
    ids[6*span+6] = ids[6*span+7] = 0xfcfcfcfcu;
    temps[6*span+6] = 0x1b1c1b1cu;
    auto worlds = {&control,&equal,&exact};
    for (auto w : worlds) {
        w->resize(n);
        w->paint(3);
        w->cells.Upload(ids.data(),n*n);
        w->temperature.Upload(temps.data(),n*n);
        w->simulate(1);
        auto result=w->snapshot();
        if ((result[2*n+2]&255)!=251 || (result[2*n+2+span]&255)!=229 ||
            (result[2*n+2+2*span]&255)!=248 || (result[2*n+2+3*span]&255)!=250 ||
            result[2*n+2+3*span]>>16 != 255 || result[5*n+4]>>16 != 25 ||
            result[6*n+6]>>16 != 27 || result[6*n+6+span]>>16 != 27 ||
            result[6*n+7]>>16 != 25 || result[6*n+7+span]>>16 != 24)
            throw std::runtime_error("Local heat conversion or advection mismatch");
    }
    for (UINT steps : {0,1,2,4,64}) {
        for (auto w : worlds) w->simulate(steps);
        auto ref = control.snapshot();
        if (ref!=equal.snapshot() || ref!=exact.snapshot()) throw std::runtime_error("Local heat parity failure");
    }
    for (auto w : worlds) w->release();
    puts("PASS local heat isothermal conversions, ignition, one-unit transport and parity");
}

// Count logical work in an untimed dense replay. Timed variants do not
// include counters, reductions or the extra UAV.
void measureLocalHeat(World& w, UINT n) {
    DX12Compute probe;
    probe.Init(w.densePrefix+"#define COUNT_TEMP 1\n"+shader::packedStep);
    DX12Buffer counts;
    counts.Init(12,true);
    w.resize(n);
    w.bandPercent=100;
    for (UINT scene : {11,16}) {
        w.paint(scene,16*7919);
        if (scene==16) w.frame(8);
        UINT totals[3]{};
        counts.Upload(totals,sizeof(totals));
        for (UINT i=0; i<128; ++i) {
            UINT params[]{n,w.phase,w.phase+1,0};
            probe.Dispatch((n/4+31)/32,n/32,{w.materials},{w.cells,w.stateCells,w.temperature,counts},params,sizeof(params));
            ++w.phase;
            if (i%8==7) DX12Submit();
        }
        counts.Read(totals,sizeof(totals));
        double blocks=128.0*(n/8)*(n/2-0.5);
        if (totals[0]>blocks || totals[1]>blocks || totals[2]>totals[1])
            throw std::runtime_error("Invalid local heat counters");
        printf("thermal %u %s conduction=%.4f baselineStores=%.4f stores=%.4f\n",scene,
            w.chemistry==Chemistry::LocalTemp ? "equal" : "exact",
            totals[0]*100.0/blocks,totals[1]*100.0/blocks,totals[2]*100.0/blocks);
    }
    w.release();
}

void verifyUniform(World& uniform, World& hybrid) {
    constexpr UINT n = 1024;
    for (auto w : {&uniform,&hybrid}) w->resize(n);
    for (UINT scene : {15,11,16,18,14,3}) {
        for (auto w : {&uniform,&hybrid}) w->paint(scene,27);
        for (UINT steps : {4,1,4,24,36,64}) {
            for (auto w : {&uniform,&hybrid}) w->simulate(steps);
            if (uniform.snapshot() != hybrid.snapshot())
                throw std::runtime_error(std::format("Uniform mismatch scene {} phase {}",scene,uniform.phase));
            if (scene == 15 && uniform.phase == 5) {
                UINT skipped;
                uniform.indirectArgs.Read(&skipped,4,12);
                if (!skipped) throw std::runtime_error("No uniform motion tiles skipped");
                for (auto w : {&uniform,&hybrid}) {
                    w->heatBrush = 1;
                    w->paint(0,0,Brush{200,200,18,MK_LBUTTON});
                    w->heatBrush = 2;
                    w->paint(0,0,Brush{401,398,8,MK_LBUTTON});
                    w->heatBrush = 0;
                }
            }
        }
    }
    // A one-unit jump cannot conduct, but swaps must carry it across tile edges.
    std::vector<UINT> temperatures(n*n/4);
    for (UINT i = 0; i < temperatures.size(); ++i)
        temperatures[i] = (((i%256)/32 + (i/256)/64)&1) ? 0x19191919u : 0x18181818u;
    for (auto w : {&uniform,&hybrid}) {
        w->paint(15,27);
        w->temperature.Upload(temperatures.data(),UINT(temperatures.size()*4));
    }
    for (UINT steps : {4,1,3,24,64}) {
        for (auto w : {&uniform,&hybrid}) w->simulate(steps);
        if (uniform.snapshot() != hybrid.snapshot()) throw std::runtime_error("Uniform boundary mismatch");
    }
    uniform.release();
    hybrid.release();
    puts("PASS uniform motion skip, brush invalidation, one-unit seams and three-plane hybrid parity");
}

void verifyHybrid(World& hybrid, World& fused) {
    constexpr UINT n = 1024;
    for (auto w : {&hybrid,&fused}) w->resize(n);
    for (UINT scene : {11,15,16}) {
        for (auto w : {&hybrid,&fused}) w->paint(scene,27);
        for (UINT steps : {4,1,8,56,64}) {
            for (auto w : {&hybrid,&fused}) w->simulate(steps);
            if (hybrid.snapshot() != fused.snapshot()) throw std::runtime_error("Hybrid movement or dense parity failed");
        }
    }
    // Adjacent cold sand and hot air overlap in the one-tile wake halo.
    // Phase 8 is a thermal tick. Up to that point the heat edit is local.
    for (auto w : {&hybrid,&fused}) {
        w->paint(3);
        w->simulate(8);
        w->paint(0,0,Brush{200,200,12,MK_LBUTTON});
        w->heatBrush = 1;
        w->paint(0,0,Brush{200,300,12,MK_LBUTTON});
        w->heatBrush = 0;
        w->simulate(1);
    }
    if (hybrid.snapshot() != fused.snapshot()) throw std::runtime_error("Mixed tile boundary mismatch");
    std::vector<UINT> tiles(hybrid.cols*hybrid.rows*3);
    hybrid.activeList.Read(tiles.data(),UINT(tiles.size()*4));
    std::vector<bool> seen(hybrid.cols*hybrid.rows);
    UINT segment = 0;
    for (auto args : {&hybrid.indirectArgs,&hybrid.heatArgs,&hybrid.bothArgs}) {
        UINT count;
        args->Read(&count,4);
        if (!count || count > seen.size()) throw std::runtime_error("Missing hybrid dispatch type");
        for (UINT i = 0; i < count; ++i) {
            UINT xy = tiles[segment*seen.size()+i], x = xy&65535, y = xy>>16;
            if (x >= hybrid.cols || y >= hybrid.rows || seen[y*hybrid.cols+x])
                throw std::runtime_error("Invalid hybrid tile ownership");
            seen[y*hybrid.cols+x] = true;
        }
        ++segment;
    }
    // Slow conduction should match eight ordinary heat phases over 64 steps.
    for (auto w : {&hybrid,&fused}) {
        w->paint(18);
        w->simulate(4);
    }
    hybrid.simulate(64);
    fused.simulate(8);
    if (hybrid.snapshot() != fused.snapshot()) throw std::runtime_error("Hybrid slow conduction mismatch");
    hybrid.paint(3);
    hybrid.simulate(8);
    hybrid.heatBrush = 1;
    hybrid.paint(0,0,Brush{200,200,12,MK_LBUTTON});
    hybrid.heatBrush = 0;
    hybrid.simulate(1);
    UINT count;
    hybrid.heatArgs.Read(&count,4);
    if (!count) throw std::runtime_error("Heat edit did not wake heat tiles");
    hybrid.release();
    fused.release();
    puts("PASS hybrid dense and motion parity, slow heat cadence, disjoint mixed dispatches and seam exchange");
}

void verifySplitHeat(World& split) {
    World reference(16, Fluid::Table, Layout::Adaptive, Chemistry::SplitHeat);
    reference.verifyAllTiles = true;
    constexpr UINT n = 512;
    for (auto w : {&reference,&split}) w->resize(n);
    for (UINT rate : {1,2}) {
        for (UINT scene : {18,16,11,3}) {
            for (auto w : {&reference,&split}) {
                w->bandPercent = 10;
                w->heatPasses = rate;
                w->paint(scene,27);
            }
            for (UINT f = 0; f < 20; ++f) {
                for (auto w : {&reference,&split}) {
                    if (scene == 3 && f == 6) {
                        w->heatBrush = 1;
                        w->paint(0,0,Brush{200,200,16,MK_LBUTTON});
                        w->heatBrush = 0;
                    }
                    w->frame(8);
                }
                if (f == 6 || f == 19) {
                    if (reference.snapshot() != split.snapshot())
                        throw std::runtime_error(std::format("Split mismatch scene {} rate {} frame {}",scene,rate,f));
                    if (scene == 18 || scene == 3) {
                        UINT motion, conduction;
                        split.indirectArgs.Read(&motion,4);
                        split.heatArgs.Read(&conduction,4);
                        if (motion || (scene == 18 && !conduction)) throw std::runtime_error("Heat woke stationary matter");
                    }
                }
            }
        }
    }
    // Melt a patch on a sleeping bed. Check the very next material pass.
    split.bandPercent = 0;
    split.paint(18);
    for (int i = 0; i < 5; ++i) split.frame(8);
    split.heatBrush = 1;
    split.paint(0,0,Brush{200,600,18,MK_LBUTTON});
    split.heatBrush = 0;
    split.conductHeat();
    auto cells = split.snapshot();
    if ((cells[384*n+128]&255) != 248) throw std::runtime_error("Heat brush failed to melt rock");
    split.simulate(1);
    UINT count;
    split.indirectArgs.Read(&count,4);
    if (!count) throw std::runtime_error("Conversion failed to wake motion");
    split.bandPercent = 100;
    split.release();
    puts("PASS separate motion and heat lists, both rates vs forced coverage, local heating and phase-change wake");
}

void verifyHeat(World& heat) {
    World full(16, Fluid::Table, Layout::SkipIdle, Chemistry::Thermal);
    constexpr UINT n = 512, span = n/4;
    for (auto w : {&heat, &full}) w->resize(n);
    for (UINT scene : {14,16,18,11}) {
        for (auto w : {&heat, &full}) w->paint(scene, 27);
        for (UINT passes : {1,3,8,60,64}) {
            for (auto w : {&heat, &full}) w->simulate(passes);
            if (heat.snapshot() != full.snapshot()) throw std::runtime_error("Thermal scheduler mismatch");
        }
    }
    heat.paint(3);
    std::vector<UINT> ids(n*span,0xffffffffu), temperatures(n*span,0x18181818u);
    auto set = [&](UINT x, UINT y, UINT id, UINT t) {
        UINT i = y*span+x%span, shift = 8*(x/span), keep = ~(255u<<shift);
        ids[i] = (ids[i]&keep) | (id<<shift);
        temperatures[i] = (temperatures[i]&keep) | (t<<shift);
    };
    // Isolate threshold checks with insulating walls.
    set(10,10,252,200);
    set(12,10,248,180);
    set(14,10,229,100);
    set(16,10,251,80);
    set(18,10,40,135);
    set(20,10,249,155);
    set(22,10,204,100);
    set(22,11,0,20);
    set(127,63,252,160);
    set(128,63,252,24);
    set(128,64,252,24);
    heat.cells.Upload(ids.data(),UINT(ids.size()*4));
    heat.temperature.Upload(temperatures.data(),UINT(temperatures.size()*4));
    heat.simulate(1);
    auto cells = heat.snapshot();
    auto check = [&](UINT x, UINT y, UINT id, UINT t) {
        UINT v = cells[y*n+x];
        if ((v&255)!=id || (v>>16)!=t)
            throw std::runtime_error(std::format("Thermal mismatch at {},{} got id {} temperature {}",x,y,v&255,v>>16));
    };
    check(10,10,248,200);
    check(12,10,252,180);
    check(14,10,251,100);
    check(16,10,229,80);
    check(18,10,250,255);
    check(20,10,250,255);
    check(22,10,0,40);
    check(22,11,204,80);
    heat.simulate(1);
    cells = heat.snapshot();
    check(127,63,252,126);
    check(128,63,252,50);
    check(128,64,252,32);
    heat.paint(3);
    heat.simulate(8);
    heat.heatBrush = 1;
    heat.paint(0,0,Brush{200,200,12,MK_LBUTTON});
    heat.simulate(1);
    UINT count;
    heat.indirectArgs.Read(&count,sizeof(count));
    if (!count || count >= heat.cols*heat.rows) throw std::runtime_error("Heat brush wake mismatch");
    heat.simulate(1024);
    heat.indirectArgs.Read(&count,sizeof(count));
    if (count) throw std::runtime_error("Heat did not settle");
    heat.heatBrush = 0;
    heat.release();
    puts("PASS heat transfer, advection, phase transitions, ignition, seam, tile wake, sleep and full-grid parity");
}

void verifyReactions(World& adaptive, World& lookup, World& grouped) {
    World full(16, Fluid::Table, Layout::SkipIdle, Chemistry::Enabled);
    World inert(16, Fluid::Table, Layout::Adaptive, Chemistry::Inert);
    constexpr UINT n = 512, span = n/4;
    for (auto w : {&adaptive, &full, &inert, &lookup, &grouped}) w->resize(n);
    for (UINT scene : {14,15,16,11}) {
        for (auto w : {&adaptive, &full, &inert, &lookup, &grouped}) w->paint(scene, 27);
        if (adaptive.snapshot() != inert.snapshot()) throw std::runtime_error("Reaction seed mismatch");
        for (UINT passes : {1,3,4,56,8,64}) {
            full.simulate(passes);
            adaptive.simulate(passes);
            lookup.simulate(passes);
            grouped.simulate(passes);
            if (grouped.snapshot() != lookup.snapshot()) throw std::runtime_error("Reaction class mismatch");
            if (lookup.snapshot() != adaptive.snapshot()) throw std::runtime_error("Reaction table mismatch");
            if (full.snapshot() != adaptive.snapshot()) throw std::runtime_error("Reaction schedule mismatch");
            if (scene == 15) {
                inert.simulate(passes);
                if (inert.snapshot() != adaptive.snapshot()) throw std::runtime_error("Inert movement changed");
            }
        }
    }
    adaptive.paint(3);
    std::vector<UINT> ids(n*span), states(n*span);
    adaptive.cells.Read(ids.data(), UINT(ids.size()*4));
    adaptive.stateCells.Read(states.data(), UINT(states.size()*4));
    auto set = [&](UINT x, UINT y, UINT id, UINT state = 0) {
        UINT shift = 8*(x/span), i = y*span + x%span;
        ids[i] |= id << shift;
        states[i] |= state << shift;
    };
    set(20,20,229);
    set(20,21,248);
    set(40,40,250,64);
    set(41,40,40);
    set(40,41,249);
    set(60,61,251);
    set(127,64,250,64);
    set(128,64,249);
    set(240,63,250,64);
    set(240,64,249);
    adaptive.cells.Upload(ids.data(), UINT(ids.size()*4));
    adaptive.stateCells.Upload(states.data(), UINT(states.size()*4));
    adaptive.simulate(1);
    auto cells = adaptive.snapshot();
    auto check = [&](UINT x, UINT y, UINT expected) {
        if (cells[y*n+x] != expected)
            throw std::runtime_error(std::format("Reaction at {},{} expected {} got {}", x,y,expected,cells[y*n+x]));
    };
    check(20,20,251);
    check(20,21,252);
    check(41,40,250+63*256);
    check(40,41,250+63*256);
    check(60,60,251);
    check(60,61,0);
    adaptive.simulate(1);
    cells = adaptive.snapshot();
    check(128,64,250+63*256);
    check(240,64,250+63*256);
    check(20,19,251);
    adaptive.simulate(70);
    cells = adaptive.snapshot();
    check(20,21,252);
    check(20,1,251);
    check(41,40,0);
    check(40,41,0);
    check(128,64,0);
    check(240,64,0);
    // Place every ordered pair on both rows of its own block. Solid
    // products prevent gravity from masking address or byte-order errors.
    ReactionTable test;
    std::vector<UINT> expected(n*n);
    std::fill(ids.begin(), ids.end(), 0);
    std::fill(states.begin(), states.end(), 0);
    for (UINT a = 0; a < 256; ++a) {
        for (UINT b = 0; b < 256; ++b) {
            UINT left = (a == 249 || (a != 252 && (b&1))) ? 252 : 249;
            UINT right = (b == 255 || (b != 252 && (a&1))) ? 252 : 255;
            test.entries[a*256+b] = (a^left) | ((b^right)<<8);
            for (UINT y : {2*a,2*a+1}) {
                set(2*b,y,a,77);
                set(2*b+1,y,b,99);
                expected[y*n+2*b] = left;
                expected[y*n+2*b+1] = right;
            }
        }
    }
    lookup.paint(3);
    lookup.cells.Upload(ids.data(), UINT(ids.size()*4));
    lookup.stateCells.Upload(states.data(), UINT(states.size()*4));
    lookup.uploadReactions(test);
    lookup.simulate(1);
    if (lookup.snapshot() != expected) throw std::runtime_error("Ordered reaction matrix mismatch");
    // Reuse all ordered input pairs with the production rules.
    lookup.uploadReactions(defaultReactions());
    for (auto w : {&lookup, &grouped}) {
        w->paint(3);
        w->cells.Upload(ids.data(), UINT(ids.size()*4));
        w->stateCells.Upload(states.data(), UINT(states.size()*4));
        w->simulate(1);
    }
    if (lookup.snapshot() != grouped.snapshot()) throw std::runtime_error("Class pair mismatch");
    grouped.release();
    puts("PASS 32 reaction classes vs 256 IDs on all ordered pairs and simulation scenes");
    lookup.release();
    adaptive.release();
    puts("PASS 65536 ordered reaction pairs and hardcoded parity");
    puts("PASS lava cooling, steam rise, oil and wood ignition, fire expiry, packed seam, tile boundary and scheduler parity");
}

void verifyState(World& ids, World& state) {
    for (UINT n : {32, 96, 512}) {
        ids.resize(n);
        state.resize(n);
        for (auto w : {&ids, &state}) w->paint(11, 173);
        auto before = state.snapshot();
        if (n == 512) {
            std::array<bool, 256> shades{};
            for (auto v : before) if ((v & 255) != 0 && (v & 255) != 255) shades[v >> 8] = true;
            if (std::ranges::find(shades, false) != shades.end())
                throw std::runtime_error("Missing state values");
        }
        // Paint across the packed strip seam and check untouched cell states.
        for (auto w : {&ids, &state})
            w->paint(0, 97, Brush{400, 400, 55, MK_LBUTTON | MK_SHIFT});
        auto initial = state.snapshot();
        int r = std::max(1, int(n)*55/width);
        for (UINT i = 0; i < n*n; ++i) {
            int x = int(i%n)-int(n/2), y = int(i/n)-int(n/2);
            if (x*x+y*y > r*r && initial[i] != before[i])
                throw std::runtime_error("Brush changed state outside radius");
        }
        auto expected = initial;
        simulateReference(expected, n, 16);
        for (UINT passes : {0,1,1,1,1,12,240}) {
            ids.simulate(passes);
            state.simulate(passes);
            auto a = ids.snapshot(), b = state.snapshot();
            for (UINT i = 0; i < n*n; ++i)
                if (a[i] != (b[i] & 255)) throw std::runtime_error("8/16 bit ID mismatch");
            if (state.phase == 16 && b != expected)
                throw std::runtime_error("16-bit movement vs scalar mismatch");
        }
        auto finalCells = state.snapshot();
        std::sort(initial.begin(), initial.end());
        std::sort(finalCells.begin(), finalCells.end());
        if (initial != finalCells) throw std::runtime_error("ID and state pairs changed");
    }
    puts("PASS 8/16-bit parity, all 256 states, brush seam, scalar movement and pair conservation");
}

void verifyIds(World& ids, World& generic) {
    constexpr UINT n = 512;
    ids.resize(n);
    generic.resize(n);
    for (UINT scene : {7,9}) {
        generic.paint(scene, 713);
        ids.paint(scene, 713);
        for (UINT steps : {0,1,1,1,1,60,192}) {
            generic.simulate(steps);
            ids.simulate(steps);
            auto a = generic.snapshot(), b = ids.snapshot();
            for (UINT i = 0; i < n*n; ++i)
                if ((materialTable[b[i]] >> 8) != a[i])
                    throw std::runtime_error(std::format("ID parity failed at {},{} step {} expected {} got {}",
                        i%n, i/n, ids.phase, a[i], b[i]));
        }
    }

    // Exercise every ID and check that the complete byte travels with its cell.
    ids.paint(11, 173);
    auto before = ids.snapshot();
    auto expected = before;
    std::array<UINT,256> histogram{};
    for (auto id : before) ++histogram[id];
    if (std::ranges::find(histogram, 0u) != histogram.end())
        throw std::runtime_error("Missing test material");
    simulateReference(expected, n, 16);
    ids.simulate(16);
    if (expected != ids.snapshot()) throw std::runtime_error("ID table vs scalar mismatch");
    ids.simulate(240);
    auto after = ids.snapshot();
    std::sort(before.begin(),before.end());
    std::sort(after.begin(),after.end());
    if (before != after) throw std::runtime_error("ID conservation failed");
    puts("PASS ID vs 4+4 parity, all 256 IDs, scalar movement and conservation");
}

// Replay the dense random-ID workload separately so no atomics enter timings.
UINT64 countRuleReads(World& world) {
    constexpr UINT steps = 16*8;
    std::array<UINT,2*steps> counts{};
    DX12Buffer hits;
    hits.Init(sizeof(counts),true);
    hits.Upload(counts.data(),sizeof(counts));
    DX12Compute probe;
    probe.Init(world.densePrefix + "#define COUNT_RULES 1\n" + shader::packedStep);
    world.paint(11,16*7919);
    UINT n = world.n;
    UINT64 total = 0, reads = 0;
    for (UINT phase=0; phase<steps; ++phase) {
        UINT params[]{n,phase,phase+1,steps};
        probe.Dispatch((n/4+31)/32,n/32,{world.materials},
            {world.cells,world.stateCells,world.temperature,hits},params,sizeof(params));
        total += UINT64(n)*2*(n/2-(phase&1));
        if (phase%8==7) DX12Submit();
    }
    hits.Read(counts.data(),sizeof(counts));
    UINT64 maskChecks = world.filtered() ? 0 : total;
    for (UINT i=0; i<steps; ++i) {
        reads += counts[i];
        maskChecks += counts[i+steps];
    }
    if (reads > maskChecks || maskChecks > total) throw std::runtime_error("Invalid reaction counters");
    printf("Dense replay %s: %llu pairs, %llu mask checks, %llu rule lookups (%.6f%%)\n",
        world.lazyState() ? (world.chemistry == Chemistry::GroupState ? "group" : "local") : world.filtered() ? "filter" : "masked",total,maskChecks,reads,100.0*reads/total);
    return reads;
}

struct Stats { double sim, total, p95; };

Stats benchmark(World& world, UINT size, UINT passes, HWND window = nullptr, UINT scene = 2, bool strokes = false, bool globalWake = false, bool burst = false, const char* label = nullptr) {
    constexpr UINT frames = 120, warmup = 16;
    DX12Timestamps timer;
    timer.Init(3*frames);
    double ms = 1000.0/timer.Frequency();
    world.resize(size);
    for (UINT i = 0; i < warmup + frames; ++i) {
        if (window && i % 4 == 0) {
            pump();
            if (brush.quit || !commands.empty()) {
                DX12WaitIdle();
                return {};
            }
            SetWindowTextW(window, std::format(L"Comparing {}-bit | {} x {} | {}%", world.bits,
                size, size, i*100/(warmup+frames)).c_str());
        }
        // Refresh before each batch so even small worlds stay in motion.
        if (burst || i % 16 == 0) {
            world.paint(scene, i*7919);
            if (!burst && (scene == 13 || scene == 15 || scene == 16 || scene == 18)) world.frame(8);
        }
        UINT base = i >= warmup ? (i-warmup)*3 : 0;
        if (i >= warmup) timer.Write(base);
        if (strokes) {
            world.paint(0, i, Brush{170 + int(i%16)*4, 150, 18, MK_LBUTTON});
            if (globalWake) world.forceWake = 4;
        }
        world.frame(passes);
        if (i >= warmup) timer.Write(base+1);
        world.draw(false);
        DX12Compose();
        if (i >= warmup) timer.Write(base+2);
        DX12Submit();
    }
    timer.Resolve();
    DX12WaitIdle();
    UINT64 ticks[3*frames];
    if (!timer.TryRead(ticks)) throw std::runtime_error("Missing GPU timing");
    std::vector<double> sim, draw, total;
    for (UINT i = 0; i < 3*frames; i += 3) {
        sim.push_back((ticks[i+1]-ticks[i])*ms);
        draw.push_back((ticks[i+2]-ticks[i+1])*ms);
        total.push_back((ticks[i+2]-ticks[i])*ms);
    }
    std::sort(sim.begin(), sim.end());
    std::sort(draw.begin(), draw.end());
    std::sort(total.begin(), total.end());
    auto median = [](auto const& v) { return (v[frames/2-1]+v[frames/2])*0.5; };
    printf("%-7s %4u %5u %10u %7.2f %8.3f %8.3f %8.3f %8.3f\n",
        label ? label : world.dense() ? (world.batchSize == 8 ? "shared8" : world.batchSize == 4 ? "shared4" : world.batchSize == 2 ? "shared2" : "dense") :
        world.localTemp() ? (world.chemistry == Chemistry::LocalTemp ? "equal" : "exact") :
        world.lazyState() ? (world.chemistry == Chemistry::GroupState ? "group" : "local") : world.filtered() ? "filter" : world.masked() ? "masked" : world.reuse() ? "reuse" : world.nibbles() ? "packed" : world.uniformSkip() ? "uniform" : world.hybrid() ? "hybrid" : world.separateHeat() ? (world.heatPasses == 1 ? "split1" : "split2") : world.thermal() ? "heat" : world.chemistry == Chemistry::Classes ? "class32" : world.chemistry == Chemistry::Lookup ? "lookup" : world.chemistry == Chemistry::Enabled ? "react" : world.chemistry == Chemistry::Inert ? "inert" :
        world.layout == Layout::Adaptive ? "auto" : world.layout == Layout::Indirect ? "active" : world.layout == Layout::SkipIdle ? "skip" : world.split() ? "soa" :
        world.bits == 16 ? "aos" : world.fluid == Fluid::Table ? (scene == 11 ? "id256" : "id14") :
        world.fluid == Fluid::Density ? (scene == 9 ? "rank14" : "rank3") :
        scene == 7 ? "oil" : world.fluid == Fluid::Oil ? "oilOn" :
        scene == 5 ? "mixed" : world.fluid == Fluid::Water ? "enabled" : "sand", world.temperature ? 24u : world.bits, size, (size-2)*(size-2)/2,
        size*size*(world.scratch ? 6 : world.temperature ? 3 : world.bits/8)/1048576.0, median(sim), median(draw), median(total), total[frames*95/100-1]);
    fflush(stdout);
    return {median(sim), median(total), total[frames*95/100-1]};
}
// Only the two fused kernels change. The classifier, motion-only and heat-only
// dispatches remain the original uniform-skip implementation.
struct Component {
    const char* label;
    const char* omit;
    DX12Compute dense, tiled;
    void select(World& w) const {
        w.fullStep = dense;
        w.bothStep = tiled;
    }
};
using Components = std::array<Component,6>;

void verifyComponents(World& w, Components& variants) {
    constexpr UINT n = 128, span = n/4;
    w.resize(n);
    std::vector<UINT> ids(n*span,0xffffffffu), heat(n*span), state(n*span);
    // Independent aligned blocks surrounded by walls in each packed strip.
    auto cell = [&](UINT x, UINT id, UINT t, UINT s=0, UINT y=2) {
        ids[y*span+x] = id*0x01010101u;
        heat[y*span+x] = t*0x01010101u;
        state[y*span+x] = s*0x01010101u;
    };
    cell(2,252,100); cell(3,252,0);
    cell(4,229,120);
    cell(6,229,24); cell(7,248,240);
    cell(8,250,255,2);
    cell(10,204,24,77); cell(10,0,24,0,3);
    for (UINT k=0; k<variants.size(); ++k) {
        auto& v = variants[k];
        v.select(w);
        std::vector<UINT> reference;
        for (bool tiled : {false,true}) {
            w.paint(3);
            w.cells.Upload(ids.data(),n*n);
            w.temperature.Upload(heat.data(),n*n);
            w.stateCells.Upload(state.data(),n*n);
            UINT params[]{n,0,1,w.cols*w.rows*2};
            if (tiled) w.simulate(1);
            else v.dense.Dispatch(1,n/32,{w.materials},{w.cells,w.stateCells,w.temperature},params,sizeof(params));
            auto result = w.snapshot();
            auto at = [&](UINT x) { return result[2*n+x]; };
            if ((tiled && result != reference) || (at(2)>>16) != (k==1 ? 100u : 75u)
                || (at(4)&255) != (k==2 ? 229u : 251u) || (at(6)&255) != (k==3 ? 229u : 251u)
                || ((at(8)>>8)&255) != (k==4 ? 2u : 1u) || (at(10)&255) != (k==5 ? 204u : 0u))
                throw std::runtime_error(std::format("Component check failed for {} tiled={}",v.label,tiled));
            reference = std::move(result);
        }
    }
    variants[0].select(w);
    w.release();
    puts("PASS five isolated switches and dense vs fused tile parity");
}

// Replay each dense step on identical inputs. Only the unmodified automatic
// world advances. Copies and the reference step stay outside each timer pair.
void replayComponents(World& w, Components& variants, UINT scene, UINT order) {
    constexpr UINT warmup = 12, samples = 120, count = 6;
    UINT n = w.n;
    DX12Buffer ids,state,heat;
    for (auto b : {&ids,&state,&heat}) b->Init(n*n,true);
    DX12Timestamps timer;
    timer.Init(samples*count*2);
    variants[0].select(w);
    for (UINT i=0; i<warmup+samples; ++i) {
        if (i==0 || i==warmup) {
            w.paint(scene,i ? 16*7919 : 0);
            if (scene==16) w.frame(8);
        }
        UINT params[]{n,w.phase,w.phase+1,w.cols*w.rows*2};
        for (UINT j=0; j<count; ++j) {
            UINT k = (i+j+order)%count;
            ids.CopyFrom(w.cells,n*n);
            state.CopyFrom(w.stateCells,n*n);
            heat.CopyFrom(w.temperature,n*n);
            UINT slot = ((i>=warmup ? i-warmup : 0)*count+k)*2;
            if (i>=warmup) timer.Write(slot);
            variants[k].dense.Dispatch((n/4+31)/32,n/32,{w.materials},{ids,state,heat},params,sizeof(params));
            if (i>=warmup) timer.Write(slot+1);
        }
        w.simulate(1);
        DX12Submit();
    }
    timer.Resolve();
    DX12WaitIdle();
    std::array<UINT64,samples*count*2> ticks{};
    if (!timer.TryRead(ticks.data())) throw std::runtime_error("Missing component timestamps");
    for (UINT k=0; k<count; ++k) {
        std::array<double,samples> times{};
        for (UINT i=0; i<samples; ++i) {
            UINT slot = (i*count+k)*2;
            times[i] = (ticks[slot+1]-ticks[slot])*1000.0/timer.Frequency();
        }
        std::sort(times.begin(),times.end());
        printf("replay %s stepP50=%.6f stepP95=%.6f\n",variants[k].label,
            (times[samples/2-1]+times[samples/2])*0.5,times[samples*95/100-1]);
    }
}

void benchmarkComponents(World& w, UINT n, UINT order) {
    Components variants{{
        {"full","",w.fullStep,w.bothStep},
        {"noCond","OMIT_CONDUCTION",{},{}},
        {"noPhase","OMIT_PHASE",{},{}},
        {"noPair","OMIT_CONTACT",{},{}},
        {"noState","OMIT_STATE",{},{}},
        {"noSwap","OMIT_EXCHANGE",{},{}}
    }};
    for (auto& v : variants) {
        if (!*v.omit) continue;
        auto flag = std::format("#define {} 1\n",v.omit);
        v.dense.Init(w.densePrefix+flag+shader::packedStep);
        v.tiled.Init(w.combinedPrefix+flag+shader::packedStep);
    }
    verifyComponents(w,variants);
    w.resize(n);
    w.bandPercent = 100;
    for (UINT scene : {11,16}) {
        printf("scene=%u band=100\n",scene);
        replayComponents(w,variants,scene,order);
        for (UINT j=0; j<variants.size(); ++j) {
            auto& v = variants[(j+order+(scene==16 ? 3 : 0))%variants.size()];
            v.select(w);
            benchmark(w,n,8,nullptr,scene,false,false,false,v.label);
            w.paint(scene,16*7919);
            if (scene==16) w.frame(8);
            DX12Buffer trace;
            trace.Init(128*8);
            for (UINT i=0; i<128; ++i) {
                w.simulate(1);
                trace.CopyFrom(w.bothArgs,4,i*8);
                trace.CopyFrom(w.fullArgs,4,i*8+4);
                if (i%8==7) DX12Submit();
            }
            std::array<UINT,128*2> counts{};
            trace.Read(counts.data(),sizeof(counts));
            double fused=0;
            for (UINT i=0; i<128; ++i) fused += counts[i*2+1] ? w.cols*w.rows : counts[i*2];
            printf("fused=%.3f%%\n",fused*100/(128*w.cols*w.rows));
        }
    }
    variants[0].select(w);
    w.release();
}

}

namespace {
std::wstring compare(HWND window, World& baseline, World& packed, UINT size, UINT passes) {
    bool state = packed.bits == 16;
    UINT scene = state ? 11 : 2;
    auto a = benchmark(baseline, size, passes, window, scene);
    baseline.release();
    if (!a.total) return {};
    auto b = benchmark(packed, size, passes, window, scene);
    if (!b.total) return {};
    auto results = GetSubMenu(GetMenu(window), 5);
    while (GetMenuItemCount(results)) DeleteMenu(results, 0, MF_BYPOSITION);
    auto row = [&](std::wstring text) { AppendMenuW(results, MF_GRAYED, 0, text.c_str()); };
    row(std::format(L"{} x {}  |  {} passes  |  {}", size, size, passes, state ? L"256 IDs" : L"50% sand"));
    row(L"GPU ms     Sim P50 / Total P50 / Total P95");
    auto report = [&](UINT bits, Stats v) {
        row(std::format(L"{}-bit    {:.3f} / {:.3f} / {:.3f}", bits, v.sim, v.total, v.p95));
    };
    report(baseline.bits, a);
    report(packed.bits, b);
    auto summary = std::format(L"{}-bit {:.3f} ms  |  {}-bit {:.3f} ms  |  Sim {:+.1f}%",
        baseline.bits, a.sim, packed.bits, b.sim, 100*(b.sim/a.sim-1));
    row(std::format(L"Simulation {:+.1f}%    Total {:+.1f}%", 100*(b.sim/a.sim-1), 100*(b.total/a.total-1)));
    return summary;
}

std::wstring compareFluid(HWND window, World& reference, World& candidate, UINT size, UINT passes) {
    bool lookup = candidate.fluid == Fluid::Table;
    bool density = candidate.fluid == Fluid::Density;
    bool oil = candidate.fluid == Fluid::Oil;
    auto base = benchmark(reference, size, passes, window, lookup ? 9 : density ? 7 : oil ? 5 : 2);
    reference.release();
    if (!base.total) return {};
    auto enabled = benchmark(candidate, size, passes, window, lookup ? 9 : density ? 7 : oil ? 5 : 2);
    if (!enabled.total) return {};
    auto mixed = benchmark(candidate, size, passes, window, lookup ? 11 : density ? 9 : oil ? 7 : 5);
    if (!mixed.total) return {};
    auto results = GetSubMenu(GetMenu(window), 5);
    while (GetMenuItemCount(results)) DeleteMenu(results, 0, MF_BYPOSITION);
    auto row = [&](std::wstring text) { AppendMenuW(results, MF_GRAYED, 0, text.c_str()); };
    row(std::format(L"8-bit | {} x {} | {} passes | 50% occupied", size, size, passes));
    row(L"GPU ms     Sim P50 / Total P50 / Total P95");
    auto report = [&](wchar_t const* label, Stats v) {
        row(std::format(L"{}    {:.3f} / {:.3f} / {:.3f}", label, v.sim, v.total, v.p95));
    };
    report(lookup ? L"4+4, 14 ranks" : density ? L"Specialized, 3 materials" : oil ? L"Sand + water" : L"Sand only", base);
    report(lookup ? L"ID lookup, matched input" : density ? L"4+4, 3 materials" : oil ? L"Oil enabled, no oil" : L"Water enabled, dry input", enabled);
    report(lookup ? L"ID lookup, 256 IDs" : density ? L"4+4, 14 materials" : oil ? L"Sand + water + oil" : L"Half sand, half water", mixed);
    auto summary = std::format(L"Simulation cost vs baseline | Same input {:+.1f}% | Mixed {:+.1f}%",
        100*(enabled.sim/base.sim-1), 100*(mixed.sim/base.sim-1));
    row(summary);
    return summary;
}

std::wstring compareLayouts(HWND window, World& aos, World& soa, World& skip, UINT n, UINT passes, UINT scene) {
    std::array<Stats,3> samples{};
    UINT index = 0;
    for (auto w : {&aos, &soa, &skip}) {
        auto v = benchmark(*w, n, passes, window, scene);
        w->release();
        if (!v.total) return {};
        samples[index++] = v;
    }
    auto results = GetSubMenu(GetMenu(window), 5);
    while (GetMenuItemCount(results)) DeleteMenu(results, 0, MF_BYPOSITION);
    auto row = [&](std::wstring text) { AppendMenuW(results, MF_GRAYED, 0, text.c_str()); };
    row(std::format(L"{} x {} | {} passes | {}", n, n, passes, scene == 12 ? L"Active strip" : L"256 IDs"));
    row(L"GPU ms     Sim P50 / Total P50 / Total P95");
    auto report = [&](wchar_t const* name, Stats v) {
        row(std::format(L"{}   {:.3f} / {:.3f} / {:.3f}", name, v.sim, v.total, v.p95));
    };
    report(L"AoS", samples[0]);
    report(L"SoA", samples[1]);
    report(L"SoA skip idle", samples[2]);
    auto summary = std::format(L"Simulation vs AoS | SoA {:+.1f}% | Skip idle {:+.1f}%",
        100*(samples[1].sim/samples[0].sim-1), 100*(samples[2].sim/samples[0].sim-1));
    row(summary);
    return summary;
}

void interactive(HWND window, World& packed, World& baseline, World& wet, World& oily, World& generic, World& ids, World& state, World& soa, World& skip, World& indirect, World& adaptive, World& reactions, World& lookup, World& grouped, World& heat, World& splitHeat, World& hybrid, World& uniform, World& compact, World& shared, World& reuse, World& masked, World& filtered, World& groupState, World& localState, World& localTemp, World& exactTemp, UINT bits, UINT size, UINT passes, UINT limit, bool smoke) {
    if (!bits) bits = 16;
    UINT storage = bits == 16 ? stateId : formatId+bits;
    UINT scene = storage == stateId ? 10 : 1, age = 0;
    bool restart = true, checkedPause = false;
    std::wstring summary;
    auto menu = GetMenu(window);
    DX12Timestamps timer;
    timer.Init(2);
    UINT64 ticks[2];
    double gpuMs = 0;
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    UINT count = 0;
    constexpr UINT script[]{gridId+512, formatId+32, sceneId+2, passesId+8, compareId, formatId+8, sceneId+5, waterCompareId, sceneId+7, oilCompareId, brushId+11, sceneId+9, densityCompareId, paintId+253, sceneId+11, tableCompareId, stateId, stateCompareId, soaId, sceneId+14, 902, lookupId, 902, classId, 902, thermalId, 910, onceId, 911, twiceId, hybridId, uniformId, groupStateId, localStateId, localTempId, exactTempId, maskId, candidateId, reuseId, nibbleId, sharedId, sharedId+1, sharedId+2, 902, sceneId+14, paintId+253, sceneId+12, indirectId, adaptiveId, sparseId, soaCompareId};
    if (smoke) limit = UINT(std::size(script))+2;
    for (UINT frame = 0; !limit || frame < limit; ++frame) {
        if (smoke) {
            if (frame < std::size(script)) SendMessageW(window, WM_COMMAND, script[frame], 0);
        }
        pump();
        if (brush.quit) break;
        if (!limit && IsIconic(window)) { WaitMessage(); continue; }
        bool updateMenu = restart || !commands.empty() || brush.clear || checkedPause != brush.pause;
        UINT measure = 0;
        for (UINT cmd : commands) {
            if (cmd == compareId || cmd == waterCompareId || cmd == oilCompareId || cmd == densityCompareId || cmd == tableCompareId || cmd == stateCompareId || cmd == soaCompareId) measure = cmd;
            else if (cmd == pauseId) brush.pause = !brush.pause;
            else if (cmd == stepId) brush.single = true;
            else if (cmd == resetId) brush.reset = true;
            else if (cmd >= gridId) { size = cmd-gridId; restart = true; }
            else if (cmd == 910 || cmd == 911) {
                localTemp.heatBrush = exactTemp.heatBrush = groupState.heatBrush = localState.heatBrush = filtered.heatBrush = masked.heatBrush = reuse.heatBrush = shared.heatBrush = compact.heatBrush = uniform.heatBrush = hybrid.heatBrush = splitHeat.heatBrush = heat.heatBrush = cmd-909;
                if (storage < thermalId) { storage = thermalId; bits = 16; restart = true; }
            }
            else if (cmd >= 900) {
                constexpr UINT idsByTool[]{248,249,250,251,252,229,40,204};
                localTemp.heatBrush = exactTemp.heatBrush = groupState.heatBrush = localState.heatBrush = filtered.heatBrush = masked.heatBrush = reuse.heatBrush = shared.heatBrush = compact.heatBrush = uniform.heatBrush = hybrid.heatBrush = splitHeat.heatBrush = heat.heatBrush = 0;
                localTemp.brushMaterial = exactTemp.brushMaterial = groupState.brushMaterial = localState.brushMaterial = filtered.brushMaterial = masked.brushMaterial = reuse.brushMaterial = shared.brushMaterial = compact.brushMaterial = uniform.brushMaterial = hybrid.brushMaterial = splitHeat.brushMaterial = heat.brushMaterial = grouped.brushMaterial = lookup.brushMaterial = reactions.brushMaterial = idsByTool[cmd-900];
                if (storage != reactionId && storage != lookupId && storage != classId && storage < thermalId) { storage = reactionId; bits = 16; restart = true; }
            }
            else if (cmd >= paintId) {
                localTemp.heatBrush = exactTemp.heatBrush = groupState.heatBrush = localState.heatBrush = filtered.heatBrush = masked.heatBrush = reuse.heatBrush = shared.heatBrush = compact.heatBrush = uniform.heatBrush = hybrid.heatBrush = splitHeat.heatBrush = heat.heatBrush = 0;
                localTemp.brushMaterial = exactTemp.brushMaterial = groupState.brushMaterial = localState.brushMaterial = filtered.brushMaterial = masked.brushMaterial = reuse.brushMaterial = shared.brushMaterial = compact.brushMaterial = uniform.brushMaterial = hybrid.brushMaterial = splitHeat.brushMaterial = heat.brushMaterial = grouped.brushMaterial = lookup.brushMaterial = reactions.brushMaterial = adaptive.brushMaterial = indirect.brushMaterial = skip.brushMaterial = soa.brushMaterial = state.brushMaterial = ids.brushMaterial = cmd-paintId;
                if (storage < tableId) { storage = tableId; bits = 8; restart = true; }
            }
            else if (cmd >= brushId) {
                generic.brushRank = cmd-brushId;
                if (scene >= 10) scene = scene == 10 ? 8 : 9;
                if (storage != densityId) { storage = densityId; bits = 8; restart = true; }
            }
            else if (cmd >= passesId) passes = cmd-passesId;
            else if (cmd >= formatId) {
                storage = cmd;
                if (storage >= sharedId && storage <= sharedId+2) {
                    shared.batchSize = 2u << (storage-sharedId);
                    passes = std::max(passes,shared.batchSize);
                }
                if (storage == onceId || storage == twiceId) splitHeat.heatPasses = storage == onceId ? 1 : 2;
                if (scene == 14 && storage != reactionId && storage != lookupId && storage != classId && storage < thermalId) scene = 3;
                bits = cmd >= stateId ? 16 : cmd == formatId+32 ? 32 : 8;
                if (storage < tableId && scene >= 10) scene = scene == 10 ? 8 : 9;
                if (storage < densityId && scene >= 8) scene -= 2;
                if (storage < oilId && scene >= 6) scene -= 2;
                if (storage < waterId && scene >= 4) scene = scene == 5 ? 2 : 1;
                restart = true;
            }
            else if (cmd >= sceneId) {
                scene = cmd-sceneId;
                if (scene == 14 && storage != lookupId && storage != classId && storage < thermalId) { storage = reactionId; bits = 16; }
                if (scene >= 10 && storage < tableId) { storage = tableId; bits = 8; }
                else if (scene >= 4 && storage < tableId) {
                    if (scene >= 8) storage = densityId;
                    else if (storage != densityId) storage = scene >= 6 ? oilId : waterId;
                    bits = 8;
                }
                restart = true;
            }
        }
        commands.clear();
        if (measure) {
            DX12WaitIdle();
            packed.release();
            baseline.release();
            wet.release();
            oily.release();
            generic.release();
            ids.release();
            state.release();
            soa.release();
            skip.release();
            indirect.release();
            adaptive.release();
            reactions.release();
            lookup.release();
            grouped.release();
            shared.release();
            localTemp.release();
            exactTemp.release();
            groupState.release();
            localState.release();
            filtered.release();
            masked.release();
            reuse.release();
            compact.release();
            uniform.release();
            hybrid.release();
            splitHeat.release();
            heat.release();
            if (measure == soaCompareId)
                summary = compareLayouts(window, state, soa, skip, size, passes, scene == 12 ? 12 : 11);
            else if (measure == stateCompareId) summary = compare(window, ids, state, size, passes);
            else if (measure == tableCompareId) summary = compareFluid(window, generic, ids, size, passes);
            else if (measure == densityCompareId) summary = compareFluid(window, oily, generic, size, passes);
            else if (measure == oilCompareId) summary = compareFluid(window, wet, oily, size, passes);
            else if (measure == waterCompareId) summary = compareFluid(window, packed, wet, size, passes);
            else summary = compare(window, baseline, packed, size, passes);
            if (brush.quit) break;
            restart = true;
        }
        if (brush.clear) scene = 3;
        if (brush.clear || brush.reset) restart = true;
        brush.reset = brush.clear = false;
        auto& world = storage == localTempId ? localTemp : storage == exactTempId ? exactTemp : storage == groupStateId ? groupState : storage == localStateId ? localState : storage == candidateId ? filtered : storage == maskId ? masked : storage == reuseId ? reuse : storage >= sharedId ? shared : storage == nibbleId ? compact : storage == uniformId ? uniform : storage == hybridId ? hybrid : storage >= onceId ? splitHeat : storage == thermalId ? heat : storage == classId ? grouped : storage == lookupId ? lookup : storage == reactionId ? reactions : storage == adaptiveId ? adaptive : storage == indirectId ? indirect : storage == sparseId ? skip : storage == soaId ? soa : storage == stateId ? state : storage == tableId ? ids : storage == densityId ? generic : storage == oilId ? oily : storage == waterId ? wet : bits == 8 ? packed : baseline;
        if (restart) {
            for (auto* other : {&localTemp, &exactTemp, &groupState, &localState, &filtered, &masked, &reuse, &shared, &compact, &uniform, &hybrid, &splitHeat, &heat, &grouped, &lookup, &reactions, &adaptive, &indirect, &skip, &soa, &state, &ids, &generic, &oily, &wet, &packed, &baseline}) if (other != &world) other->release();
            world.resize(size);
            world.paint(scene);
            age = count = 0;
            start = Clock::now();
            restart = false;
            if (!measure) summary.clear();
            SetWindowTextW(window, summary.empty() ? L"GPU Sand | VSync off" : summary.c_str());
        }
        if (updateMenu) {
            checkedPause = brush.pause;
            CheckMenuRadioItem(GetSubMenu(menu,0), sceneId+1, sceneId+14, sceneId+scene, MF_BYCOMMAND);
            CheckMenuRadioItem(GetSubMenu(menu,1), formatId+8, exactTempId, storage, MF_BYCOMMAND);
            CheckMenuRadioItem(GetSubMenu(menu,2), gridId+32, gridId+16384, gridId+size, MF_BYCOMMAND);
            CheckMenuRadioItem(GetSubMenu(menu,3), passesId+1, passesId+32, passesId+passes, MF_BYCOMMAND);
            CheckMenuRadioItem(GetSubMenu(menu,6), brushId+1, brushId+14, brushId+generic.brushRank, MF_BYCOMMAND);
            auto choices = GetSubMenu(menu,7);
            for (int i = 0; i < 256; ++i)
                CheckMenuItem(GetSubMenu(choices, i/16), paintId+i,
                    MF_BYCOMMAND | (i == (storage >= reactionId ? reactions.brushMaterial : ids.brushMaterial) ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(menu, pauseId, MF_BYCOMMAND | (brush.pause ? MF_CHECKED : MF_UNCHECKED));
        }
        bool advance = !brush.pause || brush.single;
        if (advance && (scene == 2 || scene == 5 || scene == 7 || scene == 9 || scene == 11 || scene == 12) && age && age % 16 == 0) world.paint(scene, age*7919);
        if (brush.buttons) world.paint(0, frame);
        bool sample = frame % 8 == 0;
        if (sample && timer.TryRead(ticks)) gpuMs = (ticks[1]-ticks[0])*1000.0/timer.Frequency();
        if (sample) timer.Write(0);
        if (advance) { world.frame(passes); ++age; }
        brush.single = false;
        if (sample) timer.Write(1);
        world.draw(true);
        if (sample) timer.Resolve();
        DX12Present();
        ++count;
        auto now = Clock::now();
        double elapsed = std::chrono::duration<double>(now-start).count();
        if (elapsed >= (summary.empty() ? 0.5 : 4.0)) {
            summary.clear();
            auto title = std::format(L"{}-bit{} | {} x {} | {} passes | {:.1f} FPS | CS {:.3f} ms | {}",
                storage >= sharedId ? 24u : bits, storage == localTempId ? L" Local temperature skip" : storage == exactTempId ? L" Selective heat writes" : storage == groupStateId ? L" Group State skip" : storage == localStateId ? L" Local State skip" : storage == candidateId ? L" Filtered masks" : storage == maskId ? L" Reaction masks" : storage == reuseId ? L" Single material lookup" : storage == sharedId ? L" Shared x2" : storage == sharedId+1 ? L" Shared x4" : storage == sharedId+2 ? L" Shared x8" : storage == nibbleId ? L" ID8 + state4 + heat4" : storage == uniformId ? L" Skip uniform" : storage == hybridId ? L" Auto tiles" : storage == onceId ? L" Heat x1" : storage == twiceId ? L" Heat x2" : storage == thermalId ? L" + 8-bit heat" : storage == classId ? L" 32 classes" : storage == lookupId ? L" Reaction table" : storage == reactionId ? L" Reactions" : storage == adaptiveId ? L" GPU adaptive" : storage == indirectId ? L" Active tiles" : storage == sparseId ? L" SoA skip" : storage == soaId ? L" SoA" : storage == stateId ? L" AoS" : storage == tableId ? L" ID lookup" : storage == densityId ? L" 4+4" : storage == oilId ? L" | Shift: water, Ctrl: oil" : storage == waterId ? L" + Water (Shift+LMB)" : L"", size, size, passes, count/elapsed, gpuMs, brush.pause ? L"Paused" : L"Running");
            SetWindowTextW(window, title.c_str());
            start = now;
            count = 0;
        }
    }
    DX12WaitIdle();
    if (smoke) {
        if (!(GetMenuState(menu, sparseId, MF_BYCOMMAND) & MF_CHECKED) ||
            bits != 16 || size != 512 || passes != 8 || scene != 12 || storage != sparseId || ids.brushMaterial != 253 || generic.brushRank != 11 ||
            GetMenuItemCount(GetSubMenu(menu, 5)) != 6 || DX12GetOutputInfo().vsync)
            throw std::runtime_error("Menu smoke failed");
        puts("PASS menu switching, comparison and VSync off");
    }
}

UINT number(char const* arg, UINT high) {
    char* end;
    auto v = strtoul(arg, &end, 10);
    if (*end || !v || v > high) throw std::runtime_error("Value out of range");
    return UINT(v);
}

int run(int argc, char** argv) {
    bool tempBench = false, lazyBench = false, componentBench = false, maskBench = false, reuseBench = false, sharedBench = false, nibbleBench = false, uniformBench = false, hybridBench = false, splitBench = false, thermalBench = false, classBench = false, lookupBench = false, reactionBench = false, layoutBench = false, activeBench = false;
    UINT order = 0;
    bool bench = false, smoke = false, waterBench = false, oilBench = false, densityBench = false, idBench = false, stateBench = false;
    UINT size = 0, passes = 4, limit = 0, bits = 0;
    for (int i = 1; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--bench") bench = true;
        else if (arg == "--order" && i+1 < argc) order = number(argv[++i], 6)-1;
        else if (arg == "--local-temp-bench") bench = tempBench = uniformBench = hybridBench = splitBench = true;
        else if (arg == "--lazy-state-bench") bench = lazyBench = uniformBench = hybridBench = splitBench = true;
        else if (arg == "--component-bench") bench = componentBench = true;
        else if (arg == "--mask-bench") bench = maskBench = uniformBench = hybridBench = splitBench = true;
        else if (arg == "--reuse-bench") bench = reuseBench = uniformBench = hybridBench = splitBench = true;
        else if (arg == "--shared-bench") bench = sharedBench = true;
        else if (arg == "--nibble-bench") bench = nibbleBench = uniformBench = hybridBench = splitBench = true;
        else if (arg == "--uniform-bench") bench = uniformBench = hybridBench = splitBench = true;
        else if (arg == "--hybrid-bench") bench = hybridBench = splitBench = true;
        else if (arg == "--split-heat-bench") bench = splitBench = true;
        else if (arg == "--thermal-bench") bench = thermalBench = true;
        else if (arg == "--reaction-class-bench") bench = reactionBench = lookupBench = classBench = true;
        else if (arg == "--reaction-table-bench") bench = reactionBench = lookupBench = true;
        else if (arg == "--reaction-bench") bench = reactionBench = true;
        else if (arg == "--active-bench") bench = activeBench = true;
        else if (arg == "--layout-bench") bench = layoutBench = true;
        else if (arg == "--state-bench") bench = stateBench = true;
        else if (arg == "--id-bench") bench = idBench = true;
        else if (arg == "--density-bench") bench = densityBench = true;
        else if (arg == "--oil-bench") bench = oilBench = true;
        else if (arg == "--water-bench") bench = waterBench = true;
        else if (arg == "--menu-smoke") smoke = true;
        else if (arg == "--bits" && i+1 < argc) {
            bits = number(argv[++i], 32);
            if (bits != 8 && bits != 16 && bits != 32) throw std::runtime_error("Expected 8, 16 or 32 bits");
        }
        else if (arg == "--size" && i+1 < argc) size = number(argv[++i], 16384);
        else if (arg == "--passes" && i+1 < argc) passes = number(argv[++i], 32);
        else if (arg == "--frames" && i+1 < argc) limit = number(argv[++i], 1000000);
        else throw std::runtime_error("Expected benchmark arguments");
    }
    if (componentBench || splitBench || sharedBench) passes = 8;
    if (size % 32) throw std::runtime_error("Size must be a multiple of 32");
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = WindowProc;
    wc.lpszClassName = L"PureGpuSand";
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    RegisterClassW(&wc);
    DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rect{0,0,width,width};
    HMENU menu = bench ? nullptr : makeMenu(size, passes);
    AdjustWindowRect(&rect, style, !bench);
    auto window = CreateWindowW(wc.lpszClassName, L"GPU Sand", style, CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right-rect.left, rect.bottom-rect.top, nullptr, menu, wc.hInstance, nullptr);
    if (!window || !DX12Init(window, width, width, {DX12OutputMode::SDR, false}))
        throw std::runtime_error("DX12 initialization failed");
    DXGI_ADAPTER_DESC1 adapter{};
    DX12GetAdapter()->GetDesc1(&adapter);
    printf("GPU: %ls, %llu MiB dedicated\n", adapter.Description, adapter.DedicatedVideoMemory >> 20);
    World packed(8), baseline(32), wet(8, Fluid::Water), oily(8, Fluid::Oil), generic(8, Fluid::Density), ids(8, Fluid::Table), state(16, Fluid::Table);
    World soa(16, Fluid::Table, Layout::Separate), skip(16, Fluid::Table, Layout::SkipIdle), indirect(16, Fluid::Table, Layout::Indirect);
    World adaptive(16, Fluid::Table, Layout::Adaptive);
    World heat(16, Fluid::Table, Layout::Adaptive, Chemistry::Thermal);
    World shared(16, Fluid::Table, Layout::SkipIdle, Chemistry::Thermal);
    World compact(16, Fluid::Table, Layout::Adaptive, Chemistry::Nibbles);
    World localTemp(16, Fluid::Table, Layout::Adaptive, Chemistry::LocalTemp);
    World exactTemp(16, Fluid::Table, Layout::Adaptive, Chemistry::ExactTemp);
    World groupState(16, Fluid::Table, Layout::Adaptive, Chemistry::GroupState);
    World localState(16, Fluid::Table, Layout::Adaptive, Chemistry::LocalState);
    World filtered(16, Fluid::Table, Layout::Adaptive, Chemistry::Candidates);
    World masked(16, Fluid::Table, Layout::Adaptive, Chemistry::Mask);
    World reuse(16, Fluid::Table, Layout::Adaptive, Chemistry::Reuse);
    World uniform(16, Fluid::Table, Layout::Adaptive, Chemistry::Uniform);
    World hybrid(16, Fluid::Table, Layout::Adaptive, Chemistry::Hybrid);
    World splitHeat(16, Fluid::Table, Layout::Adaptive, Chemistry::SplitHeat);
    World grouped(16, Fluid::Table, Layout::Adaptive, Chemistry::Classes);
    World lookup(16, Fluid::Table, Layout::Adaptive, Chemistry::Lookup);
    World reactions(16, Fluid::Table, Layout::Adaptive, Chemistry::Enabled);
    if (bench) {
        packed.verify();
        baseline.verify();
        compareCells(packed, baseline);
        verifyWater(wet, packed);
        verifyOil(oily, wet);
        verifyDensity(generic, oily);
        verifyIds(ids, generic);
        verifyState(ids, state);
        verifyState(ids, soa);
        verifyState(ids, skip);
        verifyState(ids, indirect);
        verifyReactions(reactions, lookup, grouped);
        verifyHeat(heat);
        verifySplitHeat(splitHeat);
        verifyHybrid(hybrid, heat);
        verifyUniform(uniform, hybrid);
        if (tempBench) {
            verifyUniform(localTemp,localState);
            verifyUniform(exactTemp,localState);
            verifyLocalHeat(localState,localTemp,exactTemp);
        }
        if (lazyBench) verifyLazyState(uniform,groupState,localState);
        if (maskBench) {
            verifyUniform(masked, uniform);
            verifyUniform(filtered, uniform);
            // Exercise every ordered ID pair, including bit 31 and asymmetric products.
            constexpr UINT side = 512;
            std::vector<UINT> pairs(side*side/4);
            for (UINT y=0; y<side; ++y)
                for (UINT x=0; x<side; ++x)
                    pairs[y*(side/4)+x%(side/4)] |= ((x&1) ? x/2 : y/2) << (8*(x/(side/4)));
            for (World* w : {&uniform,&masked,&filtered}) {
                w->resize(side);
                w->paint(3);
                w->cells.Upload(pairs.data(),side*side);
                w->simulate(1);
                if (w != &uniform && w->snapshot() != uniform.snapshot())
                    throw std::runtime_error("Masked ordered pair mismatch");
            }
            for (World* w : {&uniform,&masked,&filtered}) w->release();
            puts("PASS reaction masks on all 65536 ordered pairs");
            puts("PASS reaction masks vs uniform skip ID, state and temperature");
        }
        if (reuseBench) {
            verifyUniform(reuse, uniform);
            puts("PASS single lookup vs uniform skip ID, state and temperature");
        }
        verifyNibbles(compact, uniform);
        if (sharedBench) {
            for (UINT side : {128, 800, 1024}) {
                shared.resize(side);
                for (UINT scene : {11,16}) {
                    shared.batchSize = 1;
                    shared.paint(scene,7919);
                    shared.simulate(8);
                    auto first = shared.snapshot();
                    shared.simulate(10);
                    auto ref = shared.snapshot();
                    for (UINT batch : {2,4,8}) {
                        shared.paint(scene,7919);
                        shared.batchSize = batch;
                        shared.simulate(8);
                        if (shared.snapshot() != first) throw std::runtime_error("Shared first frame mismatch");
                        shared.simulate(1);
                        shared.simulate(9);
                        if (shared.snapshot() != ref) throw std::runtime_error(std::format(
                            "Shared mismatch at size {}, scene {}, batch {}",side,scene,batch));
                    }
                }
                shared.release();
            }
            puts("PASS groupshared 2/4/8 vs dense ID, state and temperature including seams and partial groups");
        }
        for (auto w : {&skip, &indirect, &adaptive}) {
            w->resize(800);
            w->paint(3);
            w->simulate(8);
        }
        UINT count;
        indirect.indirectArgs.Read(&count, sizeof(count));
        if (count) throw std::runtime_error("Empty tiles did not sleep");
        for (auto w : {&skip, &indirect, &adaptive}) {
            w->paint(0, 43, Brush{200, 63, 12, MK_LBUTTON});
            w->simulate(1);
            if (w->tiled()) {
                w->indirectArgs.Read(&count, sizeof(count));
                if (!count || count >= w->cols*w->rows) throw std::runtime_error("Brush wake not local");
            }
            w->simulate(255);
        }
        if (skip.snapshot() != indirect.snapshot() || skip.snapshot() != adaptive.snapshot()) throw std::runtime_error("Tile wake mismatch");
        puts("PASS empty indirect dispatch, brush wake and propagation");
        for (UINT scene : {6, 10, 11, 12, 13}) {
            for (auto w : {&state, &soa, &skip, &indirect, &adaptive}) {
                w->resize(800);
                w->bandPercent = 10;
                w->paint(scene, 7919);
            }
            for (UINT steps : {0,1,1,1,1,12,240}) {
                for (auto w : {&state, &soa, &skip, &indirect, &adaptive}) w->simulate(steps);
                auto ref = state.snapshot();
                if (ref != soa.snapshot() || ref != skip.snapshot() || ref != indirect.snapshot() || ref != adaptive.snapshot())
                    throw std::runtime_error("State layout mismatch");
            }
        }
        for (auto w : {&skip, &adaptive}) {
            w->paint(11, 103);
            w->simulate(8);
        }
        adaptive.fullArgs.Read(&count, sizeof(count));
        if (count != adaptive.cols) throw std::runtime_error("Dense path not selected");
        for (auto w : {&skip, &adaptive}) {
            w->paint(0, 0, Brush{400, 400, 600, MK_RBUTTON});
            w->simulate(72);
        }
        adaptive.fullArgs.Read(&count, sizeof(count));
        if (count) throw std::runtime_error("Dense path did not exit");
        adaptive.indirectArgs.Read(&count, sizeof(count));
        if (count || skip.snapshot() != adaptive.snapshot()) throw std::runtime_error("Dense recovery mismatch");
        puts("PASS GPU dense entry, return to sleep and parity after erase");
        puts("PASS AoS and all SoA paths match per cell through 256 passes");
        printf("GPU ms | %u passes | 800x800 SDR | 120 frames | no Present\n", passes);
        puts("case    bits  side   occupied     MiB   simP50  drawP50 totalP50 totalP95");
        auto test = [&](UINT n) {
            if (componentBench) {
                benchmarkComponents(uniform,n,order);
                return;
            }
            if (sharedBench) {
                constexpr UINT variants[]{0,1,2,4,8};
                for (UINT scene : {11,16,15}) {
                    printf("scene=%u band=100\n",scene);
                    for (UINT i=0; i<5; ++i) {
                        UINT batch = variants[(i+order)%5];
                        auto& w = batch ? shared : uniform;
                        w.batchSize = std::max(batch,1u);
                        benchmark(w,n,passes,nullptr,scene);
                        w.release();
                    }
                }
                return;
            }
            if (splitBench) {
                struct Case { UINT scene, band; };
                constexpr Case cases[]{{18,100},{18,10},{11,100},{15,0},{16,10},{16,100},{15,100}};
                for (UINT k = 0; k < std::size(cases); ++k) {
                    auto [scene, band] = cases[(k+order*2)%std::size(cases)];
                    if (!hybridBench && scene == 15 && band == 100) continue;
                    printf("scene=%u band=%u\n", scene, band);
                    for (UINT j = 0; j < (uniformBench && !maskBench && !lazyBench && !tempBench ? 2u : 3u); ++j) {
                        UINT variant = (j+order+k)%3;
                        auto& w = tempBench ? (variant == 0 ? localState : variant == 1 ? localTemp : exactTemp) :
                            lazyBench ? (variant == 0 ? uniform : variant == 1 ? groupState : localState) :
                            maskBench ? (variant == 0 ? uniform : variant == 1 ? masked : filtered) :
                            reuseBench ? ((j+order)%2 ? reuse : uniform) :
                            nibbleBench ? ((j+order)%2 ? compact : uniform) :
                            uniformBench ? ((j+order)%2 ? uniform : hybrid) :
                            hybridBench && variant == 2 ? hybrid : variant ? splitHeat : heat;
                        w.heatPasses = variant;
                        w.bandPercent = band;
                        benchmark(w,n,passes,nullptr,scene);
                        w.paint(scene,16*7919);
                        if (scene != 11) w.frame(8);
                        if (w.hybrid()) {
                            DX12Buffer trace;
                            trace.Init(16*passes*20);
                            for (UINT i = 0; i < 16*passes; ++i) {
                                w.simulate(1);
                                trace.CopyFrom(w.indirectArgs,4,i*20);
                                trace.CopyFrom(w.heatArgs,4,i*20+4);
                                trace.CopyFrom(w.bothArgs,4,i*20+8);
                                trace.CopyFrom(w.fullArgs,4,i*20+12);
                                if (w.uniformSkip()) trace.CopyFrom(w.indirectArgs,4,i*20+16,12);
                            }
                            std::vector<UINT> samples(16*passes*5);
                            trace.Read(samples.data(),UINT(samples.size()*4));
                            double move = 0, hot = 0, both = 0, skipped = 0;
                            for (UINT i = 0; i < samples.size(); i += 5) {
                                if (w.uniformSkip()) skipped += samples[i+4];
                                UINT fused = samples[i+3] ? w.cols*w.rows : samples[i+2];
                                if (samples[i]+samples[i+1]+fused > w.cols*w.rows)
                                    throw std::runtime_error("Overlapping dispatch counts");
                                move += samples[i];
                                hot += samples[i+1];
                                both += fused;
                            }
                            double scale = 100.0/(16*passes*w.cols*w.rows);
                            printf("motionOnly=%.3f heatOnly=%.3f fused=%.3f skipped=%.3f\n",scale*move,scale*hot,scale*both,scale*skipped);
                            w.release();
                            continue;
                        }
                        UINT stride = 2*passes+variant;
                        DX12Buffer trace;
                        trace.Init(16*stride*4);
                        for (UINT f = 0; f < 16; ++f) w.frame(passes,&trace,f*stride*4);
                        std::vector<UINT> samples(16*stride);
                        trace.Read(samples.data(),16*stride*4);
                        UINT i = 0;
                        double motion = 0, conduction = 0, tailMotion = 0, tailHeat = 0;
                        for (UINT f = 0; f < 16; ++f) {
                            if (f == 8) { tailMotion = motion; tailHeat = conduction; }
                            for (UINT m = 0; m < passes; ++m) {
                                motion += samples[i+1] ? w.cols*w.rows : samples[i];
                                i += 2;
                                if (variant && (m+1)%(passes/variant) == 0) conduction += samples[i++];
                            }
                        }
                        double scale = 100.0/(16*w.cols*w.rows);
                        double tail = 2*scale*(motion-tailMotion)/passes;
                        printf("motion=%.3f heat=%.3f tailMotion=%.3f tailHeat=%.3f\n",
                            scale*motion/passes,variant ? scale*conduction/variant : scale*motion/passes,
                            tail,variant ? 2*scale*(conduction-tailHeat)/variant : tail);
                        w.release();
                    }
                }
                if (tempBench) {
                    for (auto w : {&localTemp,&exactTemp}) measureLocalHeat(*w,n);
                }
                if (lazyBench) measureStateCoverage(n);
                if (maskBench) {
                    masked.resize(n);
                    UINT64 expected = countRuleReads(masked);
                    masked.release();
                    filtered.resize(n);
                    if (expected != countRuleReads(filtered)) throw std::runtime_error("Reaction count mismatch");
                    filtered.release();
                }
                return;
            }
            if (thermalBench) {
                struct Case { UINT scene, band; };
                constexpr Case cases[]{{15,0},{15,10},{15,100},{16,10},{16,50},{16,100},{18,10},{18,100},{11,100}};
                for (UINT k = 0; k < std::size(cases); ++k) {
                    auto [scene, band] = cases[(k+order*2)%std::size(cases)];
                    printf("scene=%u band=%u\n", scene, band);
                    for (UINT j = 0; j < 2; ++j) {
                        auto& w = (order+j)%2 ? heat : grouped;
                        w.bandPercent = band;
                        benchmark(w, n, passes, nullptr, scene);
                        // Replay the first timed interval without perturbing timestamp queries.
                        w.paint(scene, 16*7919);
                        if (scene != 11) w.simulate(8);
                        UINT steps = passes*16;
                        DX12Buffer counts;
                        counts.Init(steps*8);
                        for (UINT i = 0; i < steps; ++i) {
                            w.simulate(1);
                            counts.CopyFrom(w.indirectArgs, 4, i*8);
                            counts.CopyFrom(w.fullArgs, 4, i*8+4);
                        }
                        std::vector<UINT> samples(steps*2);
                        counts.Read(samples.data(), steps*8);
                        double scheduled = 0, dense = 0;
                        for (UINT i = 0; i < steps; ++i) {
                            bool full = samples[2*i+1] != 0;
                            dense += full;
                            scheduled += full ? w.cols*w.rows : samples[2*i];
                        }
                        printf("scheduled=%.3f dense=%.3f\n",100*scheduled/(steps*w.cols*w.rows),100*dense/steps);
                        w.release();
                    }
                }
                return;
            }
            if (reactionBench) {
                World inert(16, Fluid::Table, Layout::Adaptive, Chemistry::Inert);
                for (UINT workload : {15,16,17,11}) {
                    if (workload == 11 && !lookupBench) continue;
                    bool burst = workload == 17;
                    UINT scene = burst ? 16 : workload;
                    constexpr UINT bands[]{0,10,50,100};
                    for (UINT k = 0; k < std::size(bands); ++k) {
                        UINT pct = bands[(k+order)%std::size(bands)];
                        if ((burst || workload == 11) && pct != 100) continue;
                        printf("workload=%s band=%u%%\n", workload == 11 ? "id256" : burst ? "burst" : scene == 15 ? "ordinary" : "reactive", pct);
                        World* variants[]{classBench ? &lookup : lookupBench ? &reactions : &inert,
                                          classBench ? &grouped : lookupBench ? &lookup : &reactions};
                        for (UINT j = 0; j < 2; ++j) {
                            auto& w = *variants[(order+j)%2];
                            w.bandPercent = pct;
                            benchmark(w, n, passes, nullptr, scene, false, false, burst);
                            w.release();
                        }
                    }
                }
                return;
            }
            if (activeBench) {
                constexpr UINT bands[]{0,1,5,10,25,50,75,85,90,100};
                for (UINT k = 0; k < std::size(bands); ++k) {
                    UINT pct = bands[(k+order*3)%std::size(bands)];
                    printf("band=%u%%\n", pct);
                    World* variants[]{&skip, &indirect, &adaptive};
                    for (UINT j = 0; j < 3; ++j) {
                        auto& w = *variants[(order+k+j)%3];
                        w.bandPercent = pct;
                        benchmark(w, n, passes, nullptr, 13);
                        if (w.tiled()) {
                            // Replay one refresh interval outside the timing queries.
                            DX12Buffer counts;
                            counts.Init(16*passes*4);
                            w.paint(13, 16*7919);
                            w.simulate(8);
                            for (UINT i = 0; i < 16*passes; ++i) {
                                w.simulate(1);
                                counts.CopyFrom(w.fullArgs ? w.fullArgs : w.indirectArgs, 4, i*4);
                            }
                            std::vector<UINT> samples(16*passes);
                            counts.Read(samples.data(), UINT(samples.size()*4));
                            double sum = 0;
                            for (auto value : samples) {
                                if (value > w.cols*w.rows) throw std::runtime_error("Tile count overflow");
                                sum += value;
                            }
                            if (w.fullArgs) printf("dense=%.3f%%\n", 100*sum/samples.size()/w.cols);
                            else printf("scheduled=%.3f%% tiles=%u\n", 100*sum/samples.size()/(w.cols*w.rows), w.cols*w.rows);
                        }
                        w.release();
                    }
                }
                for (UINT j = 0; j < 4; ++j) {
                    UINT variant = (order+j)%4;
                    auto& w = variant == 0 ? skip : variant == 3 ? adaptive : indirect;
                    printf("brush=%s\n", variant == 0 ? "skip" : variant == 1 ? "global" : variant == 2 ? "tiles" : "local");
                    w.bandPercent = 0;
                    benchmark(w, n, passes, nullptr, 13, true, variant == 1);
                    w.release();
                }
                return;
            }
            if (layoutBench) {
                World* layouts[]{&state, &soa, &skip};
                for (UINT mode : {11,12}) {
                    printf("workload=%s\n", mode == 11 ? "mixed" : "strip");
                    for (UINT k = 0; k < 3; ++k) {
                        auto w = layouts[(order+k)%3];
                        benchmark(*w, n, passes, nullptr, mode);
                        w->release();
                    }
                }
                return;
            }
            if (stateBench || bits == 16) {
                benchmark(ids, n, passes, nullptr, 11);
                ids.release();
                benchmark(state, n, passes, nullptr, 11);
                state.release();
                return;
            }
            if (idBench) {
                benchmark(generic, n, passes, nullptr, 9);
                generic.release();
                benchmark(ids, n, passes, nullptr, 9);
                benchmark(ids, n, passes, nullptr, 11);
                ids.release();
                return;
            }
            if (densityBench) {
                benchmark(oily, n, passes, nullptr, 7);
                oily.release();
                benchmark(generic, n, passes, nullptr, 7);
                benchmark(generic, n, passes, nullptr, 9);
                generic.release();
                return;
            }
            if (oilBench) {
                benchmark(wet, n, passes, nullptr, 5);
                wet.release();
                benchmark(oily, n, passes, nullptr, 5);
                benchmark(oily, n, passes, nullptr, 7);
                oily.release();
                return;
            }
            if (waterBench) {
                benchmark(packed, n, passes);
                packed.release();
                benchmark(wet, n, passes);
                benchmark(wet, n, passes, nullptr, 5);
                wet.release();
                return;
            }
            if (bits != 8) {
                benchmark(baseline, n, passes);
                baseline.release();
            }
            if (bits != 32) {
                benchmark(packed, n, passes);
                packed.release();
            }
        };
        if ((componentBench || sharedBench || splitBench || thermalBench || reactionBench || activeBench) && !size) size = 8192;
        if (size) test(size);
        else for (UINT n : sizes)
            test(n);
    } else {
        puts("Left: brush | Shift+Left: water | Ctrl+Left: oil | Middle: wall | Right: erase | Wheel: radius | Space: pause | N: step | C: clear | R: reset");
        ShowWindow(window, SW_SHOWNOACTIVATE);
        interactive(window, packed, baseline, wet, oily, generic, ids, state, soa, skip, indirect, adaptive, reactions, lookup, grouped, heat, splitHeat, hybrid, uniform, compact, shared, reuse, masked, filtered, groupState, localState, localTemp, exactTemp, bits, size ? size : width, passes, limit, smoke);
    }
    DX12Shutdown();
    DestroyWindow(window);
    return 0;
}
}

int main(int argc, char** argv) {
    try { return run(argc, argv); }
    catch (std::exception const& e) { fprintf(stderr, "%s\n", e.what()); }
    catch (std::string const& e) { fprintf(stderr, "%s\n", e.c_str()); }
    catch (...) { fprintf(stderr, "Unknown failure\n"); }
    xx::DX12Shutdown();
    return 1;
}
