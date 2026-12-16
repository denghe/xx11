#include "gpu.h"
#include "capture.h"

#include <DirectXPackedVector.h>
#include <wincodec.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <stdexcept>

namespace snake {

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static ComPtr<IWICBitmapFrameDecode> decodePng(std::vector<BYTE>& png, const GUID& expectedFormat) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    WICPixelFormatGUID format{};
    require(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(factory->CreateStream(&stream)) &&
            SUCCEEDED(stream->InitializeFromMemory(png.data(), static_cast<DWORD>(png.size()))) &&
            SUCCEEDED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand,
                                                       &decoder)) &&
            SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetPixelFormat(&format)) &&
            format == expectedFormat, "Unexpected clipboard PNG format");
    return frame;
}

static void checkSdrPng(Screenshot& shot) {
    auto frame = decodePng(shot.sdrPng, GUID_WICPixelFormat24bppBGR);
    UINT width = 0, height = 0;
    require(SUCCEEDED(frame->GetSize(&width, &height)), "Cannot read SDR PNG dimensions");
    const UINT stride = (width * 3 + 3) & ~3u;
    std::vector<BYTE> decoded(stride * height);
    require(shot.dib.size() == sizeof(BITMAPINFOHEADER) + decoded.size() &&
            SUCCEEDED(frame->CopyPixels(nullptr, stride, static_cast<UINT>(decoded.size()), decoded.data())),
            "Cannot decode SDR PNG");
    for (UINT y = 0; y < height; ++y) {
        const auto* row = shot.dib.data() + sizeof(BITMAPINFOHEADER) + (height - y - 1) * stride;
        require(std::memcmp(row, decoded.data() + y * stride, width * 3) == 0,
                "Chat PNG colors differ from the SDR bitmap");
    }
}

static void checkSdrClipboard() {
    // One BGRA pixel and four padding bytes per source row.
    const BYTE source[] = {1, 2, 3, 255, 0, 0, 0, 0, 4, 5, 6, 255, 0, 0, 0, 0};
    auto shot = encodeScreenshot(source, 1, 2, 8, false, false);
    require(shot.savedFile.empty(), "Unexpected PNG without --capture");
    BITMAPINFOHEADER header{};
    require(shot.hdrPng.empty() && shot.dib.size() == sizeof(header) + 8, "Invalid SDR capture size");
    checkSdrPng(shot);
    std::memcpy(&header, shot.dib.data(), sizeof(header));
    require(header.biSize == sizeof(header) && header.biWidth == 1 && header.biHeight == 2 &&
            header.biPlanes == 1 && header.biBitCount == 24 && header.biCompression == BI_RGB &&
            header.biSizeImage == 8, "Invalid clipboard bitmap header");
    const BYTE expected[] = {4, 5, 6, 0, 1, 2, 3, 0};
    require(std::equal(std::begin(expected), std::end(expected), shot.dib.begin() + sizeof(header)),
            "Incorrect clipboard bitmap orientation, color or padding");
}

static void checkSavedPng(const Snapshot& shot) {
    // GPU snapshots use RGBA, while Windows Graphics Capture supplies BGRA.
    auto bgra = shot.rgba;
    for (auto& p : bgra) p = (p & 0xff00ff00u) | ((p & 255) << 16) | ((p >> 16) & 255);
    auto image = encodeScreenshot(bgra.data(), CANVAS_W, CANVAS_H, CANVAS_W * 4, false, true);
    require(image.savedFile.extension() == L".png", "Expected an SDR PNG file");
    checkSdrPng(image);
    std::ifstream file(image.savedFile, std::ios::binary);
    std::vector<BYTE> bytes(image.sdrPng.size());
    file.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
    require(file.good() && file.peek() == EOF && bytes == image.sdrPng, "Saved PNG differs from clipboard PNG");
    std::printf("SDR PNG verified: %ls\n", image.savedFile.c_str());
}

static void checkHdrClipboard() {
    // Test the encoder with known neutral FP16 samples even on an SDR monitor.
    using DirectX::PackedVector::XMConvertFloatToHalf;
    UINT16 samples[3][4]{};
    const float nits[] = {200, 400, 1000};
    for (int i = 0; i < 3; ++i) {
        samples[i][0] = samples[i][1] = samples[i][2] = XMConvertFloatToHalf(nits[i] / 80);
        samples[i][3] = XMConvertFloatToHalf(1);
    }
    auto image = encodeScreenshot(samples, 3, 1, sizeof(samples), true, false);
    checkSdrPng(image);
    auto& png = image.hdrPng;
    constexpr BYTE tag[] = {'c','I','C','P', 9,16,0,1};
    require(png.size() > 57 && std::equal(std::begin(tag), std::end(tag), png.begin() + 37) &&
            std::equal(png.begin() + 53, png.begin() + 57, "IDAT"), "Unexpected HDR PNG metadata");
    auto frame = decodePng(png, GUID_WICPixelFormat48bppRGB);
    // ST 2084 reference codes for 200, 400 and 1000 nits at full 16-bit precision.
    const UINT16 expected[] = {37953, 42767, 49271};
    int previous = 0;
    for (int i = 0; i < 3; ++i) {
        WICRect rect{i, 0, 1, 1};
        UINT16 pixel[3]{};
        require(SUCCEEDED(frame->CopyPixels(&rect, sizeof(pixel), sizeof(pixel), reinterpret_cast<BYTE*>(pixel))),
                "Cannot sample HDR PNG");
        for (auto channel : pixel)
            require(std::abs(channel - expected[i]) <= 1, "Unexpected HDR PNG white level");
        const auto offset = sizeof(BITMAPINFOHEADER) + 3 * i;
        const auto value = image.dib.at(offset);
        require(value > previous && image.dib.at(offset + 1) == value && image.dib.at(offset + 2) == value,
                "SDR clipboard preview lost highlight detail");
        previous = value;
    }
    std::puts("HDR PNG round trip passed (16-bit BT.2020 PQ).");
}

static void checkHdrJxr(const Snapshot& shot, const std::filesystem::path& path) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    WICPixelFormatGUID format{};
    UINT width = 0, height = 0;
    require(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                         WICDecodeMetadataCacheOnLoad, &decoder)) &&
            SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetPixelFormat(&format)) &&
            format == GUID_WICPixelFormat64bppRGBAHalf && SUCCEEDED(frame->GetSize(&width, &height)) &&
            width == CANVAS_W && height == CANVAS_H, "Cannot decode FP16 JXR capture");
    std::vector<UINT16> decoded(shot.rgba16f.size());
    require(SUCCEEDED(frame->CopyPixels(nullptr, width * 8, width * height * 8,
                                         reinterpret_cast<BYTE*>(decoded.data()))) &&
            decoded == shot.rgba16f, "JXR changed scRGB pixels");
    std::printf("Lossless FP16 JXR verified: %ls\n", path.c_str());
}

static void checkHdr(Gpu& gpu, Snapshot& shot, bool capture) {
    using DirectX::PackedVector::XMConvertHalfToFloat;
    require(shot.rgba16f.size() == CANVAS_W * CANVAS_H * 4, "Expected an FP16 HDR image");
    for (auto component : shot.rgba16f) {
        const float value = XMConvertHalfToFloat(component);
        require(value >= 0 && value <= 564.0f / 80, "HDR channel exceeds the snake rim white level");
    }
    auto nits = [&](uint x, uint y) {
        const auto* rgb = &shot.rgba16f[4 * (y * CANVAS_W + x)];
        return 80 * (0.2126f * XMConvertHalfToFloat(rgb[0]) +
                     0.7152f * XMConvertHalfToFloat(rgb[1]) +
                     0.0722f * XMConvertHalfToFloat(rgb[2]));
    };
    // Check the independently lit rims and the dimmed scene.
    const float board = nits(622, 420), head = nits(640, 398);
    const float rim = nits(636, 384), bodyRim = nits(604, 388), glint = nits(814, 396);
    // The wordmark and the footer keycap text apply the 2x UI gain to paper white.
    const float wordmark = nits(198, 23), footerKey = nits(1175, 760);
    std::printf("HDR (nits): board %.2f, head %.1f, head rim %.1f, body rim %.1f, apple %.1f, "
                "wordmark %.1f, footer %.1f\n",
                board, head, rim, bodyRim, glint, wordmark, footerKey);
    require(board > 0.39f && board < 0.44f && head > 93 && head < 94 &&
            std::abs(rim - 492) < 1 && std::abs(bodyRim - 393) < 1 &&
            std::abs(glint - 219) < 0.2f && wordmark > 82 && wordmark < 83 &&
            footerKey > 82 && footerKey < 83, "Unexpected HDR luminance");

    auto image = encodeScreenshot(shot.rgba16f.data(), CANVAS_W, CANVAS_H, CANVAS_W * 8, true, capture);
    checkSdrPng(image);
    auto frame = decodePng(image.hdrPng, GUID_WICPixelFormat48bppRGB);
    WICRect rect{814, 396, 1, 1};
    UINT16 pixel[3]{};
    require(SUCCEEDED(frame->CopyPixels(&rect, sizeof(pixel), sizeof(pixel), reinterpret_cast<BYTE*>(pixel))) &&
            std::abs(pixel[0] - 38576) <= 4 && pixel[0] == pixel[1] && pixel[1] == pixel[2],
            "Expected a 219-nit apple reflection in the HDR PNG");
    if (capture) {
        checkHdrJxr(shot, image.savedFile);
        std::ofstream file("hdr-ready.png", std::ios::binary);
        file.write(reinterpret_cast<const char*>(image.hdrPng.data()), image.hdrPng.size());
        file.close();
        require(file.good(), "Cannot write HDR PNG");
    } else require(image.savedFile.empty(), "Unexpected JXR without --capture");

    auto checkGains = [&](int scenePercent, int rimPercent) {
        Frame adjusted{0, NONE};
        adjusted.brightnessOffset = scenePercent - 100;
        adjusted.rimBrightnessOffset = rimPercent - 100;
        gpu.submit(adjusted, &shot);
        auto scaled = [](float sample, float base, int percent) {
            return std::abs(sample / (base * percent / 100.0f) - 1) < 0.002f;
        };
        require(scaled(nits(622, 420), board, scenePercent) && scaled(nits(640, 398), head, scenePercent) &&
                scaled(nits(814, 396), glint, scenePercent) && scaled(nits(198, 23), wordmark, scenePercent) &&
                scaled(nits(1175, 760), footerKey, scenePercent), "Incorrect HDR scene brightness");
        require(scaled(nits(636, 384), rim, rimPercent) && scaled(nits(604, 388), bodyRim, rimPercent),
                "Incorrect HDR snake rim brightness");
        std::printf("HDR scene %d%%, rim %d%% (nits): rim %.1f, apple %.1f\n",
                    scenePercent, rimPercent, nits(636, 384), nits(814, 396));
    };
    for (int x : {SCENE_SLIDER_X, RIM_SLIDER_X}) {
        // The thumb has a dark center between two bright edges.
        require(nits(x, SLIDER_Y) < 2 && nits(x - 5, SLIDER_Y) > 100 && nits(x + 5, SLIDER_Y) > 100,
                "Default brightness did not center the slider thumb");
    }
    checkGains(BRIGHTNESS_MIN, 100);
    checkGains(100, BRIGHTNESS_MIN);
    checkGains(BRIGHTNESS_MIN, BRIGHTNESS_MAX);
    checkGains(BRIGHTNESS_MAX, BRIGHTNESS_MIN);

    // Screenshot tools can take focus. Verify that the header stays bright
    // even when the game dims the playfield in response.
    gpu.submit({0, NONE, ACTION_SPACE});
    gpu.submit({0, NONE, ACTION_BLUR}, &shot);
    require(shot.state.header.mode == PAUSED && std::abs(nits(814, 396) - glint * 0.32f) < 0.1f &&
                std::abs(nits(198, 23) - wordmark) < 0.01f,
            "Expected a dimmed board and an unchanged header");
}

static void checkImage(const Snapshot& shot, const char* path, bool capture) {
    require(shot.rgba.size() == CANVAS_W * CANVAS_H, "Unexpected back buffer size");

    // Look for contrast in the playfield itself. A working HUD could hide a blank board.
    uint darkest = 765, brightest = 0;
    for (uint y = CANVAS_H / 4; y < CANVAS_H * 3 / 4; ++y) {
        for (uint x = CANVAS_W / 8; x < CANVAS_W * 7 / 8; ++x) {
            const uint p = shot.rgba[y * CANVAS_W + x];
            const uint rgb = (p & 255) + ((p >> 8) & 255) + ((p >> 16) & 255);
            darkest = std::min(darkest, rgb);
            brightest = std::max(brightest, rgb);
        }
    }
    require(brightest - darkest > 50, "Playfield appears blank");
    if (!capture) return;

    // P6 stores RGB triples in row order. Drop alpha from each RGBA8 pixel.
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << CANVAS_W << ' ' << CANVAS_H << "\n255\n";
    char row[CANVAS_W * 3];
    for (uint y = 0; y < CANVAS_H; ++y) {
        for (uint x = 0; x < CANVAS_W; ++x) {
            const uint p = shot.rgba[y * CANVAS_W + x];
            row[3 * x] = static_cast<char>(p);
            row[3 * x + 1] = static_cast<char>(p >> 8);
            row[3 * x + 2] = static_cast<char>(p >> 16);
        }
        file.write(row, sizeof(row));
    }
    file.close();
    require(file.good(), "Could not save frame capture");
}

static void checkBoard(const GameState& state) {
    uint apples = 0, live = 0;
    bool ages[SHED_LENGTH]{};
    for (auto value : state.cells) {
        const uint kind = value & CELL_KIND_MASK;
        if (value && kind == 0) {
            require(value < SHED_LENGTH && !ages[value], "Invalid or duplicate live segment age");
            ages[value] = true;
            ++live;
        } else if (kind == APPLE_CELL) ++apples;
        else require(!value || kind == SKIN_CELL || kind == ROTTEN_CELL, "Unknown cell kind");
    }
    require(live == state.header.length && state.cells[state.header.head] == live,
            "Live length disagrees with the grid");
    require(apples == state.header.appleCount, "Apple count disagrees with the grid");
}

static void checkRules(Gpu& gpu, bool capture, const std::function<void(const GameState&)>& restore) {
    Snapshot shot{};
    const auto& game = shot.state.header;
    uint clock = 100000;
    auto load = [&](const GameState& state) {
        restore(state);
        gpu.submit({0, NONE, 0, 0, clock}, &shot);
    };
    auto step = [&](uint direction = NONE) {
        uint remaining = 150 - std::min(game.score, 20u) * 4 - game.elapsedUnits / 100;
        while (remaining) {
            const uint delta = std::min(remaining, 50u);
            clock += delta;
            remaining -= delta;
            gpu.submit({delta, direction, 0, 0, clock}, remaining ? nullptr : &shot);
            direction = NONE;
        }
        checkBoard(shot.state);
        const auto sounds = gpu.takeSoundEvents();
        require(sounds.events == game.soundEvents,
                "Asynchronous sound delivery lost, duplicated or invented an event");
        for (uint i = 0; i < SOUND_COUNT; ++i) if (sounds.events & (1u << i))
            require(std::abs(sounds.pans[i] - (2.0f * game.soundColumns[i] / (COLS - 1) - 1)) < .001f,
                    "Asynchronous sound delivery detached an event from its position");
    };
    auto fixture = [](uint length, uint red) -> GameState {
        GameState state{};
        auto& g = state.header;
        g.mode = PLAYING;
        g.head = 8 * COLS + 24;
        g.direction = RIGHT;
        g.length = length;
        g.appleCount = 1 + red / 3;
        g.score = g.best = g.redEaten = red;
        g.seed = 1234;
        g.turn1 = g.turn2 = NONE;
        g.eatenCell = CELL_COUNT;
        for (uint age = 1; age <= length; ++age) state.cells[g.head - length + age] = age;
        for (uint i = 0; i < g.appleCount; ++i) state.cells[i] = APPLE_CELL;
        return state;
    };
    auto feed = [&](GameState state) {
        state.cells[0] = 0;
        state.cells[state.header.head + 1] = APPLE_CELL;
        load(state);
        step();
    };
    auto countKind = [&](uint kind) {
        return std::count_if(std::begin(shot.state.cells), std::end(shot.state.cells),
                             [&](uint value) { return (value & CELL_KIND_MASK) == kind; });
    };

    // Pause at each board extreme and its center to exercise the GPU-to-audio
    // mapping without requiring movement or a CPU readback of the board in play.
    for (uint column : {0u, START_X, COLS - 1}) {
        auto state = fixture(INITIAL_LENGTH, 0);
        state.header.head = 8 * COLS + column;
        load(state);
        gpu.takeSoundEvents();
        gpu.submit({0, NONE, ACTION_SPACE, 0, clock}, &shot);
        const auto sounds = gpu.takeSoundEvents();
        require(sounds.events == SOUND_PAUSE && game.soundColumns[8] == column &&
                std::abs(sounds.pans[8] - (2.0f * column / (COLS - 1) - 1)) < .001f,
                "Board position did not map to left, center or right pan");
    }

    // Both back-buffer orders must retain the newer position when repeated
    // move events are collected together, even if slots are visited backwards.
    for (uint trial = 0; trial < 2; ++trial) {
        load(fixture(INITIAL_LENGTH, 20));
        Frame fast{50, NONE, 0, 0, clock};
        fast.speedOffset = 200;
        gpu.submit(fast);
        gpu.submit(fast, &shot);
        const auto sounds = gpu.takeSoundEvents();
        require(sounds.events == SOUND_MOVE &&
                std::abs(sounds.pans[1] - (2.0f * (game.head % COLS) / (COLS - 1) - 1)) < .001f &&
                !gpu.takeSoundEvents().events,
                "Coalesced sound position did not come from the latest submission");
    }

    for (uint red : {0u, 1u, 2u, 4u, 5u, 8u}) {
        feed(fixture(INITIAL_LENGTH, red));
        require(game.mode == PLAYING && game.redEaten == red + 1 &&
                game.appleCount == 1 + (red + 1) / 3 && game.length == INITIAL_LENGTH + 1,
                "Every third red apple must add a permanent apple");
        require(game.soundEvents == (SOUND_APPLE | ((red + 1) % 3 == 0 ? SOUND_BONUS : 0)),
                "Apple or third-apple sound missing");
    }
    checkImage(shot, "apples.ppm", capture);
    std::puts("Apple rules passed (replacement, third, sixth and ninth red apples, free cells).");

    feed(fixture(SHED_LENGTH - 2, 13));
    require(game.length == SHED_LENGTH - 1 && !game.shedCount && !countKind(SKIN_CELL),
            "Shedding happened before length 25");
    feed(fixture(SHED_LENGTH - 1, 14));
    require(game.mode == PLAYING && game.length == INITIAL_LENGTH && game.shedCount == 1 &&
            game.redEaten == 15 && game.score == 15 && game.appleCount == 6 &&
            countKind(SKIN_CELL) == SHED_LENGTH - INITIAL_LENGTH && !countKind(ROTTEN_CELL),
            "Length 25 must shed 15 segments and retain the leading 10");
    require(game.soundEvents == (SOUND_APPLE | SOUND_BONUS | SOUND_SHED), "Shedding sound missing");
    for (uint x = 1; x <= SHED_LENGTH - INITIAL_LENGTH; ++x) {
        const uint value = shot.state.cells[8 * COLS + x];
        require((value & CELL_KIND_MASK) == SKIN_CELL && (value & 255) == x &&
                ((value >> 8) & 255) == SKIN_DELAY + x, "Wrong shed geometry or decay order");
    }
    for (uint age = 1; age <= INITIAL_LENGTH; ++age)
        require(shot.state.cells[8 * COLS + 15 + age] == age, "Shedding moved the retained body");
    checkImage(shot, "shed.ppm", capture);
    GameState shed = shot.state;
    // Keep the decay route independent of random apple positions.
    for (auto& value : shed.cells) if (value == APPLE_CELL) value = 0;
    for (uint i = 0; i < shed.header.appleCount; ++i) shed.cells[i] = APPLE_CELL;
    load(shed);
    gpu.submit({50, NONE, ACTION_SPACE, 0, clock + 5000}, &shot);
    require(game.mode == PAUSED, "Cannot pause after shedding");
    require(game.soundEvents == SOUND_PAUSE, "Pause sound missing after shedding");
    for (uint i = 0; i < 4; ++i) gpu.submit({50, NONE, 0, 0, clock + 10000}, &shot);
    require(std::equal(std::begin(shed.cells), std::end(shed.cells), std::begin(shot.state.cells)),
            "Paused frames must not decay skin");
    require(!game.soundEvents, "Paused frames must not repeat sounds");
    load(shed);
    gpu.submit({0, NONE, 0, 0, clock + 20000}, &shot);
    require(std::equal(std::begin(shed.cells), std::end(shed.cells), std::begin(shot.state.cells)),
            "Animation time must not decay skin");
    for (uint i = 0; i < 7; ++i) step();
    for (uint i = 0; i < 4; ++i) step(DOWN);
    for (uint i = 0; i < 9; ++i) step(LEFT);
    require(game.mode == PLAYING && countKind(SKIN_CELL) == 15 && !countKind(ROTTEN_CELL),
            "Skin must stay solid for the first 20 movements");
    step();
    require(countKind(SKIN_CELL) == 14 && countKind(ROTTEN_CELL) == 1 &&
            (shot.state.cells[8 * COLS + 1] & CELL_KIND_MASK) == ROTTEN_CELL,
            "The tail must start rotting after 20 movements");
    require(game.soundEvents == (SOUND_MOVE | SOUND_RIPEN), "First decay sound missing");
    require(game.soundColumns[6] == 1 && game.soundColumns[1] == game.head % COLS,
            "Skin decay and movement lost their independent emitter positions");
    step();
    require(countKind(SKIN_CELL) == 13 && countKind(ROTTEN_CELL) == 2,
            "Exactly one additional segment must rot per movement");
    require(game.soundEvents == SOUND_MOVE, "Decay sound repeated for every segment");
    for (uint i = 0; i < 13; ++i) step();
    require(game.mode == PLAYING && !countKind(SKIN_CELL) && countKind(ROTTEN_CELL) == 15,
            "Every shed segment must eventually become edible");
    checkImage(shot, "rotten.ppm", capture);
    std::puts("Shedding passed (25 to 10, retained path, 20-step delay, gradual decay, pause).");

    for (uint value : {SKIN_CELL | (2u << 8) | 1u, SKIN_CELL | (1u << 8) | 1u, ROTTEN_CELL | 1u}) {
        auto state = fixture(INITIAL_LENGTH, 2);
        state.cells[state.header.head + 1] = value;
        state.header.shedCount = 1;
        load(state);
        step();
        if (((value >> 8) & 255) == 2) {
            require(game.mode == LOST && game.length == INITIAL_LENGTH && game.score == 2 &&
                    shot.state.cells[state.header.head + 1] == value && game.lostMs == clock,
                    "Solid skin must be a fatal obstacle");
            require(game.soundEvents == SOUND_LOST, "Solid skin collision sound missing");
        } else {
            require(game.mode == PLAYING && game.length == INITIAL_LENGTH + 1 && game.score == 3 &&
                    game.redEaten == 2 && game.appleCount == 1 && !countKind(SKIN_CELL) &&
                    !countKind(ROTTEN_CELL) && game.eatenCell == game.head && game.eatenMs == clock,
                    "Edible skin must grow the snake without increasing the red apple count");
            require((game.soundEvents & ~SOUND_RIPEN) == SOUND_EAT_SKIN, "Edible skin sound missing");
        }
    }
    auto repeated = fixture(SHED_LENGTH - 1, 2);
    repeated.cells[repeated.header.head + 1] = ROTTEN_CELL | 1u;
    repeated.cells[10 * COLS + 30] = SKIN_CELL | (1u << 16) | (30u << 8) | 2u;
    repeated.header.shedCount = 1;
    load(repeated);
    step();
    require(game.length == INITIAL_LENGTH && game.shedCount == 2 && game.redEaten == 2 &&
            game.appleCount == 1 && countKind(SKIN_CELL) == 16 &&
            (shot.state.cells[8 * COLS + 1] & SKIN_ID_MASK) == (2u << 16) &&
            shot.state.cells[10 * COLS + 30] == (SKIN_CELL | (1u << 16) | (29u << 8) | 2u),
            "Eating skin must support repeated shedding and preserve earlier skins");
    gpu.submit({0, NONE, ACTION_RESET, 0, clock}, &shot);
    checkBoard(shot.state);
    require(game.mode == READY && game.length == INITIAL_LENGTH && game.appleCount == 1 &&
            !game.redEaten && !game.shedCount && !game.score && game.best == 3 &&
            !countKind(SKIN_CELL) && !countKind(ROTTEN_CELL), "Reset must clear all new rule state");

    auto crowded = fixture(INITIAL_LENGTH, 0);
    for (auto& value : crowded.cells) if (!value) value = APPLE_CELL;
    crowded.header.appleCount = CELL_COUNT - INITIAL_LENGTH;
    crowded.header.redEaten = crowded.header.score = crowded.header.best = 3 * (CELL_COUNT - 1);
    load(crowded);
    step();
    require(game.mode == PLAYING && game.appleCount == CELL_COUNT - INITIAL_LENGTH - 1,
            "A full board must defer extra apples without overwriting occupied cells");
    crowded.cells[crowded.header.head + 1] = 0;
    --crowded.header.appleCount;
    load(crowded);
    step();
    require(game.mode == PLAYING && game.appleCount == CELL_COUNT - INITIAL_LENGTH &&
            shot.state.cells[crowded.header.head - INITIAL_LENGTH + 1] == APPLE_CELL,
            "Deferred apples must use a newly vacated tail cell");
    std::puts("Skin collisions and eating passed (solid, ripe boundary, red count, repeat shed, reset, full board).");

    auto speedFrame = [&](uint delta, int percent, uint direction = NONE, uint actions = 0) {
        Frame frame{delta, direction, actions, 0, clock += delta};
        frame.speedOffset = percent - 100;
        gpu.submit(frame, &shot);
        checkBoard(shot.state);
    };
    for (int percent : {10, 33, 100, 150, 300}) {
        auto state = fixture(INITIAL_LENGTH, 20);
        load(state);
        speedFrame(50, percent);
        speedFrame(50, percent);
        speedFrame(40, percent);
        const uint units = 140 * percent;
        require(game.mode == PLAYING && game.head == state.header.head + units / 7000 &&
                game.elapsedUnits == units % 7000, "Speed multiplier or multiple movement passes failed");
    }
    auto fractional = fixture(INITIAL_LENGTH, 20);
    load(fractional);
    for (uint i = 0; i < 700; ++i) {
        Frame frame{1, NONE, 0, 0, ++clock};
        frame.speedOffset = SPEED_MIN - 100;
        gpu.submit(frame, i == 699 ? &shot : nullptr);
    }
    checkBoard(shot.state);
    require(game.head == fractional.header.head + 1 && !game.elapsedUnits,
            "Submillisecond speed increments were lost");
    auto queued = fixture(INITIAL_LENGTH, 20);
    load(queued);
    speedFrame(0, 300, UP);
    speedFrame(0, 300, LEFT);
    speedFrame(50, 300);
    require(game.mode == PLAYING && game.head == queued.header.head - COLS - 1 &&
            game.direction == LEFT && game.turn1 == NONE && game.turn2 == NONE,
            "Fast substeps must consume both queued turns in order");
    const auto paused = shot.state;
    speedFrame(50, 10, NONE, ACTION_SPACE);
    speedFrame(50, 300);
    require(game.mode == PAUSED && game.head == paused.header.head &&
            game.elapsedUnits == paused.header.elapsedUnits, "Speed changes advanced a paused game");
    speedFrame(0, 300, NONE, ACTION_SPACE);
    require(game.mode == PLAYING && game.head == paused.header.head &&
            game.elapsedUnits == paused.header.elapsedUnits, "Resume discarded fractional simulation time");

    auto threeSteps = fixture(INITIAL_LENGTH, 20);
    threeSteps.header.elapsedUnits = 6900;
    load(threeSteps);
    speedFrame(50, 300);
    require(game.head == threeSteps.header.head + 3 && game.elapsedUnits == 900,
            "Fast frames must handle up to three steps and retain their remainder");
    auto collision = fixture(INITIAL_LENGTH, 20);
    for (auto& value : collision.cells) if (value && !(value & CELL_KIND_MASK)) value = 0;
    collision.header.head = 8 * COLS + COLS - 2;
    for (uint age = 1; age <= INITIAL_LENGTH; ++age)
        collision.cells[collision.header.head - INITIAL_LENGTH + age] = age;
    load(collision);
    speedFrame(50, 300);
    require(game.mode == LOST && game.head == collision.header.head + 1 && game.soundEvents == SOUND_LOST,
            "Fast substeps skipped a wall or kept moving after collision");
    auto fastShed = fixture(SHED_LENGTH - 1, 20);
    fastShed.cells[0] = 0;
    fastShed.cells[fastShed.header.head + 1] = APPLE_CELL;
    load(fastShed);
    speedFrame(50, 300);
    require(game.mode == PLAYING && game.head == fastShed.header.head + 2 &&
            game.length == INITIAL_LENGTH && game.shedCount == 1 && countKind(SKIN_CELL) == 15 &&
            ((shot.state.cells[8 * COLS + 1] >> 8) & 255) == SKIN_DELAY &&
            (game.soundEvents & SOUND_SHED), "Fast substeps skipped growth, shedding or skin aging");
    require(game.soundColumns[3] == (fastShed.header.head + 1) % COLS &&
            game.soundColumns[5] == game.soundColumns[3] &&
            game.soundColumns[1] == game.head % COLS,
            "Later substeps moved the earlier eating or shedding sound");
    std::puts("Speed passed (0.10x to 3.00x, fractional time, three substeps, queued turns, pause, collisions, shedding).");
}

void smokeTest(Gpu& gpu, bool capture) {
    require(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "Cannot initialize WIC");
    struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
    checkSdrClipboard();
    checkHdrClipboard();
    gpu.enableSoundEvents();
    Snapshot shot{};
    const Game& game = shot.state.header;
    uint timeMs = 0;
    // Send one input edge, then let the shader run with a deterministic clock.
    // Read back only the last frame of each sequence to avoid extra fence waits.
    auto advance = [&](uint frames, uint direction = NONE, uint actions = 0) {
        for (uint i = 0; i < frames; ++i) {
            timeMs += 50;
            Frame input{50, i ? NONE : direction, i ? 0u : actions, 1234, timeMs};
            input.fps = 1000 / input.deltaMs; // Fixed 50 ms frames in this test.
            gpu.submit(input, i + 1 == frames ? &shot : nullptr);
        }
    };
    auto cell = [](uint x, uint y) { return y * COLS + x; };

    // Check startup in the actual output format, then capture portable SDR images.
    gpu.submit({0, NONE, ACTION_INIT, 1234, 0}, &shot);
    require(!game.soundEvents && !gpu.takeSoundEvents().events, "Startup should not play a game event");
    require(gpu.hdrStatus() != HDR_OFF, "HDR should start enabled when supported");
    if (gpu.hdrStatus() == HDR_ON) {
        checkHdr(gpu, shot, capture);
        gpu.submit({0, NONE, ACTION_RESET | ACTION_TOGGLE_HDR});
        require(gpu.hdrStatus() == HDR_OFF, "Cannot switch to SDR for captures");
    }
    uint previous = 0, fixedRim = 0;
    for (int percent : {BRIGHTNESS_MIN, 100, BRIGHTNESS_MAX}) {
        Frame adjusted{0, NONE};
        adjusted.brightnessOffset = percent - 100;
        gpu.submit(adjusted, &shot);
        const uint green = (shot.rgba.at(420 * CANVAS_W + 622) >> 8) & 255;
        const uint rim = shot.rgba.at(384 * CANVAS_W + 636);
        if (!previous) fixedRim = rim;
        require(green > previous && rim == fixedRim, "SDR scene slider failed to isolate the rim");
        previous = green;
    }
    // At 100% the SDR calibration must match the HDR reference's display-referred
    // contrast. The old absolute 219%/20% gains washed the scene out and
    // turned the snake rim dark.
    const uint brightBoard = shot.rgba.at(420 * CANVAS_W + 622);
    Frame neutral{0, NONE};
    gpu.submit(neutral, &shot);
    const uint neutralBoard = shot.rgba.at(420 * CANVAS_W + 622);
    const uint neutralRim = shot.rgba.at(384 * CANVAS_W + 636);
    const uint neutralWordmark = shot.rgba.at(43 * CANVAS_W + 278);
    const uint neutralFooter = shot.rgba.at(748 * CANVAS_W + 176);
    const uint neutralApple = shot.rgba.at(396 * CANVAS_W + 822);
    require(((neutralBoard >> 8) & 255) < 40, "SDR scene is washed out at 100%");
    require((neutralRim & 255) > 180, "SDR snake rim is too dark at 100%");
    require((neutralWordmark & 0x00ffffff) != 0x00ffffff, "SDR chrome clips to white");
    require(((neutralFooter >> 8) & 255) < 230, "SDR footer text clips to white");
    require((neutralApple & 255) > 180 && ((neutralApple >> 8) & 255) < 100,
            "SDR apple highlight is too dark");
    Frame dimRim{0, NONE};
    dimRim.brightnessOffset = BRIGHTNESS_MAX - 100;
    dimRim.rimBrightnessOffset = BRIGHTNESS_MIN - 100;
    gpu.submit(dimRim, &shot);
    require(shot.rgba.at(420 * CANVAS_W + 622) == brightBoard &&
            (shot.rgba.at(384 * CANVAS_W + 636) & 255) < (fixedRim & 255),
            "SDR rim slider failed to isolate the scene");
    // Hold the simulation still and sample a blink and the apple bob.
    // Count the moving apple's opaque white reflection to exclude its glow.
    gpu.submit(neutral, &shot);
    const auto still = shot.rgba;
    Frame animated{0, NONE};
    animated.timeMs = 650; // Head frame 5, body phase 7, apple frame 7.
    gpu.submit(animated, &shot);
    auto changes = [&](uint cx, uint cy, bool whiteOnly = false) {
        uint count = 0;
        for (uint y = cy-18; y < cy+18; ++y) {
            for (uint x = cx-18; x < cx+18; ++x) {
                uint pos = y * CANVAS_W + x;
                if (whiteOnly && ((still[pos] >> 8) & 255) < 170) continue;
                count += still[pos] != shot.rgba[pos];
            }
        }
        return count;
    };
    require(game.mode == READY && changes(640, 398) > 50 && changes(820, 398, true) > 1 &&
            changes(604, 398) > 0 && changes(388, 470) > 10, "Stationary atlas animation failed");
    require(still[43 * CANVAS_W + 278] == shot.rgba[43 * CANVAS_W + 278],
            "Unexpected change to the font during animation");
    std::puts("Sprite animation passed (head, body, tail, apple).");
    advance(1, NONE, ACTION_CHECK_DISPLAY);
    require(game.mode == READY && game.head == cell(16, 7) && game.length == 10 &&
            shot.state.cells[cell(9, 9)] == 1 && game.appleCount == 1 &&
            shot.state.cells[cell(21, 7)] == APPLE_CELL, "Initial state");
    checkImage(shot, "ready.ppm", capture);
    // Sample the first row of the F and both digits in the "FPS 20" readout.
    const auto* footer = shot.rgba.data() + 778 * CANVAS_W;
    require(footer[40] != footer[0] && footer[88] != footer[0] && footer[100] == footer[88] &&
            footer[112] == footer[0], "Unexpected FPS readout");
    const auto* row = shot.rgba.data() + CANVAS_W * (CANVAS_H / 2);
    for (uint x = 0; x < 40; ++x)
        require(row[x] == row[0] && row[CANVAS_W - 1 - x] == row[0], "Unexpected side margin");
    require(row[40] != row[0] && row[CANVAS_W - 41] == row[40], "Expected two 40-pixel margins");
    if (capture) checkSavedPng(shot);

    gpu.takeSoundEvents();
    advance(1, NONE, ACTION_SPACE);
    require(game.soundEvents == SOUND_START && gpu.takeSoundEvents().events == SOUND_START, "Start sound missing");
    advance(2, LEFT);
    require(game.mode == PLAYING && game.head == cell(17, 7) && shot.state.cells[cell(9, 9)] == 0,
            "First tick or reverse rejection");
    require(game.soundEvents == SOUND_MOVE && gpu.takeSoundEvents().events == SOUND_MOVE,
            "Moving or rejecting a reverse produced the wrong sound");
    advance(12);
    require(game.head == cell(21, 7) && game.length == 11 && game.score == 1 && game.best == 1,
            "Eating and scoring");
    require(game.eatenCell == game.head && game.eatenMs == timeMs, "Missing eating animation event");
    require(game.soundEvents == SOUND_APPLE, "Apple sound missing");
    require(game.redEaten == 1 && game.appleCount == 1 &&
            std::count(std::begin(shot.state.cells), std::end(shot.state.cells), APPLE_CELL) == 1,
            "Food must respawn on a free cell");
    checkImage(shot, "playing.ppm", capture);

    gpu.takeSoundEvents();
    advance(5, NONE, ACTION_SPACE);
    require(game.mode == PAUSED && game.head == cell(21, 7), "Pause did not freeze movement");
    require(!game.soundEvents && gpu.takeSoundEvents().events == SOUND_PAUSE, "Pause sound repeated or missing");
    checkImage(shot, "paused.ppm", capture);
    advance(1, NONE, ACTION_SPACE);
    require(game.mode == PLAYING, "Resume");
    require(game.soundEvents == SOUND_RESUME && gpu.takeSoundEvents().events == SOUND_RESUME, "Resume sound missing");
    advance(4, NONE, ACTION_BLUR);
    require(game.mode == PAUSED && game.head == cell(21, 7), "Focus loss");
    require(!game.soundEvents && gpu.takeSoundEvents().events == SOUND_PAUSE, "Focus loss sound missing or repeated");
    advance(1, NONE, ACTION_RESET);
    require(game.mode == READY && game.score == 0 && game.best == 1, "Reset and high score");
    require(game.soundEvents == SOUND_RESET && gpu.takeSoundEvents().events == SOUND_RESET, "Reset sound missing");

    // Both turns arrive before the first 150 ms tick. They must execute in order.
    advance(1, UP);
    advance(2, LEFT);
    require(game.head == cell(16, 6), "First queued turn");
    require(game.soundEvents == SOUND_TURN, "Executed turn sound missing");
    advance(3);
    require(game.head == cell(15, 6), "Second queued turn");
    advance(3, DOWN);
    require(game.mode == LOST && game.lostMs == timeMs, "Self collision or missing death animation");
    require(game.soundEvents == SOUND_LOST, "Self collision sound missing");
    checkImage(shot, "lost.ppm", capture);
    advance(1, NONE, ACTION_SPACE);
    require(game.mode == PLAYING && game.head == cell(16, 7) && game.eatenCell == CELL_COUNT &&
            game.lostMs == 0, "Restart after loss");
    require(game.soundEvents == SOUND_START, "Retry sound missing");
    gpu.takeSoundEvents();
    advance(24, UP);
    require(game.mode == LOST, "Wall collision");
    require(game.soundEvents == SOUND_LOST && gpu.takeSoundEvents().events == (SOUND_TURN | SOUND_MOVE | SOUND_LOST),
            "Wall collision sound missing");
    advance(1);
    require(!game.soundEvents && !gpu.takeSoundEvents().events, "Loss sound repeated on an idle frame");

    // Approach the initial bend from above just as the tail vacates that cell.
    advance(1, NONE, ACTION_RESET);
    advance(3, UP);
    advance(12, LEFT);
    require(shot.state.cells[cell(12, 7)] == 1, "Expected tail at the bend");
    advance(3, DOWN);
    require(game.mode == PLAYING && game.head == cell(12, 7), "Entering the departing tail");

    // Cross the new columns and verify the right wall is just beyond the last one.
    advance(1, NONE, ACTION_RESET);
    advance(48, RIGHT);
    require(game.mode == PLAYING && game.head == cell(COLS - 1, 7) &&
            shot.state.cells[game.head] == game.length, "Cannot reach the final column");
    advance(3);
    require(game.mode == LOST && game.head == cell(COLS - 1, 7), "Right wall collision");
    std::puts("GPU smoke passed (rendering, movement, growth, pause, restart, collisions).");
    checkRules(gpu, capture, [&](const GameState& fixture) { gpu.restoreTestState(fixture); });
    std::puts("GPU sound events passed (start, move, turn, apple, bonus, shed, ripen, eat skin, pause, resume, reset, loss, async delivery).");
}

} // namespace snake
