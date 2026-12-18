#include "pch.h"
#include "window.h"
#include "progress.h"
#include "capture.h"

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

// The skin runs between the tree on the right and the live snake below.
static GameState skinLightScene() {
    auto scene = appleLightScene();
    for (uint x = 7; x <= 19; ++x) {
        scene.cells[7 * COLS + x] = scene.cells[6 * COLS + x];
        scene.cells[6 * COLS + x] = 0;
    }
    scene.cells[0] = APPLE_CELL;
    scene.header.appleCount = 1;
    return scene;
}

// Reproduce the uneven spacing of the white orchard and the mixed-color
// group near the tree, including overlap with a broken edible strip.
static GameState haloScene() {
    auto scene = lightingScene();
    auto& g = scene.header;
    g.shedCount = 3;
    g.appleCount = 0;
    for (auto& cell : scene.cells) if ((cell & CELL_KIND_MASK) == APPLE_CELL) cell = 0;
    auto fruit = [&](uint x, uint y, uint tier = WHITE) {
        scene.cells[y * COLS + x] = APPLE_CELL | tier;
        ++g.appleCount;
    };
    fruit(3, 0); fruit(4, 0); fruit(6, 1); fruit(10, 1, GREEN);
    fruit(3, 3); fruit(6, 4); fruit(7, 5); fruit(11, 5);
    fruit(1, 6); fruit(5, 6); fruit(4, 7); fruit(1, 8); fruit(3, 8); fruit(1, 9);
    fruit(21, 6); fruit(22, 6, GREEN); fruit(23, 6, BLUE); fruit(24, 6);
    fruit(22, 7, BLUE); fruit(24, 7, GREEN); fruit(23, 8, PURPLE);
    fruit(11, 11); fruit(13, 11); fruit(16, 10); fruit(18, 11, GREEN);
    return scene;
}

static void checkHdr(Gpu& gpu, Snapshot& shot, bool capture, Frame defaults,
                     const std::function<void(const GameState&)>& restore) {
    using DirectX::PackedVector::XMConvertHalfToFloat;
    require(shot.rgba16f.size() == CANVAS_W * CANVAS_H * 4, "Expected an FP16 HDR image");
    for (auto component : shot.rgba16f) {
        const float value = XMConvertHalfToFloat(component);
        require(value >= 0 && value <= 564.0f / 80, "HDR channel exceeds the snake rim white level");
    }
    // Calibration probes sample tiles and gaps, so render them without foliage;
    // the default frame with foliage is kept for the capture below.
    const auto defaultImage = shot.rgba16f;
    const auto defaultState = shot.state;
    auto probe = [&](Frame f) {
        f.grassOffset = -DEFAULT_GRASS;
        gpu.submit(f, &shot);
    };
    restore(defaultState);
    probe(Frame{0, NONE});
    const auto probeImage = shot.rgba16f;
    auto nits = [&](uint x, uint y) {
        const auto* rgb = &shot.rgba16f[4 * (y * CANVAS_W + x)];
        return 80 * (0.2126f * XMConvertHalfToFloat(rgb[0]) +
                     0.7152f * XMConvertHalfToFloat(rgb[1]) +
                     0.0722f * XMConvertHalfToFloat(rgb[2]));
    };
    // Check the independently lit rims and the dimmed scene.
    const float board = nits(622, 402), head = nits(640, 380);
    const float rim = nits(636, 366), bodyRim = nits(604, 370), glint = nits(814, 378);
    // The wordmark and the footer keycap text apply the 2x UI gain to paper white.
    auto keyPeak = [&]() {
        float peak = 0;
        for (int y = FOOTER_CENTER - 10; y < FOOTER_CENTER + 10; ++y)
            for (int x = 4; x < int(KEY_WIDTH[PRIMARY_HIT - 1]) - 4; ++x) peak = std::max(peak, nits(KEY_X[PRIMARY_HIT - 1] + x, y));
        return peak;
    };
    const float wordmark = nits(198, 40), footerKey = keyPeak();
    std::printf("HDR (nits): board %.2f, head %.1f, head rim %.1f, body rim %.1f, apple %.1f, "
                "wordmark %.1f, footer %.1f\n",
                board, head, rim, bodyRim, glint, wordmark, footerKey);
    // The body probe sits on a fixed cell, so its age and gradient shift with
    // the starting length; keep a slightly wider window around the calibration.
    require(board > 1.70f && board < 1.78f && head > 93 && head < 95 &&
            std::abs(rim - 494) < 2 && std::abs(bodyRim - 388.2f) < 4 &&
            std::abs(glint - 350.4f) < 0.2f && wordmark > 82 && wordmark < 83 &&
            footerKey > 82 && footerKey < 83, "Unexpected HDR luminance");

    shot.rgba16f = defaultImage;
    // The pause dim check keeps foliage, so sample the background from this frame.
    const float corner = nits(130, 400);
    auto image = encodeScreenshot(shot.rgba16f.data(), CANVAS_W, CANVAS_H, CANVAS_W * 8, true, capture);
    checkSdrPng(image);
    auto frame = decodePng(image.hdrPng, GUID_WICPixelFormat48bppRGB);
    WICRect rect{814, 378, 1, 1};
    UINT16 pixel[3]{};
    require(SUCCEEDED(frame->CopyPixels(&rect, sizeof(pixel), sizeof(pixel), reinterpret_cast<BYTE*>(pixel))) &&
            std::abs(pixel[0] - 41838) <= 4 && pixel[0] == pixel[1] && pixel[1] == pixel[2],
            "Expected a 350-nit apple reflection in the HDR PNG");
    if (capture) {
        checkHdrJxr(shot, image.savedFile);
        std::ofstream file("hdr-ready.png", std::ios::binary);
        file.write(reinterpret_cast<const char*>(image.hdrPng.data()), image.hdrPng.size());
        file.close();
        require(file.good(), "Cannot write HDR PNG");
    } else require(image.savedFile.empty(), "Unexpected JXR without --capture");
    shot.rgba16f = probeImage;

    const float halo = nits(866, 380);
    auto checkGains = [&](int scenePercent, int glowPercent) {
        Frame adjusted{0, NONE};
        adjusted.brightnessOffset = scenePercent - 100;
        adjusted.glowOffset = glowPercent - 100;
        probe(adjusted);
        auto scaled = [](float sample, float base, int percent) {
            return std::abs(sample / (base * percent / 100.0f) - 1) < 0.002f;
        };
        require(scaled(nits(622, 402), board, scenePercent) && scaled(nits(640, 380), head, scenePercent) &&
                scaled(nits(814, 378), glint, scenePercent) && scaled(nits(198, 40), wordmark, scenePercent) &&
                scaled(keyPeak(), footerKey, scenePercent), "Incorrect HDR scene brightness");
        require(scaled(nits(636, 366), rim, 100) && scaled(nits(604, 370), bodyRim, 100),
                "Incorrect HDR snake rim brightness");
        if (scenePercent == 100 && glowPercent != 100)
            require(glowPercent == 0 ? nits(866, 380) < halo : nits(866, 380) > halo,
                    "HDR apple halo radius did not change");
        std::printf("HDR scene %d%%, apple glow %d%% (nits): rim %.1f, apple %.1f\n",
                    scenePercent, glowPercent, nits(636, 366), nits(814, 378));
    };
    checkGains(BRIGHTNESS_MIN, 100);
    checkGains(100, GLOW_MIN);
    checkGains(100, GLOW_MAX);
    checkGains(BRIGHTNESS_MIN, GLOW_MAX);
    checkGains(BRIGHTNESS_MAX, GLOW_MIN);

    // Measure the fruit center and neighboring gap at peak halo intensity.
    const auto original = shot.state;
    auto dense = original;
    for (uint level = WHITE; level <= RED; ++level)
        for (uint y = 1; y <= 4; ++y)
            for (uint x = 1; x <= 4; ++x)
                dense.cells[y * COLS + level * 5 + x] = APPLE_CELL | level;
    dense.header.appleCount += 16 * (RED + 1);
    restore(dense);
    float centers[RED + 1]{};
    for (int radius : {0, 100, 200}) {
        Frame sample{0, NONE, 0, 0, 1000};
        sample.glowOffset = radius - 100;
        probe(sample);
        for (uint level = WHITE; level <= RED; ++level) {
            const uint x = BOARD_X + (level * 5 + 2) * CELL_SIZE + CELL_SIZE / 2;
            const uint y = BOARD_Y + 2 * CELL_SIZE + CELL_SIZE / 2;
            const float fruit = nits(x, y), gap = nits(x + CELL_SIZE / 2, y);
            if (!radius) centers[level] = fruit;
            require(fruit == centers[level] && fruit > gap * 4,
                    "HDR glow must leave the apple body unchanged and at least four times brighter than the gap");
            std::printf("HDR cluster %d%% level %u: fruit %.1f, gap %.1f nits\n", radius, level, fruit, gap);
        }
    }
    // Keep position, animation and materials fixed while changing only the tier.
    auto lampScene = appleLightScene();
    for (auto& value : lampScene.cells)
        if ((value & CELL_KIND_MASK) == APPLE_CELL) value = 0;
    lampScene.header.appleCount = 1;
    Frame lamp{0, NONE, 0, 0, 500};
    float lastSkin = 0, lastBody = 0;
    for (uint tier = WHITE; tier <= RED; ++tier) {
        lampScene.cells[7 * COLS + 15] = APPLE_CELL | tier;
        restore(lampScene);
        probe(lamp);
        float skin = nits(604, 352), body = nits(604, 421);
        std::printf("HDR reflected tier %u: skin %.2f, body %.2f nits\n", tier, skin, body);
        require(skin > lastSkin && body > lastBody, "Higher tiers must cast stronger light on skin and scales");
        lastSkin = skin;
        lastBody = body;
    }
    auto shellScene = skinLightScene();
    restore(shellScene);
    Frame pearl{0, NONE, 0, 0, 500};
    pearl.glowOffset = -100;
    probe(pearl);
    const float unlitLeaf = nits(784, 380), unlitScale = nits(604, 421), unlitTile = nits(604, 332);
    const float shellBody = nits(604, 380);
    pearl.glowOffset = 0;
    probe(pearl);
    const float litLeaf = nits(784, 380), litScale = nits(604, 421), litTile = nits(604, 332);
    std::printf("HDR shell light: foliage %.2f -> %.2f, scales %.2f -> %.2f, tile %.2f -> %.2f nits\n",
                unlitLeaf, litLeaf, unlitScale, litScale, unlitTile, litTile);
    require(litLeaf > unlitLeaf && litScale > unlitScale && litTile > unlitTile &&
            shellBody == nits(604, 380), "HDR shell lighting missed a surface or lit itself");
    for (uint x = 7; x <= 19; ++x)
        if (x != 15) shellScene.cells[7 * COLS + x] = 0;
    restore(shellScene);
    probe(pearl);
    require(std::abs(litScale - nits(604, 421)) < 0.1f && std::abs(litTile - nits(604, 332)) < 0.1f,
            "HDR adjacent shell lights accumulated");
    auto skinPair = original;
    const uint skinCell = 12 * COLS + 6;
    skinPair.cells[skinCell] = ROTTEN_CELL | 1u;
    skinPair.cells[skinCell + 8] = APPLE_CELL;
    ++skinPair.header.appleCount;
    restore(skinPair);
    // Measure the halo on bare tiles so foliage cannot change the sampled luminance.
    for (int radius : {0, 100, 200}) {
        Frame sample{0, NONE, 0, 0, 1000};
        sample.grassOffset = -DEFAULT_GRASS;
        sample.glowOffset = radius - 100;
        probe(sample);
        const uint x = BOARD_X + 6 * CELL_SIZE + CELL_SIZE / 2;
        const uint y = BOARD_Y + 12 * CELL_SIZE + CELL_SIZE / 2 - 24;
        float skinHalo = nits(x, y), appleHalo = nits(x + 8 * CELL_SIZE, y);
        std::printf("HDR skin and apple halos at %d%%: %.1f, %.1f nits\n", radius, skinHalo, appleHalo);
        require(std::abs(skinHalo - appleHalo) < 1 && (radius ? skinHalo > board + 5 : skinHalo < board + 0.2f),
                "HDR edible skin halo diverged from white apple");
    }
    float priorApple = 0, priorShell = 0;
    for (int power : {0, 100, 200}) {
        Frame sample{0, NONE, 0, 0, 1000};
        sample.grassOffset = -DEFAULT_GRASS;
        sample.glowPowerOffset = power - 100;
        probe(sample);
        const uint x = BOARD_X + 6 * CELL_SIZE + CELL_SIZE / 2;
        const uint y = BOARD_Y + 12 * CELL_SIZE + CELL_SIZE / 2 - 24;
        float skin = nits(x, y), apple = nits(x + 8 * CELL_SIZE, y);
        require(skin > priorShell && apple > priorApple &&
                (power || (skin < board + 0.2f && apple < board + 0.2f)),
                "Shared HDR halo brightness did not respond independently of radius");
        priorShell = skin;
        priorApple = apple;
    }
    // The initial path has both a horizontal run and two right-angle bends.
    auto prism = original;
    prism.header.stage = STAGE_COUNT;
    prism.header.shedCount = 99;
    restore(prism);
    Frame sweep{0, NONE, 0, 0, 1000};
    sweep.auraOffset = -100;
    probe(sweep);
    const float unlit = nits(568, 350), scale = nits(568, 380);
    sweep.auraOffset = 0;
    probe(sweep);
    const float halo100 = nits(568, 350);
    sweep.auraOffset = 100;
    probe(sweep);
    const float halo200 = nits(568, 350);
    std::printf("HDR endless stage glow at Lv.100 (off, default, double): %.2f, %.2f, %.2f nits, scale %.2f\n",
                unlit, halo100, halo200, scale);
    require(halo100 > unlit && halo200 > halo100 && halo200 < scale && scale == nits(568, 380),
            "HDR prism halo did not respect its slider or changed the snake body");
    restore(lightingScene());
    Frame lightFrame{0, NONE, 0, 0, 1000};
    lightFrame.auraOffset = -100;
    probe(lightFrame);
    auto lightProbes = [&] { return std::array{nits(424, 361), nits(748, 344), nits(640, 452), nits(532, 380)}; };
    auto dark = lightProbes();
    for (int gain : {0, 100}) {
        lightFrame.auraOffset = gain;
        probe(lightFrame);
        auto lit = lightProbes();
        for (uint i = 0; i < 3; ++i) {
            std::printf("HDR reflected light %d%% probe %u: %.2f to %.2f nits\n", gain + 100, i, dark[i], lit[i]);
            require(lit[i] > dark[i] && lit[i] < 220, "HDR light missing or excessive");
        }
        require(lit[3] == dark[3], "Lighting changed apple exposure");
    }
    restore(haloScene());
    Frame junction{0, NONE, 0, 0, 500};
    // Measure the tile halo without foliage covering the junction probes.
    junction.grassOffset = -DEFAULT_GRASS;
    probe(junction);
    // The old maximum produced a sharp trough at this three-way junction.
    const float shoulders = 0.5f * (nits(214, 189) + nits(226, 189));
    std::printf("HDR halo junction: %.3f nits, surrounding mean %.3f\n", nits(220, 189), shoulders);
    require(shoulders > 1 && nits(220, 189) > 0.85f * shoulders, "Sharp HDR apple halo boundary");
    if (capture) {
        auto png = encodeScreenshot(shot.rgba16f.data(), CANVAS_W, CANVAS_H, CANVAS_W * 8, true, false);
        std::ofstream file("halo-hdr-preview.png", std::ios::binary);
        file.write(reinterpret_cast<const char*>(png.sdrPng.data()), png.sdrPng.size());
        require(file.good(), "Cannot save tone-mapped halo capture");
    }
    restore(original);

    // Focus loss dims the entire background behind the pause panel. Keep
    // foliage here so the grass count slider still renders its active thumb.
    gpu.submit({0, NONE, ACTION_SPACE});
    defaults.actions = ACTION_BLUR;
    gpu.submit(defaults, &shot);
    // The music row sits off center at its 20% default, so only the three
    // centered rows belong here.
    for (int y : {SCENE_Y, SPEED_Y, VOLUME_Y}) {
        require(nits(SLIDER_X, y) < 2 && nits(SLIDER_X - 5, y) > 100 && nits(SLIDER_X + 5, y) > 100,
                "Default display setting did not center the slider thumb");
    }
    require(shot.state.header.mode == PAUSED && std::abs(nits(130, 400) - corner * 0.12f) < 0.01f &&
                std::abs(nits(198, 40) - wordmark * 0.12f) < 0.05f &&
                std::abs(keyPeak() - footerKey * 0.12f) < 0.05f,
            "Expected matching HDR dimming on the board, header and footer");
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
    uint apples = 0, live = 0, trees = 0;
    bool ages[CELL_COUNT + 1]{};
    for (auto value : state.cells) {
        const uint kind = value & CELL_KIND_MASK;
        if (value && kind == 0) {
            require(value <= CELL_COUNT && !ages[value], "Invalid or duplicate live segment age");
            ages[value] = true;
            ++live;
        } else if (kind == APPLE_CELL) {
            ++apples;
            require((value & 7u) <= RED, "Unknown apple level");
        } else if (kind == TREE_CELL) ++trees;
        else require(!value || kind == SKIN_CELL || kind == ROTTEN_CELL, "Unknown cell kind");
    }
    // Report the measured counters on failure; the message alone cannot show them.
    if (live != state.header.length || state.cells[state.header.head] != live)
        std::fprintf(stderr, "Live length mismatch: live=%u length=%u head=%u headAge=%u apples=%u trees=%u\n",
                     live, state.header.length, state.header.head, state.cells[state.header.head], apples, trees);
    require(live == state.header.length && state.cells[state.header.head] == live,
            "Live length disagrees with the grid");
    require(trees == 9u * state.header.treeCount,
            "Tree footprint disagrees with the grid");
    require(apples == state.header.appleCount, "Apple count disagrees with the grid");
}

// Change only disposable test records through the public LMDB API.
static void editTestRecord(const std::filesystem::path& path, uint slot, bool commit, LegacyRecord* old = nullptr) {
    MDB_env* raw = nullptr;
    require(!mdb_env_create(&raw), "Cannot create recovery test environment");
    std::unique_ptr<MDB_env, decltype(&mdb_env_close)> env(raw, mdb_env_close);
    const auto name = path.u8string();
    require(!mdb_env_open(raw, reinterpret_cast<const char*>(name.c_str()), MDB_NOSUBDIR, 0600),
            "Cannot open recovery test environment");
    MDB_txn* handle = nullptr;
    require(!mdb_txn_begin(raw, nullptr, 0, &handle), "Cannot start test transaction");
    std::unique_ptr<MDB_txn, decltype(&mdb_txn_abort)> txn(handle, mdb_txn_abort);
    MDB_dbi db{};
    MDB_val key{sizeof(slot), &slot}, data{};
    require(!mdb_dbi_open(handle, nullptr, 0, &db) && !mdb_get(handle, db, &key, &data) &&
            (data.mv_size == sizeof(ProgressRecord) || data.mv_size == sizeof(LegacyRecord)), "Missing test checkpoint or history slot");
    std::array<unsigned char, sizeof(ProgressRecord)> damaged{};
    std::memcpy(damaged.data(), data.mv_data, data.mv_size);
    if (old) {
        data = {sizeof(*old), old};
    } else {
        damaged[data.mv_size - 1] ^= 1;
        data.mv_data = damaged.data();
    }
    require(!mdb_put(handle, db, &key, &data, 0), "Cannot stage test record");
    if (commit) require(!mdb_txn_commit(txn.release()), "Cannot commit test record");
}

static void checkRecovery(const std::filesystem::path& database, const std::filesystem::path& legacy,
                          const std::vector<GameState>& frames) {
    // Simulate a legacy file with a valid board and one undo step.
    LegacyRecord records[3]{};
    auto legacyBoard = [](const GameState& state) {
        LegacyBoard board{};
        board.header = state.header;
        for (uint i = 0; i < 33 * 16; ++i) {
            uint v = state.cells[i];
            board.cells[i] = v & CELL_KIND_MASK ? (v & 511u) | ((v & ~1023u) >> 1) : v;
        }
        return board;
    };
    records[0].state = legacyBoard(frames[1]);
    records[0].next = 1;
    records[0].serial = 2;
    records[1].state = records[2].state = legacyBoard(frames[0]);
    records[2].state.cells[0] = 0x20000000u | (7u << 23) | (42u << 13) | (3u << 9) | 22u;
    records[1].serial = 1;
    for (auto& record : records) record.checksum = record.digest();
    {
        std::ofstream file(legacy, std::ios::binary);
        file.write(reinterpret_cast<const char*>(records), sizeof(records));
        require(bool(file), "Could not create legacy fixture");
    }
    {
        Progress imported(database);
        require(imported.load() && !imported.error() && imported.state().header.undoCount == 1 &&
                imported.state().header.head == frames[1].header.head, "Legacy import failed");
        require(imported.state().cells[CELL_COUNT - 1] == 0 &&
                imported.state().cells[7 * COLS + 21] == APPLE_CELL &&
                imported.state().cells[imported.state().header.trees[0]] == TREE_CELL,
                "Legacy board lost fruit, tree or empty bottom row");
        imported.observe(frames[2]);
        require(!imported.error(), "Cannot commit second move after import");
    }
    LegacyRecord original[3]{};
    std::ifstream(legacy, std::ios::binary).read(reinterpret_cast<char*>(original), sizeof(original));
    require(!std::memcmp(original, records, sizeof(records)), "Import modified the old save");

    // Recreate a mixed ring after one move in the expanded game.
    editTestRecord(database, 2, true, &records[2]);
    records[0].serial = 3;
    records[0].checksum = records[0].digest();
    editTestRecord(database, 1, true, &records[0]);
    // Slot 3 belongs only to the latest move. An abort must preserve it.
    editTestRecord(database, 3, false);
    {
        Progress intact(database);
        require(intact.load() && intact.state().header.undoCount == 2 &&
                intact.state().header.head == frames[2].header.head, "Aborted write became visible");
    }
    editTestRecord(database, 3, true);
    {
        Progress fallback(database);
        require(fallback.load() && fallback.state().header.head == frames[1].header.head &&
                fallback.state().header.undoCount == 1 && fallback.undo() &&
                fallback.state().header.head == frames[0].header.head &&
                fallback.state().cells[0] == (SKIN_CELL | (7u << ID_SHIFT) | (42u << DECAY_SHIFT) |
                                               (3u << LINK_SHIFT) | 22u), "Incomplete history was accepted");
    }
    editTestRecord(database, 0, true);
    {
        Progress previous(database);
        require(previous.load() && previous.state().header.head == frames[1].header.head,
                "Did not recover from a damaged checkpoint");
    }
    editTestRecord(database, 1, true);
    std::vector<std::filesystem::path> kept;
    {
        Progress rejected(database);
        require(!rejected.load() && !rejected.error(),
                "A damaged save must open a clean session instead of blocking");
        for (const auto& entry : std::filesystem::directory_iterator(database.parent_path()))
        {
            // Only count quarantines of this fixture; the temp folder is shared with other runs.
            auto name = entry.path().filename().wstring();
            auto own = database.stem().wstring();
            if (name.rfind(own, 0) == 0 && name.find(L".unreadable-") != std::wstring::npos)
                kept.push_back(entry.path());
        }
        require(kept.size() == 2, "The damaged save and its legacy mirror must be kept aside");
        rejected.observe(frames[0]);
        require(!rejected.error() && rejected.load() &&
                rejected.state().header.head == frames[0].header.head,
                "The replacement save was not written");
    }
    for (const auto& file : kept) DeleteFileW(file.c_str());
    std::puts("LMDB passed (legacy import, aborted transaction, damaged history, checkpoint fallback, write protection).");
}

// Pack a state the way version 0x534e0002 did: one tree centre, no stage block.
static std::vector<unsigned char> stageRecord(const GameState& state, uint serial, uint next) {
    std::array<unsigned char, sizeof(ProgressRecord) - STAGE_BLOCK> bytes{};
    const uint version = 0x534e0002u;
    std::memcpy(bytes.data(), &version, sizeof(version));
    std::memcpy(bytes.data() + 4, &serial, sizeof(serial));
    std::memcpy(bytes.data() + 8, &next, sizeof(next));
    const auto* game = reinterpret_cast<const unsigned char*>(&state.header);
    const size_t stageAt = offsetof(Game, stage), afterAt = offsetof(Game, treeSteps);
    std::memcpy(bytes.data() + 12, game, stageAt);
    std::memcpy(bytes.data() + 12 + stageAt, &state.header.trees[0], sizeof(uint));
    std::memcpy(bytes.data() + 12 + stageAt + sizeof(uint), game + afterAt, sizeof(Game) - afterAt);
    std::memcpy(bytes.data() + 12 + sizeof(Game) - STAGE_BLOCK, state.cells, sizeof(state.cells));
    uint hash = 2166136261u;
    for (size_t i = 0; i + sizeof(uint) < bytes.size(); ++i) hash = (hash ^ bytes[i]) * 16777619u;
    std::memcpy(bytes.data() + bytes.size() - sizeof(uint), &hash, sizeof(hash));
    return {bytes.begin(), bytes.end()};
}

static void writeTestDatabase(const std::filesystem::path& path,
                              const std::vector<std::pair<uint, std::vector<unsigned char>>>& items) {
    MDB_env* raw = nullptr;
    require(!mdb_env_create(&raw), "Cannot create upgrade test environment");
    std::unique_ptr<MDB_env, decltype(&mdb_env_close)> env(raw, mdb_env_close);
    require(!mdb_env_set_mapsize(raw, 8u << 20), "Cannot size upgrade test environment");
    const auto name = path.u8string();
    require(!mdb_env_open(raw, reinterpret_cast<const char*>(name.c_str()), MDB_NOSUBDIR, 0600),
            "Cannot open upgrade test environment");
    MDB_txn* handle = nullptr;
    require(!mdb_txn_begin(raw, nullptr, 0, &handle), "Cannot start upgrade test transaction");
    MDB_dbi db{};
    require(!mdb_dbi_open(handle, nullptr, MDB_CREATE, &db), "Cannot open upgrade test database");
    for (const auto& item : items) {
        uint slot = item.first;
        std::vector<unsigned char> bytes = item.second;
        MDB_val key{sizeof(slot), &slot};
        MDB_val data{bytes.size(), bytes.data()};
        require(!mdb_put(handle, db, &key, &data, 0), "Cannot stage upgrade record");
    }
    require(!mdb_txn_commit(handle), "Cannot commit upgrade records");
}

static void checkUpgrade(const std::filesystem::path& path, const GameState& sample) {
    GameState state = sample;
    std::fill(std::begin(state.cells), std::end(state.cells), 0u);
    state.header.stage = 5;
    state.header.shedCount = 3;
    state.header.treeCount = 1;
    state.header.trees[0] = 8 * COLS + 24;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) state.cells[state.header.trees[0] + y * COLS + x] = TREE_CELL;
    state.header.undoCount = 0;
    // Slot zero holds the even serial, matching the current ring layout.
    writeTestDatabase(path, {{0u, stageRecord(state, 6u, 0u)}});
    Progress upgraded(path);
    require(upgraded.load() && !upgraded.error(), "A version two save must be upgraded");
    const auto& g = upgraded.state().header;
    require(g.stage == 1 && g.treeCount == 1 && g.trees[0] == state.header.trees[0] &&
            g.shedCount == StageSheds(1) - 1 && g.head == state.header.head &&
            g.length == state.header.length &&
            upgraded.state().cells[state.header.trees[0]] == TREE_CELL,
            "The upgraded save lost its board or tree");
    upgraded.observe(state);
    require(!upgraded.error(), "Cannot save after the version two upgrade");
    std::puts("Save upgrade passed (version two board, tree centre, next write).");
}

static void checkProgress(Gpu& gpu, bool capture) {
    wchar_t path[MAX_PATH]{};
    require(GetTempFileNameW(std::filesystem::temp_directory_path().c_str(), L"sgp", 0, path) != 0,
            "Cannot allocate a temporary save");
    const std::filesystem::path database = std::wstring(path) + L".mdb";
    const std::filesystem::path legacy = std::wstring(path) + L".bin";
    struct Cleanup {
        std::filesystem::path temp, database, legacy;
        ~Cleanup() {
            DeleteFileW(temp.c_str());
            DeleteFileW(database.c_str());
            DeleteFileW((database.wstring() + L"-lock").c_str());
            DeleteFileW(legacy.c_str());
        }
    } cleanup{path, database, legacy};

    std::vector<GameState> frames;
    gpu.trackProgress();

    gpu.submit({0, NONE, ACTION_INIT, 1234});
    Frame forward{50, RIGHT};
    forward.speedOffset = PACE_MAX - 100;
    forward.heldDirection = RIGHT + 1;
    for (uint i = 0; i < 5; ++i) gpu.submit(forward);
    gpu.drainProgress(frames, true);
    require(frames.size() == 6, "Lost asynchronous progress frames");
    checkRecovery(database, legacy, frames);
    DeleteFileW(database.c_str());
    DeleteFileW(legacy.c_str());
    DeleteFileW((database.wstring() + L"-lock").c_str());
    require(!std::filesystem::exists(database) && !std::filesystem::exists(legacy),
            "Cannot reset recovery fixtures");
    checkUpgrade(database, frames.front());
    DeleteFileW(database.c_str());
    DeleteFileW((database.wstring() + L"-lock").c_str());
    require(!std::filesystem::exists(database), "Cannot reset upgrade fixtures");
    Progress progress(database);
    require(!progress.load() && !progress.error(), "An empty file must start a new session");
    for (const auto& state : frames) progress.observe(state);
    require(!progress.error() && progress.state().header.score == 1 && progress.state().header.undoCount == 5,
            "The first apple was not saved");

    require(progress.load() && progress.state().header.undoCount == 5 &&
            progress.state().header.mode == PAUSED && !progress.state().header.safety && !progress.state().header.moving &&
            !std::memcmp(progress.state().cells, frames.back().cells, sizeof(GameState::cells)),
            "Restored board or history differs");
    auto frozenSave = progress.state();
    frozenSave.header.mode = FROZEN;
    progress.observe(frozenSave);
    require(progress.state().header.mode == FROZEN && progress.load() && progress.state().header.mode == PAUSED &&
            progress.state().header.undoCount == 5, "Frozen save did not restore to the pause menu");
    gpu.restoreState(progress.state());
    Snapshot restored{};
    gpu.submit({0, NONE, ACTION_CHECK_DISPLAY}, &restored);
    require(restored.state.header.mode == PAUSED && restored.state.header.score == 1 &&
            !restored.state.header.soundEvents, "Restored game should wait at the pause panel");
    checkImage(restored, "restored.ppm", capture);
    gpu.submit(forward, &restored);
    require(restored.state.header.mode == PAUSED && restored.state.header.head == frames.back().header.head,
            "A move dismissed the panel with safety disabled");
    gpu.submit({0, NONE, ACTION_SPACE}, &restored);
    require(restored.state.header.mode == FROZEN, "Restored game resumed on menu close");
    gpu.submit({0, NONE, ACTION_START}, &restored);
    require(restored.state.header.mode == PLAYING, "Resume action did not restart the restored game");
    progress.observe(restored.state);
    std::vector<GameState> framesAfterResume;
    gpu.drainProgress(framesAfterResume, true);
    require(progress.undo() && progress.state().header.undoCount == 4 && !progress.state().header.score &&
            progress.state().header.best == 1 && progress.state().header.treeSteps == 4, "Cannot undo an apple");
    gpu.restoreState(progress.state());
    gpu.submit({0, NONE, ACTION_START}, &restored);
    gpu.drainProgress(framesAfterResume, true);
    gpu.submit(forward);
    std::vector<GameState> replay;
    gpu.drainProgress(replay, true);
    require(replay.size() == 1 && replay[0].header.seed == frames.back().header.seed &&
            !std::memcmp(replay[0].cells, frames.back().cells, sizeof(GameState::cells)),
            "Replaying a move changed the random drop");
    Frame turn = forward;
    turn.direction = UP;
    turn.heldDirection = UP + 1;
    turn.hover = 6;
    gpu.restoreState(progress.state());
    gpu.submit({0, NONE, ACTION_START}, &restored);
    Snapshot branch{};
    gpu.submit(turn, &branch);
    checkImage(branch, "undo-hover.ppm", capture);
    progress.observe(branch.state);
    require(progress.load() && progress.state().header.head == frames[4].header.head - COLS &&
            progress.state().header.undoCount == 5, "Save lost the new branch after undo");
    require(progress.undo() && progress.state().header.head == frames[4].header.head, "Undo followed an abandoned branch");

    for (uint mode : {PLAYING, PAUSED, FROZEN, FROZEN_MENU, LOST, WON}) {
        progress.observe(frames[0]);
        for (size_t i = 1; i < frames.size(); ++i) progress.observe(frames[i]);
        auto beforeUndo = progress.state();
        beforeUndo.header.mode = mode;
        progress.observe(beforeUndo);
        require(rewindGame(progress, gpu) && progress.state().header.mode == FROZEN,
                "Rewind did not enter unobstructed pause");
        const auto undone = progress.state();
        Frame released{50, NONE, 0, 0, 1000};
        for (unsigned i = 0; i < 4; ++i) gpu.submit(released, &restored);
        require(restored.state.header.mode == FROZEN && restored.state.header.head == undone.header.head &&
                restored.state.header.undoCount == undone.header.undoCount &&
                !std::memcmp(restored.state.cells, undone.cells, sizeof(undone.cells)),
                "Rewind hold advanced the board");
        gpu.submit({0, NONE, ACTION_START}, &restored);
        require(restored.state.header.mode == PLAYING, "Space did not resume after rewind");
    }
    std::puts("Rewind pause passed (playing, menu, frozen, frozen menu, lost, won, release and resume).");

    // A saved transition restores the new level without replaying the flash.
    GameState before = frames[1], after = frames[2];
    before.header.shedCount = 5;
    after.header.shedCount = 6;
    after.header.safety = 1;
    after.header.popupCursor = 1;
    progress.observe(frames[0]);
    progress.observe(before);
    progress.observe(after);
    require(progress.load() && progress.state().header.safety, "Save lost enabled safety");
    require(SnakeLevel(progress.state().header.shedCount) == 7 &&
            !progress.state().header.popupCursor && progress.undo() &&
            SnakeLevel(progress.state().header.shedCount) == 6 && !progress.state().header.popupCursor,
            "Save or rewind failed to restore the evolution level");

    // Reuse two valid boards to exercise wraparound without 1000 presents.
    progress.observe(frames[0]);
    for (uint i = 1; i <= HISTORY_LIMIT + 7; ++i) {
        auto move = frames[1 + (i % 2)];
        move.header.score = move.header.best = i;
        progress.observe(move);
    }
    require(progress.load() && progress.state().header.undoCount == HISTORY_LIMIT, "History did not wrap");
    for (uint i = 0; i < HISTORY_LIMIT; ++i)
        require(progress.undo() && progress.state().header.score == HISTORY_LIMIT + 6 - i,
                "Incorrect move at the history boundary");
    require(!progress.undo() && !progress.error(), "History exceeded 1000 steps");
    progress.observe(frames[1]);
    require(progress.state().header.undoCount == 1 && progress.undo(), "Undo capacity did not recover");
    std::puts("Progress passed (autosave, reload, rewind, replay, branch, 1000 steps).");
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
        Frame movement{50, direction, 0, 0, clock += 50};
        movement.heldDirection = 1 + (direction == NONE ? game.direction : direction);
        movement.speedOffset = PACE_MAX - 100;
        gpu.submit(movement, &shot);
        checkBoard(shot.state);
        const auto sounds = gpu.takeSoundEvents();
        if (game.soundEvents & SOUND_SHED)
            require(sounds.shedLevel == SnakeLevel(game.shedCount), "Incorrect evolution sound level");
        require(sounds.events == game.soundEvents,
                "Asynchronous sound delivery lost, duplicated or invented an event");
        for (uint i = 0; i < SOUND_COUNT; ++i) if (sounds.events & (1u << i))
            require(std::abs(sounds.pans[i] - (2.0f * game.soundColumns[SoundColumn(i)] / (COLS - 1) - 1)) < .001f,
                    "Asynchronous sound delivery detached an event from its position");
    };
    auto fixture = [](uint length, uint white) -> GameState {
        GameState state{};
        auto& g = state.header;
        g.mode = PLAYING;
        g.head = 8 * COLS + 24;
        g.direction = RIGHT;
        g.length = length;
        g.appleCount = 1 + white / 3;
        g.score = g.best = g.whiteEaten = white;
        g.seed = 1234;
        g.stage = 1;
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

    // Compare the gap between adjacent apples with an opaque apple at peak pulse.
    auto cluster = fixture(INITIAL_LENGTH, 0);
    cluster.cells[0] = 0;
    cluster.header.appleCount = 16;
    for (uint y = 3; y < 7; ++y)
        for (uint x = 6; x < 10; ++x) cluster.cells[y * COLS + x] = APPLE_CELL;
    load(cluster);
    Frame glowFrame{0, NONE, 0, 0, 1000};
    glowFrame.glowOffset = -100;
    // Probe the apple halo through bare tiles; dense foliage would bias the gap.
    glowFrame.grassOffset = -DEFAULT_GRASS;
    gpu.submit(glowFrame, &shot);
    const uint applePixel = (BOARD_Y + 4 * CELL_SIZE + CELL_SIZE / 2) * CANVAS_W + BOARD_X + 7 * CELL_SIZE + CELL_SIZE / 2;
    const uint gapPixel = applePixel + CELL_SIZE / 2;
    const uint fruit = shot.rgba[applePixel], dark = shot.rgba[gapPixel] & 255;
    for (int offset : {0, 100}) {
        glowFrame.glowOffset = offset;
        gpu.submit(glowFrame, &shot);
        checkImage(shot, offset ? "cluster-wide.ppm" : "cluster.ppm", capture);
        uint gap = shot.rgba[gapPixel] & 255;
        std::printf("SDR apple cluster at %d%%: gap %u, fruit %u\n", 100 + offset, gap, fruit & 255);
        require(shot.rgba[applePixel] == fruit && gap > dark && gap * 2 < (fruit & 255),
                "Dense SDR halos must stay below half the white apple center intensity");
    }

    load(haloScene());
    gpu.submit({0, NONE, 0, 0, 500}, &shot);
    checkImage(shot, "halo-scene.ppm", capture);
    // Measure the tile halo without foliage covering the junction probes.
    Frame haloProbe{0, NONE, 0, 0, 500};
    haloProbe.grassOffset = -DEFAULT_GRASS;
    gpu.submit(haloProbe, &shot);
    auto redAt = [&](uint x) { return shot.rgba[189 * CANVAS_W + x] & 255; };
    require(redAt(220) > 6 && 200 * redAt(220) > 85 * (redAt(214) + redAt(226)),
            "Sharp SDR apple halo boundary");

    auto pairGlow = fixture(INITIAL_LENGTH, 0);
    pairGlow.cells[0] = 0;
    pairGlow.cells[4 * COLS + 7] = APPLE_CELL | RED;
    pairGlow.cells[4 * COLS + 8] = APPLE_CELL | BLUE;
    pairGlow.header.appleCount = 2;
    load(pairGlow);
    glowFrame.glowOffset = -100;
    gpu.submit(glowFrame, &shot);
    uint offGap = shot.rgba[gapPixel];
    glowFrame.glowOffset = 0;
    gpu.submit(glowFrame, &shot);
    const uint blend = shot.rgba[gapPixel];
    require((blend & 255) > (offGap & 255) && ((blend >> 16) & 255) > ((offGap >> 16) & 255),
            "Adjacent apples did not blend both halo colors");
    checkImage(shot, "mixed-glow.ppm", capture);

    auto bottom = fixture(INITIAL_LENGTH, 0);
    bottom.header.safety = 1;
    bottom.header.direction = DOWN;
    bottom.header.head = 15 * COLS + 24;
    for (uint& value : bottom.cells) if (value <= INITIAL_LENGTH) value = 0;
    for (uint age = 1; age <= INITIAL_LENGTH; ++age)
        bottom.cells[bottom.header.head - (INITIAL_LENGTH - age) * COLS] = age;
    load(bottom);
    step(DOWN);
    require(game.head == 16 * COLS + 24 && game.mode == PLAYING, "New bottom row is inaccessible");
    step(DOWN);
    require(game.head == 16 * COLS + 24 && game.soundEvents == SOUND_BLOCK, "Bottom boundary moved");
    checkImage(shot, "bottom-row.ppm", capture);

    // The stage selects the skin; the level only drives the endless halo.
    auto appearance = fixture(INITIAL_LENGTH, 0);
    const uint sampleX = BOARD_X + 20 * CELL_SIZE + CELL_SIZE / 2;
    const uint sampleY = BOARD_Y + 8 * CELL_SIZE + CELL_SIZE / 2;
    std::array<uint, STAGE_COUNT> scales{};
    for (uint stage = 1; stage <= STAGE_COUNT; ++stage) {
        appearance.header.stage = stage;
        appearance.header.shedCount = 0;
        load(appearance);
        // Hide foliage so the stage chart capture shows bare scales.
        Frame chart{0, NONE, 0, 0, clock};
        chart.grassOffset = -DEFAULT_GRASS;
        gpu.submit(chart, &shot);
        checkImage(shot, ("stage-skin-" + std::to_string(stage) + ".ppm").c_str(), capture);
        require(game.score == 0 && game.length == INITIAL_LENGTH && game.head == appearance.header.head &&
                !game.popupCursor && !game.soundEvents && !std::memcmp(appearance.cells, shot.state.cells, sizeof(appearance.cells)),
                "A cosmetic stage changed the board or replayed the upgrade");
        // Read the scale color without foliage in front of the sampled pixel.
        scales[stage - 1] = shot.rgba[sampleY * CANVAS_W + sampleX];
    }
    for (uint i = 1; i < STAGE_COUNT; ++i)
        require(scales[i] != scales[i - 1], "A stage failed to change the scale color");
    require(AdvanceFlow(1234, 50, -100, 20) == 1234 && AdvanceFlow(0, 50, 100, 10) == 100000 &&
            AdvanceFlow(0, 50, 0, 11) == 55000 && AdvanceFlow(0, 50, 0, 20) == 100000 &&
            AdvanceFlow(FLOW_PERIOD - 1000, 2, 0, 10) == 1000, "Spectrum speed or wrap failed");
    require(FlowSteps(1, 1) == 10 && FlowSteps(STAGE_COUNT, 1) == 10 &&
            FlowSteps(STAGE_COUNT, 51) == 60 && FlowSteps(STAGE_COUNT, 400) == 60 &&
            FlowSteps(STAGE_COUNT - 1, 51) == 10, "Endless spectrum speed did not grow and cap");
    // Pace steps from half speed on the first stage to full speed, then one point
    // per endless level up to the shared 300% ceiling.
    require(StageSpeedPercent(1, 1) == 50 && StageSpeedPercent(2, 20) == 58 &&
            StageSpeedPercent(3, 7) == 66 && StageSpeedPercent(FIXED_STAGES, 20) == 91 &&
            StageSpeedPercent(STAGE_COUNT, 1) == 100 && StageSpeedPercent(STAGE_COUNT, 201) == 300 &&
            StageSpeedPercent(STAGE_COUNT, 900) == PACE_MAX, "Stage pace curve is wrong");
    require(MovementUnits(50, 0, false, 50) == 2500 && MovementUnits(50, 0, false, 100) == 5000 &&
            MovementUnits(50, 200, false, 300) == 15000 && MovementUnits(50, 200, false, 0) == 15000 &&
            MovementUnits(50, 50, true, 50) == 2500, "Stage pace did not scale the slider percent");
    // Half pace on the first stage: the same board needs two more frames per move.
    auto paced = fixture(INITIAL_LENGTH, 0);
    paced.header.moving = 1;
    paced.cells[paced.header.head + 1] = 0;
    load(paced);
    Frame slow{50, NONE, 0, 0, clock += 50};
    slow.heldDirection = 1 + RIGHT;
    slow.pacePercent = uint(StageSpeedPercent(1, 1));
    for (uint i = 0; i < 5; ++i) gpu.submit(slow, &shot);
    require(game.head == paced.header.head, "Half pace advanced before the full interval");
    gpu.submit(slow, &shot);
    checkBoard(shot.state);
    require(game.head == paced.header.head + 1, "Half pace never advanced the snake");
    // Fixed stages never draw the halo, even right before the clear.
    appearance.header.stage = 1;
    appearance.header.shedCount = StageSheds(1) - 1;
    load(appearance);
    Frame prism{0, NONE, 0, 0, clock};
    // Compare prism colors without foliage in front of the sampled pixels.
    prism.grassOffset = -DEFAULT_GRASS;
    prism.auraOffset = -100;
    gpu.submit(prism, &shot);
    const uint fixedDark = shot.rgba[(sampleY + 12) * CANVAS_W + sampleX];
    prism.auraOffset = 100;
    gpu.submit(prism, &shot);
    require(fixedDark == shot.rgba[(sampleY + 12) * CANVAS_W + sampleX],
            "A fixed stage drew the endless halo");
    // The endless stage always wears the full spectrum skin.
    appearance.header.stage = STAGE_COUNT;
    appearance.header.shedCount = 0;
    load(appearance);
    prism.auraOffset = 0;
    gpu.submit(prism, &shot);
    const uint bodyPixel = sampleY * CANVAS_W + sampleX + 11;
    const uint halo = (sampleY + 12) * CANVAS_W + sampleX;
    const uint initialColor = shot.rgba[bodyPixel];
    auto haloIntensity = [&] {
        uint pixel = shot.rgba[halo];
        return (pixel & 255) + ((pixel >> 8) & 255) + ((pixel >> 16) & 255);
    };
    const uint initialHalo = haloIntensity();
    const uint initialTint = shot.rgba[halo];
    prism.auraOffset = -100;
    gpu.submit(prism, &shot);
    const uint unlitHalo = haloIntensity();
    prism.auraOffset = 100;
    gpu.submit(prism, &shot);
    require(unlitHalo < initialHalo && initialHalo < haloIntensity() && initialColor == shot.rgba[bodyPixel],
            "Snake glow must change the halo independently of the scales");
    prism.auraOffset = 0;
    prism.flowPhase = FLOW_PERIOD / 2;
    gpu.submit(prism, &shot);
    require(initialColor != shot.rgba[bodyPixel] && initialTint != shot.rgba[halo] &&
            !std::memcmp(appearance.cells, shot.state.cells, sizeof(appearance.cells)),
            "Spectrum flow must recolor the snake and halo without moving the snake");
    // Level ups widen and brighten the same halo, and speed the spectrum up.
    prism.flowPhase = 0;
    uint priorHalo = 0, priorEdge = 0;
    for (uint level : {1u, 4u, 8u, 16u, 30u}) {
        appearance.header.shedCount = level - 1;
        load(appearance);
        gpu.submit(prism, &shot);
        // The prism frame hides foliage, so it also feeds the stage chart.
        checkImage(shot, ("endless-" + std::to_string(level) + ".ppm").c_str(), capture);
        const uint glow = haloIntensity();
        const uint edge = shot.rgba[(sampleY + 30) * CANVAS_W + sampleX];
        if (level > 1)
            require(glow > priorHalo && edge > priorEdge,
                    "Endless halo did not widen and brighten with the level");
        priorHalo = glow;
        priorEdge = edge;
    }
    std::puts("Stage skins and the endless halo passed (skins, flow, freeze, wrap, halo).");
    load(skinLightScene());
    Frame pearlFrame{0, NONE, 0, 0, 500};
    gpu.submit(pearlFrame, &shot);
    checkImage(shot, "pearl-light.ppm", capture);
    // Compare reflections without foliage covering the sampled surfaces.
    pearlFrame.grassOffset = -DEFAULT_GRASS;
    gpu.submit(pearlFrame, &shot);
    auto shellProbes = [&] {
        auto pixel = [&](uint x, uint y) { return shot.rgba[y * CANVAS_W + x] & 255; };
        return std::array{pixel(784, 380), pixel(604, 421), pixel(604, 332), pixel(604, 380)};
    };
    const auto litShell = shellProbes();
    pearlFrame.glowOffset = -100;
    gpu.submit(pearlFrame, &shot);
    const auto darkShell = shellProbes();
    require(litShell[0] > darkShell[0] && litShell[1] > darkShell[1] && litShell[2] > darkShell[2] &&
            litShell[3] == darkShell[3], "SDR shell reflection missed a surface or brightened its source");
    pearlFrame.glowOffset = 0;
    pearlFrame.timeMs = 1500;
    gpu.submit(pearlFrame, &shot);
    require(shellProbes()[1] < litShell[1], "SDR shell reflection did not pulse");
    load(appleLightScene());
    Frame orchardFrame{0, NONE, 0, 0, 500};
    gpu.submit(orchardFrame, &shot);
    checkImage(shot, "apple-reflection.ppm", capture);
    // Compare apple lighting without foliage covering the sampled surfaces.
    orchardFrame.grassOffset = -DEFAULT_GRASS;
    gpu.submit(orchardFrame, &shot);
    auto orchardSamples = [&] {
        auto pixel = [&](uint x, uint y) { return shot.rgba[y * CANVAS_W + x]; };
        return std::array{pixel(784, 380), pixel(604, 352), pixel(604, 421),
                          pixel(604, 380), pixel(604, 190)};
    };
    auto lampsOn = orchardSamples();
    orchardFrame.glowOffset = -100;
    gpu.submit(orchardFrame, &shot);
    auto lampsOff = orchardSamples();
    for (uint i = 0; i < lampsOn.size(); ++i)
        require((lampsOn[i] != lampsOff[i]) == (i < 3),
                "Apple light missed foliage, skin or scales, or leaked onto a pickup or distant tile");
    orchardFrame.glowOffset = 0;
    orchardFrame.timeMs += 1000;
    gpu.submit(orchardFrame, &shot);
    require(orchardSamples()[2] != lampsOn[2], "Apple reflection did not pulse");
    load(lightingScene());
    Frame lightFrame{0, NONE, 0, 0, 1000};
    gpu.submit(lightFrame, &shot);
    checkImage(shot, "light-scene.ppm", capture);
    // Probe bare tiles and leaves without foliage covering the samples.
    lightFrame.grassOffset = -DEFAULT_GRASS;
    gpu.submit(lightFrame, &shot);
    auto reflection = [&] {
        auto pixel = [&](uint x, uint y) { return shot.rgba[y * CANVAS_W + x]; };
        return std::array{pixel(424, 361), pixel(748, 344), pixel(640, 452),
                          pixel(532, 380), pixel(424, 210)};
    };
    const auto lit = reflection();
    lightFrame.flowPhase = FLOW_PERIOD / 2;
    gpu.submit(lightFrame, &shot);
    const auto shifted = reflection();
    lightFrame.auraOffset = -100;
    gpu.submit(lightFrame, &shot);
    const auto darkScene = reflection();
    for (uint i = 0; i < lit.size(); ++i) {
        require(i < 3 ? lit[i] != shifted[i] && lit[i] != darkScene[i] :
                          lit[i] == shifted[i] && lit[i] == darkScene[i],
                "SDR reflection failed to follow the prism or leaked onto distant tiles or fruit");
    }
    std::puts("SDR prism reflections passed (tiles, leaves, edible skin, isolated fruit and falloff).");
    auto pausedSafe = fixture(INITIAL_LENGTH, 0);
    pausedSafe.header.mode = PAUSED;
    pausedSafe.header.safety = 1;
    load(pausedSafe);
    Frame resumeKey{0, NONE, 0, 0, clock};
    resumeKey.language = LANG_ZH;
    resumeKey.heldDirection = UP + 1;
    gpu.submit(resumeKey, &shot);
    require(game.mode == PAUSED, "A stale held direction resumed play");
    checkImage(shot, "safe-zh.ppm", capture);
    gpu.submit({0, NONE, ACTION_ESCAPE}, &shot);
    require(game.mode == FROZEN && game.head == pausedSafe.header.head, "Safety menu close moved the snake");
    resumeKey.direction = UP;
    gpu.submit(resumeKey, &shot);
    require(game.mode == PLAYING && game.head == pausedSafe.header.head - COLS &&
            (game.soundEvents & SOUND_RESUME), "Safety move did not resume and step");
    auto manual = fixture(INITIAL_LENGTH, 0);
    manual.header.safety = 1;
    load(manual);
    auto hold = [&](uint direction, uint actions = 0) {
        Frame frame{50, NONE, actions, 0, clock += 50};
        frame.heldDirection = direction == NONE ? 0 : direction + 1;
        frame.speedOffset = 50;
        gpu.submit(frame, &shot);
    };
    for (int i = 0; i < 4; ++i) hold(NONE);
    require(game.head == manual.header.head && !game.elapsedUnits, "Manual movement without a key");
    hold(RIGHT);
    hold(RIGHT);
    require(game.head == manual.header.head + 1 && game.elapsedUnits == 5000, "Manual first step or speed");
    hold(RIGHT);
    require(game.head == manual.header.head + 1, "Manual repeat started too soon");
    hold(RIGHT);
    hold(NONE);
    hold(NONE);
    require(game.head == manual.header.head + 2 && !game.elapsedUnits, "Key release did not stop movement");
    hold(LEFT);
    require(game.head == manual.header.head + 2, "Manual reverse must be ignored");
    hold(UP);
    require(game.head == manual.header.head + 2 - COLS, "Manual turn failed");
    gpu.takeSoundEvents();
    std::puts("Manual movement passed (idle, hold, speed, release, reverse, turn).");

    auto beforeQuickTurn = shot.state;
    Frame quick{1, RIGHT, 0, 0, ++clock};
    quick.heldDirection = RIGHT + 1;
    gpu.submit(quick, &shot);
    require(game.head == manual.header.head + 3 - COLS && !game.elapsedUnits, "Safety turn waited for the hold interval");
    hold(RIGHT);
    require(game.head == manual.header.head + 3 - COLS && game.elapsedUnits == 5000, "Safety hold did not restart its timer");
    gpu.takeSoundEvents();
    load(beforeQuickTurn);
    hold(NONE, ACTION_SAFETY);
    hold(NONE);
    require(!game.safety && game.head == manual.header.head + 2 - 2 * COLS, "Automatic movement after disabling safety");
    Frame tap{50, RIGHT, 0, 0, clock += 50};
    tap.speedOffset = 50;
    gpu.submit(tap, &shot);
    hold(NONE);
    require(game.direction == RIGHT && game.head == manual.header.head + 3 - 2 * COLS, "Short turn was lost");
    hold(LEFT);
    hold(LEFT);
    require(game.head == manual.header.head + 4 - 2 * COLS, "Reverse stopped automatic movement");
    hold(NONE, ACTION_SAFETY);
    require(game.safety && !game.moving, "Safety did not restore manual movement");
    gpu.takeSoundEvents();

    auto rapid = fixture(INITIAL_LENGTH, 0);
    rapid.header.moving = 1;
    load(rapid);
    for (uint key : {UP, UP, DOWN, LEFT, UP}) {
        Frame press{0, key, 0, 0, clock};
        gpu.submit(press, &shot);
    }
    uint expected = rapid.header.head;
    for (uint turn : {UP, LEFT, UP}) {
        hold(NONE);
        hold(NONE);
        expected -= turn == UP ? COLS : 1;
        require(game.head == expected && game.direction == turn, "Rapid turns were dropped or reordered");
    }
    require(!game.turnState, "A duplicate or reverse press occupied a turn slot");
    gpu.takeSoundEvents();

    for (uint obstacle : {SKIN_CELL | (2u << DECAY_SHIFT) | 1u, INITIAL_LENGTH - 2, 0u}) {
        auto danger = fixture(INITIAL_LENGTH, 0);
        danger.header.safety = 1;
        danger.header.treeSteps = 4;
        if (!obstacle) {
            for (uint& value : danger.cells) if (value && value < CELL_COUNT) value = 0;
            danger.header.head = 9 * COLS - 1;
            for (uint i = 0; i < INITIAL_LENGTH; ++i) danger.cells[danger.header.head - i] = INITIAL_LENGTH - i;
        } else {
            // Lift the segment two cells behind the head into the cell it faces,
            // so the body stays complete while the head would hit itself.
            if (obstacle == INITIAL_LENGTH - 2) danger.cells[danger.header.head - 2] = 0;
            danger.cells[danger.header.head + 1] = obstacle;
        }
        load(danger);
        step();
        require(game.soundEvents == SOUND_BLOCK && game.mode == PLAYING && !game.undoCount &&
                !std::memcmp(danger.cells, shot.state.cells, sizeof(danger.cells)),
                "Safety failed to preserve the board at a collision");
        hold(NONE);
        hold(RIGHT, ACTION_SAFETY);
        require(!game.safety && game.mode == LOST && game.soundEvents == SOUND_LOST,
                "Disabling safety failed to restore fatal collisions");
        gpu.takeSoundEvents();
    }
    std::puts("Safety passed (wall, self, skin, block sound and toggle).");

    auto orchard = fixture(INITIAL_LENGTH, 0);
    const uint center = 8 * COLS + 26;
    orchard.header.treeCount = 1;
    orchard.header.trees[0] = center;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            orchard.cells[center + y * COLS + x] = TREE_CELL;
    orchard.header.treeSteps = 4;
    load(orchard);
    step();
    require(game.mode == LOST && game.treeSteps == 4 && game.appleCount == 1, "Tree collision");

    // Replay the same seed with different contents at the winning location.
    orchard.header.safety = 1;
    load(orchard);
    step();
    require(game.mode == PLAYING && game.head == orchard.header.head && game.soundEvents == SOUND_BLOCK &&
            !game.undoCount && game.treeSteps == 4, "Safety failed to block the tree");
    step();
    require(!game.soundEvents && game.treeSteps == 4, "Blocked key repeated");
    step(UP);
    require(game.head == orchard.header.head - COLS && game.undoCount == 1, "Cannot turn away from obstacle");
    orchard.header.direction = UP;
    load(orchard);
    step();
    require(game.mode == PLAYING && !game.treeSteps && game.appleCount == 2, "Missing tree drop");
    uint fruitCell = 1;
    while (fruitCell < CELL_COUNT && shot.state.cells[fruitCell] != APPLE_CELL) ++fruitCell;
    require(fruitCell < CELL_COUNT, "Expected a white tree apple");
    step();
    step();
    require(!game.treeSteps && game.head == orchard.header.head - COLS,
            "Manual repeat delay advanced the tree or snake");
    for (uint i = 0; i < 4; ++i) step();
    require(game.treeSteps == 4 && game.appleCount == 2, "Premature second tree drop");
    step();
    require(!game.treeSteps && (game.appleCount == 3 || shot.state.cells[fruitCell] == GREEN_APPLE),
            "Missing second tree drop");
    for (uint skin : {SKIN_CELL | (2u << DECAY_SHIFT) | 1u, ROTTEN_CELL | 1u}) {
        auto state = orchard;
        state.cells[fruitCell] = skin;
        load(state);
        step();
        require(shot.state.cells[fruitCell] == GREEN_APPLE && game.appleCount == 2,
                "Tree must turn skin into a green apple");
    }
    for (uint level = WHITE; level <= RED; ++level) {
        auto state = orchard;
        state.cells[fruitCell] = APPLE_CELL | level;
        state.header.appleCount = 2;
        load(state);
        step();
        require(shot.state.cells[fruitCell] == (APPLE_CELL | std::min(level + 1, RED)) &&
                game.appleCount == 2, "Tree upgrade or red cap failed");
    }
    std::puts("Apple tree passed (collision, skin, six levels, repeat).");

    // Each tree stocks its own fruit: three barren trees all receive one in the
    // same period, and a tree holding a ripe apple sits the period out.
    auto grove = fixture(INITIAL_LENGTH, 0);
    const uint spots[3] = {4 * COLS + 5, 4 * COLS + 15, 12 * COLS + 25};
    grove.header.treeCount = 3;
    for (uint i = 0; i < 3; ++i) {
        grove.header.trees[i] = spots[i];
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) grove.cells[spots[i] + y * COLS + x] = TREE_CELL;
    }
    auto ringApples = [&](uint tree) {
        const int tx = int(tree % COLS), ty = int(tree / COLS);
        uint count = 0;
        for (uint c = 0; c < CELL_COUNT; ++c) {
            if ((shot.state.cells[c] & CELL_KIND_MASK) != APPLE_CELL) continue;
            if (std::max(std::abs(int(c % COLS) - tx), std::abs(int(c / COLS) - ty)) <= int(FRUIT_RADIUS))
                ++count;
        }
        return count;
    };
    grove.header.treeSteps = 4;
    load(grove);
    step();
    require(game.appleCount == 4, "Each tree must stock its own fruit");
    for (uint i = 0; i < 3; ++i) require(ringApples(spots[i]) == 1, "A tree stayed barren");

    auto ripe = grove;
    ripe.cells[spots[1] + 2 * COLS] = APPLE_CELL | RED;
    ripe.header.appleCount = 2;
    load(ripe);
    step();
    require(game.appleCount == 4 && ringApples(spots[1]) == 1,
            "A tree with a ripe apple must not drop another");
    std::puts("Orchard independence passed (per-tree refill, ripe tree idles).");

    // Capture the wider orchard: six trunks, each with its own fruit after a
    // single period, on a stage that already shows the meadow.
    auto poster = fixture(INITIAL_LENGTH, 0);
    const uint orchardSpots[6] = {4 * COLS + 6, 4 * COLS + 16, 7 * COLS + 28,
                                  9 * COLS + 6, 13 * COLS + 13, 13 * COLS + 22};
    poster.header.stage = 6;
    poster.header.treeCount = 6;
    for (uint i = 0; i < 6; ++i) {
        poster.header.trees[i] = orchardSpots[i];
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) poster.cells[orchardSpots[i] + y * COLS + x] = TREE_CELL;
    }
    poster.header.treeSteps = 4;
    load(poster);
    step();
    Frame orchardShot{0, NONE, 0, 0, clock};
    orchardShot.language = LANG_ZH;
    orchardShot.grassScaleOffset = GrassScaleForStage(poster.header.stage, 1) - DEFAULT_GRASS_SCALE;
    gpu.submit(orchardShot, &shot);
    checkImage(shot, "orchard-zh.ppm", capture);

    // Force the global refill onto the only solid segment, then eat it.
    auto green = fixture(INITIAL_LENGTH, 1);
    for (auto& value : green.cells) if (!value) value = ROTTEN_CELL | 1u;
    green.cells[0] = ROTTEN_CELL | 1u;
    green.cells[green.header.head + 1] = APPLE_CELL;
    green.cells[green.header.head + 2] = SKIN_CELL | (10u << DECAY_SHIFT) | 1u;
    load(green);
    step();
    require(shot.state.cells[game.head + 1] == GREEN_APPLE && game.appleCount == 1,
            "A regular refill on solid skin must become a green apple");
    auto refill = shot.state;
    refill.cells[0] = 0;
    load(refill);
    step();
    require(game.score == 4 && game.best == 4 && game.length == INITIAL_LENGTH + 2 &&
            game.whiteEaten == 2 && game.appleCount == 1 && shot.state.cells[0] == APPLE_CELL &&
            game.soundEvents == AppleSound(GREEN), "Green apple scoring, bonus or refill failed");
    auto preview = orchard;
    preview.cells[0] = 0;
    for (uint level = WHITE; level <= RED; ++level) {
        preview.cells[4 * COLS + 9 + 3 * level] = APPLE_CELL | level;
        auto state = fixture(INITIAL_LENGTH, 0);
        state.cells[0] = 0;
        state.cells[state.header.head + 1] = APPLE_CELL | level;
        load(state);
        step();
        require(game.soundEvents == AppleSound(level), "Wrong pickup cue for apple level");
        const auto& pop = game.popups[0];
        require(game.score == (1u << level) && game.best == game.score && game.appleCount == 1 &&
                game.popupCursor == 1 && pop.level == level && pop.cell == game.head &&
                pop.timeMs == clock && game.whiteEaten == uint(level == WHITE), "Tier score or popup failed");
    }
    // Pickups on successive frames must retain separate origins.
    auto chain = fixture(INITIAL_LENGTH, 20);
    chain.cells[0] = chain.cells[1] = 0;
    chain.cells[chain.header.head + 1] = APPLE_CELL | RED;
    chain.cells[chain.header.head + 2] = APPLE_CELL | BLUE;
    load(chain);
    Frame burst{50, NONE, 0, 0, clock += 50};
    burst.speedOffset = 200;
    burst.heldDirection = RIGHT + 1;
    gpu.submit(burst);
    burst.timeMs = clock += 50;
    gpu.submit(burst, &shot);
    require(game.popupCursor == 2 && game.popups[0].cell == game.head - 1 &&
            game.popups[1].cell == game.head && game.score == 56, "Missing simultaneous score popups");
    const auto pair = gpu.takeSoundEvents();
    require(pair.events == (AppleSound(RED) | AppleSound(BLUE)) &&
            pair.pans[AppleIndex(RED)] < pair.pans[AppleIndex(BLUE)],
            "Consecutive apple levels lost a cue or its independent position");
    preview.header.appleCount = 6;
    load(preview);
    checkBoard(shot.state);
    checkImage(shot, "levels.ppm", capture);
    preview.header.popupCursor = 6;
    // One cell to the right of each apple, so the fade probe reads the text
    // against plain ground instead of the apple glyph.
    for (uint level = WHITE; level <= RED; ++level)
        preview.header.popups[level] = {4 * COLS + 10 + 3 * level, level, clock};
    load(preview);
    const uint plusX = BOARD_X + 10 * CELL_SIZE + CELL_SIZE / 2 - 9;
    auto plus = [&](uint y) { return shot.rgba.at(y * CANVAS_W + plusX) & 255; };
    require(plus(259) > 160, "Missing white score at the pickup");
    gpu.submit({0, NONE, 0, 0, clock + 240}, &shot);
    checkImage(shot, "points.ppm", capture);
    require(plus(226) > 150, "Score did not rise");
    gpu.submit({0, NONE, 0, 0, clock + 540}, &shot);
    const uint dim = plus(203);
    gpu.submit({0, NONE, 0, 0, clock + POPUP_MS}, &shot);
    require(dim > plus(203) + 10 && dim < 100, "Score did not fade and expire");
    std::puts("Six apple scores, floating text, overlapping pickups and refills passed.");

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
        fast.heldDirection = RIGHT + 1;
        gpu.submit(fast);
        gpu.submit(fast, &shot);
        const auto sounds = gpu.takeSoundEvents();
        require(sounds.events == SOUND_MOVE &&
                std::abs(sounds.pans[1] - (2.0f * (game.head % COLS) / (COLS - 1) - 1)) < .001f &&
                !gpu.takeSoundEvents().events,
                "Coalesced sound position did not come from the latest submission");
    }

    for (uint white : {0u, 1u, 2u, 4u, 5u, 8u}) {
        feed(fixture(INITIAL_LENGTH, white));
        require(game.mode == PLAYING && game.whiteEaten == white + 1 &&
                game.appleCount == 1 + (white + 1) / 3 && game.length == INITIAL_LENGTH + 1,
                "Expected an extra roll for every third white apple");
        require(game.soundEvents == (SOUND_APPLE | ((white + 1) % 3 == 0 ? SOUND_BONUS : 0)),
                "Apple or third-apple sound missing");
    }
    checkImage(shot, "apples.ppm", capture);
    std::puts("Apple rules passed (replacement, third, sixth and ninth white apples, free cells).");

    feed(fixture(SHED_LENGTH - 2, 13));
    require(game.length == SHED_LENGTH - 1 && !game.shedCount && !countKind(SKIN_CELL),
            "Shedding happened before the first length target");
    feed(fixture(SHED_LENGTH - 1, 14));
    require(game.mode == PLAYING && game.length == INITIAL_LENGTH && game.shedCount == 1 &&
            game.whiteEaten == 15 && game.score == 15 && game.appleCount == 6 &&
            countKind(SKIN_CELL) == SHED_LENGTH - INITIAL_LENGTH && !countKind(ROTTEN_CELL),
            "Reaching the first length target must shed and retain the leading body");
    require(game.soundEvents == (SOUND_APPLE | SOUND_BONUS | SOUND_SHED), "Shedding sound missing");
    // The fixture head sits at column 24 and the meal advances it by one, so the
    // shell fills the run just behind the retained body on the same row.
    const uint shedHead = 8 * COLS + 25;
    const uint shellCells = SHED_LENGTH - INITIAL_LENGTH;
    for (uint k = 0; k < shellCells; ++k) {
        const uint value = shot.state.cells[shedHead - INITIAL_LENGTH - shellCells + 1 + k];
        uint links = (k > 0 ? 1u << LEFT : 0) | (1u << RIGHT);
        require((value & SKIN_LINK_MASK) == (links << LINK_SHIFT) &&
                (value & CELL_KIND_MASK) == SKIN_CELL && (value & SKIN_AGE_MASK) == k + 1 &&
                Decay(value) == SKIN_DELAY + k + 1, "Wrong shed geometry or decay order");
    }
    for (uint age = 1; age <= INITIAL_LENGTH; ++age)
        require(shot.state.cells[shedHead - INITIAL_LENGTH + age] == age,
                "Shedding moved the retained body");
    checkImage(shot, "shed.ppm", capture);
    GameState shed = shot.state;
    // Skins follow the stage now, so a shed inside one stage keeps the palette and
    // only sweeps the cream flash from tail to head.
    std::vector<uint> midSweep;
    std::vector<uint> settled;
    for (uint ms = 40; ms <= EVOLUTION_MS; ms += 40) {
        if (!capture && ms % 200) continue;
        Frame sweep{0, NONE, 0, 0, clock + ms};
        sweep.grassOffset = -DEFAULT_GRASS;
        gpu.submit(sweep, &shot);
        checkImage(shot, ("sweep-" + std::to_string(ms) + ".ppm").c_str(), capture);
        if (ms == 400) midSweep = shot.rgba;
        if (ms == EVOLUTION_MS) settled = shot.rgba;
        require(game.shedCount == 1 && game.length == INITIAL_LENGTH && game.score == shed.header.score &&
                game.head == shed.header.head && game.undoCount == shed.header.undoCount,
                "Level sweep altered progress");
    }
    // Count the swept pixels on the retained body only, so the fruit halos and
    // the pumping popups cannot satisfy the check on their own.
    uint flashed = 0, bodyPixels = 0;
    const uint shellColumn = shedHead % COLS;
    for (uint y = BOARD_Y + 7 * CELL_SIZE; y < BOARD_Y + 10 * CELL_SIZE; ++y)
        for (uint x = BOARD_X + (shellColumn - INITIAL_LENGTH - 1) * CELL_SIZE;
             x < BOARD_X + (shellColumn + 1) * CELL_SIZE; ++x) {
            ++bodyPixels;
            flashed += midSweep[y * CANVAS_W + x] != settled[y * CANVAS_W + x];
        }
    std::printf("Shed flash: %u of %u body pixels differ mid sweep\n", flashed, bodyPixels);
    require(flashed > bodyPixels / 20, "Shedding must sweep a flash across the body");
    // The retained body keeps the stage palette once the sweep ends.
    load(shed);
    Frame quiet{0, NONE, 0, 0, clock + EVOLUTION_MS};
    quiet.grassOffset = -DEFAULT_GRASS;
    gpu.submit(quiet, &shot);
    uint drift = 0;
    for (uint y = BOARD_Y + 7 * CELL_SIZE; y < BOARD_Y + 10 * CELL_SIZE; ++y)
        for (uint x = BOARD_X + (shellColumn - INITIAL_LENGTH - 1) * CELL_SIZE;
             x < BOARD_X + (shellColumn + 1) * CELL_SIZE; ++x) {
            const uint index = y * CANVAS_W + x;
            drift += shot.rgba[index] != settled[index];
        }
    std::printf("Shed settle drift: %u pixels\n", drift);
    require(!drift, "Ending the sweep must not restyle the same stage skin");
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
    const uint skinCount = SHED_LENGTH - INITIAL_LENGTH;
    const uint shellStart = shedHead - INITIAL_LENGTH - skinCount + 1;
    require(game.mode == PLAYING && countKind(SKIN_CELL) == skinCount && !countKind(ROTTEN_CELL),
            "Skin must stay solid for the first 20 movements");
    step();
    require(countKind(SKIN_CELL) == skinCount - 1 && countKind(ROTTEN_CELL) == 1 &&
            (shot.state.cells[shellStart] & CELL_KIND_MASK) == ROTTEN_CELL,
            "The tail must start rotting after 20 movements");
    require(game.soundEvents == (SOUND_MOVE | SOUND_RIPEN), "First decay sound missing");
    require(game.soundColumns[6] == shellStart % COLS && game.soundColumns[1] == game.head % COLS,
            "Skin decay and movement lost their independent emitter positions");
    step();
    require(countKind(SKIN_CELL) == skinCount - 2 && countKind(ROTTEN_CELL) == 2,
            "Exactly one additional segment must rot per movement");
    require(game.soundEvents == SOUND_MOVE, "Decay sound repeated for every segment");
    for (uint i = 0; i < skinCount - 2; ++i) step();
    require(game.mode == PLAYING && !countKind(SKIN_CELL) && countKind(ROTTEN_CELL) == skinCount,
            "Every shed segment must eventually become edible");
    checkImage(shot, "rotten.ppm", capture);
    const uint pearl = shot.rgba.at(416 * CANVAS_W + BOARD_X + (shellStart % COLS + 2) * CELL_SIZE + CELL_SIZE / 2);
    require(std::abs(int(pearl & 255) - 89) <= 2 && (pearl & 255) == ((pearl >> 8) & 255) &&
            (pearl & 255) == ((pearl >> 16) & 255), "Unexpected edible skin brightness or tint");
    std::puts("Shedding passed (first target to five, retained path, 20-step delay, gradual decay, pause).");

    // Bite through the middle of a decayed shell, then inspect both faces. The
    // shell is authored here so its length does not depend on the shed target.
    auto cut = fixture(INITIAL_LENGTH, 0);
    const uint bite = cut.header.head - COLS;
    for (uint i = 1; i <= 15; ++i) {
        const uint links = (i > 1 ? 1u << LEFT : 0) | (i < 15 ? 1u << RIGHT : 0);
        cut.cells[bite - 8 + i] = ROTTEN_CELL | (links << LINK_SHIFT) | i;
    }
    load(cut);
    step(UP);
    require(game.head == bite && countKind(ROTTEN_CELL) == 14 &&
            shot.state.cells[bite-1] == cut.cells[bite-1] && shot.state.cells[bite+1] == cut.cells[bite+1],
            "Biting the middle changed the adjacent shell shapes");
    cut.cells[bite] = cut.cells[bite - 2] = 0;
    const uint isolated = bite - 1;
    const uint vertical = isolated - 2 * COLS;
    cut.cells[vertical] = ROTTEN_CELL | ((1u << UP | 1u << DOWN) << LINK_SHIFT) | 4u;
    cut.cells[vertical+2] = ROTTEN_CELL | ((1u << RIGHT | 1u << DOWN) << LINK_SHIFT) | 5u;
    load(cut);
    Frame bareTorn{0, NONE, 0, 0, clock};
    bareTorn.grassOffset = -DEFAULT_GRASS;
    gpu.submit(bareTorn, &shot);
    checkImage(shot, "torn.ppm", capture);
    auto edgePixels = [&](uint cell, int dx, int dy) {
        int cx = int((CANVAS_W - COLS * CELL_SIZE) / 2 + (cell % COLS) * CELL_SIZE + CELL_SIZE / 2);
        int cy = int(BOARD_Y + (cell / COLS) * CELL_SIZE + CELL_SIZE / 2);
        uint count = 0;
        for (int along = 11; along <= 16; ++along)
            for (int across = -7; across <= 7; ++across) {
                int x = cx + along * dx + across * dy;
                int y = cy + along * dy + across * dx;
                const uint pixel = shot.rgba[y * CANVAS_W + x];
                if ((pixel & 255) > 80 && (pixel & 255) == ((pixel >> 16) & 255)) ++count;
            }
        return count;
    };
    require(edgePixels(isolated, -1, 0) > 12 && edgePixels(isolated, 1, 0) > 12 &&
            edgePixels(bite + 1, -1, 0) > 12 && edgePixels(bite - 3, 1, 0) > 12 &&
            edgePixels(vertical, 0, -1) > 12 && edgePixels(vertical, 0, 1) > 12 &&
            edgePixels(vertical + 2, 1, 0) > 12 && edgePixels(vertical + 2, 0, 1) > 12,
            "Missing torn edges on a split, isolated segment or bend");
    std::puts("Torn shell passed (middle bite, horizontal, vertical, bend).");

    // Compare the same pixel next to one edible segment and a long shell.
    auto shell = fixture(INITIAL_LENGTH, 0);
    const uint middle = 8 * COLS + 8;
    for (uint i = 1; i <= 15; ++i) {
        const uint links = (i > 1 ? 1u << LEFT : 0) | (i < 15 ? 1u << RIGHT : 0);
        shell.cells[8 * COLS + i] = ROTTEN_CELL | (links << LINK_SHIFT) | i;
    }
    auto sampleHalo = [&](int radius, const char* name, int power = 100) {
        Frame frame{0, NONE, 0, 0, 0};
        frame.grassOffset = -DEFAULT_GRASS;
        frame.glowOffset = radius - 100;
        frame.glowPowerOffset = power - 100;
        gpu.submit(frame, &shot);
        if (name && capture) checkImage(shot, name, true);
        return shot.rgba.at(380 * CANVAS_W + 352) & 255;
    };
    load(shell);
    const uint off = sampleHalo(0, "skin-glow-off.ppm");
    const uint normal = sampleHalo(100, "skin-glow.ppm");
    const uint joint = shot.rgba.at(380 * CANVAS_W + 370) & 255;
    require(std::abs(int(joint) - int(normal)) <= 3, "Skin halo dipped at a joint");
    const uint wide = sampleHalo(200, "skin-glow-max.ppm");
    require(off < normal && normal < wide, "Edible skin ignored the glow radius");
    const uint playingSkin = shot.rgba.at(416 * CANVAS_W + 172);
    gpu.submit({0, NONE, ACTION_SPACE}, &shot);
    checkImage(shot, "skin-paused.ppm", capture);
    require(game.mode == PAUSED && (shot.rgba.at(416 * CANVAS_W + 172) & 255) < (playingSkin & 255),
            "Edible skin did not dim with the paused board");
    auto single = fixture(INITIAL_LENGTH, 0);
    single.cells[middle] = shell.cells[middle];
    load(single);
    require(std::abs(int(sampleHalo(100, "skin-single.ppm")) - int(normal)) <= 1 &&
            std::abs(int(sampleHalo(200, nullptr)) - int(wide)) <= 1,
            "Adjacent skin halos accumulated brightness");
    auto bend = fixture(INITIAL_LENGTH, 0);
    bend.cells[0] = 0;
    // Match the tile parity at both halo probes.
    constexpr uint separation = 8;
    bend.cells[middle - 2 + separation] = APPLE_CELL;
    for (uint i = 1; i <= 4; ++i) {
        uint across = (1u << RIGHT) | (i == 4 ? 0u : 1u << LEFT);
        uint down = (1u << UP) | (i == 4 ? 0u : 1u << DOWN);
        bend.cells[middle - i] = ROTTEN_CELL | (across << LINK_SHIFT) | (5 - i);
        bend.cells[middle + i * COLS] = ROTTEN_CELL | (down << LINK_SHIFT) | (5 + i);
    }
    bend.cells[middle] = ROTTEN_CELL | (((1u << LEFT) | (1u << DOWN)) << LINK_SHIFT) | 5;
    load(bend);
    const uint haloPixel = (BOARD_Y + 8 * CELL_SIZE + CELL_SIZE / 2 - 24) * CANVAS_W
                         + BOARD_X + 6 * CELL_SIZE + CELL_SIZE / 2;
    int lastSkin = -1, lastApple = -1;
    for (int power : {0, 100, 200}) {
        sampleHalo(100, nullptr, power);
        const int skin = shot.rgba[haloPixel] & 255;
        const int apple = shot.rgba[haloPixel + separation * CELL_SIZE] & 255;
        // The tile vignette shifts the two probe backgrounds by a count or two.
        if (!power) require(std::abs(skin - apple) <= 2, "Unequal red channel backgrounds under SDR halo probes");
        require(skin > lastSkin && apple > lastApple, "SDR food halo brightness did not increase");
        lastSkin = skin;
        lastApple = apple;
    }
    for (int radius : {100, 200}) {
        sampleHalo(radius, radius == 100 ? "skin-bend.ppm" : "skin-bend-wide.ppm");
        // Compare equal offsets from a straight section and a white apple.
        const int skin = shot.rgba[haloPixel] & 255;
        const int fruitHalo = shot.rgba[haloPixel + separation * CELL_SIZE] & 255;
        std::printf("SDR skin and apple halos at %d%%: %d, %d\n", radius, skin, fruitHalo);
        require(std::abs(skin - fruitHalo) <= 4, "Skin halo no longer matches white apple");
    }
    single.cells[middle] = SKIN_CELL | (10u << DECAY_SHIFT) | (shell.cells[middle] & (SKIN_LINK_MASK | SKIN_AGE_MASK));
    load(single);
    require(sampleHalo(200, nullptr) == off, "Solid skin emitted a food halo");
    std::puts("Skin glow passed (off, default, double radius, isolated, continuous, solid).");

    for (uint value : {SKIN_CELL | (2u << DECAY_SHIFT) | 1u, SKIN_CELL | (1u << DECAY_SHIFT) | 1u, ROTTEN_CELL | 1u}) {
        auto state = fixture(INITIAL_LENGTH, 2);
        state.cells[state.header.head + 1] = value;
        state.header.shedCount = 1;
        load(state);
        step();
        if (Decay(value) == 2) {
            require(game.mode == LOST && game.length == INITIAL_LENGTH && game.score == 2 &&
                    shot.state.cells[state.header.head + 1] == value && game.lostMs == clock,
                    "Solid skin must be a fatal obstacle");
            require(game.soundEvents == SOUND_LOST, "Solid skin collision sound missing");
        } else {
            require(game.mode == PLAYING && game.length == INITIAL_LENGTH + 1 && game.score == 3 &&
                    game.whiteEaten == 2 && game.appleCount == 2 && !countKind(SKIN_CELL) &&
                    !countKind(ROTTEN_CELL) && game.eatenCell == game.head && game.eatenMs == clock,
                    "Edible skin must grow the snake without increasing the white apple count");
            require(game.popupCursor == 1 && game.popups[0].level == WHITE &&
                    game.popups[0].cell == game.head && game.popups[0].timeMs == clock,
                    "Missing white +1 popup for edible skin");
            require((game.soundEvents & ~SOUND_RIPEN) == AppleSound(WHITE), "Edible skin must play the white apple cue");
            if (value == (ROTTEN_CELL | 1u)) {
                gpu.submit({0, NONE, 0, 0, clock + 240}, &shot);
                checkImage(shot, "skin-score.ppm", capture);
            }
        }
    }
    auto afterShed = fixture(SHED_LENGTH - 1, 2);
    afterShed.header.shedCount = 1;
    feed(afterShed);
    require(game.length == SHED_LENGTH && game.shedCount == 1, "Second shed occurred too early");
    auto repeated = fixture(INITIAL_LENGTH, 2);
    repeated.header.length = 29;
    repeated.header.head = 8 * COLS + 29;
    for (auto& cell : repeated.cells) if (cell && cell < CELL_COUNT) cell = 0;
    for (uint age = 1; age <= 29; ++age) repeated.cells[8 * COLS + age] = age;
    repeated.cells[repeated.header.head + 1] = ROTTEN_CELL | 1u;
    repeated.cells[10 * COLS + 30] = SKIN_CELL | (1u << ID_SHIFT) | (30u << DECAY_SHIFT) | 2u;
    repeated.header.shedCount = 1;
    load(repeated);
    step();
    require(game.length == INITIAL_LENGTH && game.shedCount == 2 && game.whiteEaten == 2 &&
            game.appleCount == 2 && countKind(SKIN_CELL) == 31 - INITIAL_LENGTH &&
            (shot.state.cells[8 * COLS + 1] & SKIN_ID_MASK) == (2u << ID_SHIFT) &&
            shot.state.cells[10 * COLS + 30] == (SKIN_CELL | (1u << ID_SHIFT) | (29u << DECAY_SHIFT) | 2u),
            "Eating skin must support repeated shedding and preserve earlier skins");
    gpu.submit({0, NONE, ACTION_RESET, 0, clock}, &shot);
    checkBoard(shot.state);
    require(game.mode == READY && game.length == INITIAL_LENGTH && game.appleCount == 1 &&
            !game.whiteEaten && !game.shedCount && !game.score && game.best == 3 &&
            !countKind(SKIN_CELL) && !countKind(ROTTEN_CELL), "Reset must clear all new rule state");

    // Exercise ages and decay values beyond eight bits on a serpentine path.
    for (uint goal : {28u, 274u, 530u}) {
        auto large = fixture(INITIAL_LENGTH, 0);
        std::fill(std::begin(large.cells), std::end(large.cells), 0u);
        large.header.shedCount = (goal - SHED_LENGTH) / 2;
        large.header.length = goal - 1;
        auto position = [](uint age) {
            uint y = (age - 1) / COLS, x = (age - 1) % COLS;
            return y * COLS + (y % 2 ? COLS - 1 - x : x);
        };
        large.header.head = position(goal - 1);
        large.header.direction = position(goal) > large.header.head ? RIGHT : LEFT;
        for (uint age = 1; age < goal; ++age) large.cells[position(age)] = age;
        large.cells[position(goal)] = APPLE_CELL;
        load(large);
        step();
        uint discarded = goal - INITIAL_LENGTH;
        uint last = shot.state.cells[position(discarded)];
        require(game.length == INITIAL_LENGTH && ShedLength(game.shedCount) == goal + 2 &&
                countKind(SKIN_CELL) == discarded && (last & SKIN_AGE_MASK) == discarded &&
                Decay(last) == SKIN_DELAY + discarded, "Progressive shed truncated age or countdown");
    }
    std::puts("Progressive shedding passed (29, 277, 533).");

    // The meadow grows with the campaign: 20% at stage one, then 80 percentage
    // points per fixed stage (20%, 100%, 180%, 260%, 340%, 420%). The endless
    // stage keeps 300% plus 10% per level until the 800% ceiling.
    require(GrassScaleForStage(1, 1) == GRASS_SCALE_START &&
            GrassScaleForStage(1, 1) == 20 &&
            GrassScaleForStage(1, 19) == GRASS_SCALE_START &&
            GrassScaleForStage(2, 1) == 100 &&
            GrassScaleForStage(3, 1) == 180 &&
            GrassScaleForStage(4, 1) == 260 &&
            GrassScaleForStage(5, 1) == 340 &&
            GrassScaleForStage(6, 1) == 420 &&
            GrassScaleForStage(STAGE_COUNT - 1, 19) ==
                GRASS_SCALE_START + GRASS_SCALE_STAGE_STEP * int(FIXED_STAGES - 1) &&
            GrassScaleForStage(STAGE_COUNT, 1) == GRASS_SCALE_ENDLESS_START &&
            GrassScaleForStage(STAGE_COUNT, 2) == GRASS_SCALE_ENDLESS_START + GRASS_ENDLESS_STEP &&
            GrassScaleForStage(STAGE_COUNT, 60) == DEFAULT_GRASS_SCALE &&
            GrassScaleForStage(STAGE_COUNT, 400) == DEFAULT_GRASS_SCALE,
            "The meadow must ramp with the stage and then with the endless level");
    std::printf("Grass scale by stage: %d %d %d %d %d %d, endless %d %d %d %d\n",
                GrassScaleForStage(1, 1), GrassScaleForStage(2, 1), GrassScaleForStage(3, 1),
                GrassScaleForStage(4, 1), GrassScaleForStage(5, 1), GrassScaleForStage(6, 1),
                GrassScaleForStage(STAGE_COUNT, 1), GrassScaleForStage(STAGE_COUNT, 10),
                GrassScaleForStage(STAGE_COUNT, 51), GrassScaleForStage(STAGE_COUNT, 99));
    // A readable serpentine snake for the campaign result previews.
    auto stageBoard = [&](uint stage, uint length, uint mode, uint score) {
        auto state = fixture(INITIAL_LENGTH, 0);
        std::fill(std::begin(state.cells), std::end(state.cells), 0u);
        auto position = [](uint age) {
            uint y = 4 + (age - 1) / COLS % 5, x = (age - 1) % COLS;
            return y * COLS + (y % 2 ? COLS - 1 - x : x);
        };
        for (uint age = 1; age <= length; ++age) state.cells[position(age)] = age;
        state.cells[2 * COLS + 6] = APPLE_CELL;
        state.header.stage = stage;
        state.header.shedCount = StageSheds(stage);
        state.header.length = length;
        state.header.head = position(length);
        state.header.direction = RIGHT;
        state.header.score = state.header.best = score;
        state.header.mode = mode;
        load(state);
    };
    auto milestone = [&](uint stage, uint sheds, bool expectClear) {
        const uint goal = ShedLength(sheds);
        auto state = fixture(INITIAL_LENGTH, 0);
        std::fill(std::begin(state.cells), std::end(state.cells), 0u);
        state.header.stage = stage;
        state.header.shedCount = sheds;
        state.header.length = goal - 1;
        auto position = [](uint age) {
            uint y = (age - 1) / COLS, x = (age - 1) % COLS;
            return y * COLS + (y % 2 ? COLS - 1 - x : x);
        };
        state.header.head = position(goal - 1);
        // Follow the serpentine across row turns instead of comparing indexes.
        const uint next = position(goal);
        state.header.direction = next == state.header.head + 1 ? RIGHT :
                                 next == state.header.head - 1 ? LEFT :
                                 next == state.header.head - COLS ? UP : DOWN;
        for (uint age = 1; age < goal; ++age) state.cells[position(age)] = age;
        state.cells[position(goal)] = APPLE_CELL;
        load(state);
        step();
        require(SnakeLevel(game.shedCount) == sheds + 2, "Stage milestone shed count");
        if (!expectClear) {
            require(game.mode == PLAYING, "A regular level upended the run");
            return;
        }
        require(game.mode == WON && game.stage == stage, "Stage clear did not open its result screen");
        // Preview the panel over a readable snake instead of the test serpent.
        // The clear screen shows the regrown snake and the next shed goal.
        stageBoard(stage, INITIAL_LENGTH, game.mode, 42);
        Frame preview{0, NONE, 0, 0, clock};
        preview.language = LANG_ZH;
        preview.grassScaleOffset = GrassScaleForStage(stage, SnakeLevel(game.shedCount)) - DEFAULT_GRASS_SCALE;
        gpu.submit(preview, &shot);
        checkImage(shot, stage == 1 ? "stage-clear-zh.ppm" : "stage-mid-zh.ppm", capture);
        const uint score = game.score;
        Frame resume{50, NONE, ACTION_START, 0, clock += 50};
        gpu.submit(resume, &shot);
        std::printf("Continue: stage %u, %u trees, %u tree cells\n",
                    game.stage, game.treeCount, uint(countKind(TREE_CELL)));
        // Every trunk must keep a full 3x3 footprint, so no tree may sit against
        // the border or overlap the starting run.
        for (uint i = 0; i < game.treeCount; ++i) {
            const uint t = game.trees[i];
            uint around = 0;
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                int px = int(t % COLS) + dx, py = int(t / COLS) + dy;
                if (px >= 0 && py >= 0 && px < int(COLS) && py < int(ROWS) &&
                    shot.state.cells[py * COLS + px] == TREE_CELL) ++around;
            }
            require(around == 9, "A tree lost part of its 3x3 footprint");
        }
        // Trunks keep a wide berth so the orchard reads as separate trees.
        for (uint i = 0; i < game.treeCount; ++i)
            for (uint j = 0; j < i; ++j) {
                const int dx = std::abs(int(game.trees[i] % COLS) - int(game.trees[j] % COLS));
                const int dy = std::abs(int(game.trees[i] / COLS) - int(game.trees[j] / COLS));
                require(std::max(dx, dy) > int(TREE_SPACING), "Continued trees sit too close together");
            }
        require(game.mode == PLAYING && !game.shedCount && game.length == INITIAL_LENGTH &&
                game.head == 7 * COLS + START_X && game.score == score &&
                game.stage == stage + 1 && game.treeCount == TreeCount(stage + 1) &&
                countKind(TREE_CELL) == 9 * game.treeCount,
                "Continue must clear the board, regrow the snake and add a tree");
    };
    for (uint stage = 1; stage < STAGE_COUNT; ++stage) milestone(stage, StageSheds(stage), true);
    milestone(2, 1, false);
    milestone(STAGE_COUNT, 2, false);
    milestone(STAGE_COUNT, 60, false);
    std::puts("Stage campaign passed (2..7 sheds per stage, continue clears, extra tree, endless).");
    // The live game drives the foliage with the stage; the first stage runs at 20%.
    load(fixture(INITIAL_LENGTH, 0));
    Frame sprout{0, NONE, 0, 0, clock};
    sprout.language = LANG_ZH;
    sprout.grassScaleOffset = GrassScaleForStage(1, 1) - DEFAULT_GRASS_SCALE;
    gpu.submit(sprout, &shot);
    checkImage(shot, "stage-one-grass-zh.ppm", capture);
    // Capture the same board through the whole meadow ramp for the preview chart.
    uint meadow[STAGE_COUNT + 1]{};
    for (uint stage = 1; stage <= STAGE_COUNT; ++stage) {
        const uint level = stage == STAGE_COUNT ? 51u : 1u;
        stageBoard(stage, 20, PLAYING, 0);
        Frame growth{0, NONE, 0, 0, clock};
        growth.language = LANG_ZH;
        growth.grassScaleOffset = GrassScaleForStage(stage, level) - DEFAULT_GRASS_SCALE;
        gpu.submit(growth, &shot);
        checkImage(shot, ("stage-grass-" + std::to_string(stage) + ".ppm").c_str(), capture);
        meadow[stage] = uint(std::count_if(shot.rgba.begin(), shot.rgba.end(),
                                          [](uint p) { return (p >> 8 & 255) > (p >> 16 & 255) + 24; }));
    }
    std::printf("Meadow coverage by stage: %u %u %u %u %u %u %u\n",
                meadow[1], meadow[2], meadow[3], meadow[4], meadow[5], meadow[6], meadow[7]);
    for (uint stage = 2; stage <= STAGE_COUNT; ++stage)
        require(meadow[stage] > meadow[stage - 1], "The meadow must grow from stage to stage");

    // The shed cut runs through a bend: the retained body leaves the corner to
    // the right while the shell above it keeps the turn.
    auto bent = fixture(SHED_LENGTH - 1, 0);
    std::fill(std::begin(bent.cells), std::end(bent.cells), 0u);
    bent.header.head = 8 * COLS + 25;
    bent.header.length = SHED_LENGTH - 1;
    bent.cells[5 * COLS + 20] = 1;
    bent.cells[6 * COLS + 20] = 2;
    bent.cells[7 * COLS + 20] = 3;
    bent.cells[8 * COLS + 20] = 4;
    bent.cells[8 * COLS + 21] = 5;
    bent.cells[8 * COLS + 22] = 6;
    bent.cells[8 * COLS + 23] = 7;
    bent.cells[8 * COLS + 24] = 8;
    bent.cells[8 * COLS + 25] = 9;
    feed(bent);
    const uint corner = shot.state.cells[8 * COLS + 20];
    require((corner & CELL_KIND_MASK) == SKIN_CELL &&
            (corner & SKIN_LINK_MASK) == (((1u << UP) | (1u << RIGHT)) << LINK_SHIFT),
            "The cut face lost the original turn into the retained body");
    checkImage(shot, "bent-shed.ppm", capture);

    // With a single eligible apple a global refill must upgrade it exactly once.
    for (uint level = WHITE; level <= RED; ++level) {
        auto full = fixture(INITIAL_LENGTH, 0);
        for (auto& value : full.cells) if (!value) value = ROTTEN_CELL | 1u;
        full.cells[0] = APPLE_CELL | level;
        load(full);
        step();
        require(game.appleCount == 1 && shot.state.cells[0] == (APPLE_CELL | std::min(level + 1, RED)),
                "Global upgrade or red cap failed");
    }

    // Reproduce a board full of apples through 15 consecutive meals. The
    // final pickup and tree drop coincide with the shed.
    auto crowded = fixture(INITIAL_LENGTH, 0);
    for (auto& value : crowded.cells) if (value && value <= INITIAL_LENGTH) value = 0;
    crowded.header.head = 8 * COLS + INITIAL_LENGTH - 1;
    for (uint i = 0; i < INITIAL_LENGTH; ++i) crowded.cells[8 * COLS + i] = i + 1;
    crowded.header.treeCount = 1;
    crowded.header.trees[0] = 6 * COLS + 9;
    for (int y = 5; y <= 7; ++y)
        for (int x = 8; x <= 10; ++x) crowded.cells[y * COLS + x] = TREE_CELL;
    for (auto& value : crowded.cells) if (!value) value = APPLE_CELL;
    crowded.header.appleCount = CELL_COUNT - INITIAL_LENGTH - 9;
    load(crowded);
    for (uint i = 0; i < SHED_LENGTH - INITIAL_LENGTH; ++i) step();
    require(game.mode == PLAYING && game.shedCount == 1 &&
            countKind(SKIN_CELL) == SHED_LENGTH - INITIAL_LENGTH &&
            game.appleCount == CELL_COUNT - SHED_LENGTH - 9 &&
            game.treeSteps == (SHED_LENGTH - INITIAL_LENGTH) % 5,
            "A crowded board consumed the new shell on the shedding tick");
    checkImage(shot, "crowded-shed.ppm", capture);
    std::puts("Global upgrades and crowded shedding passed.");
    std::puts("Skin collisions and eating passed (solid, ripe boundary, white count, repeat shed, reset, full board).");

    auto speedFrame = [&](uint delta, int percent, uint direction = NONE, uint actions = 0) {
        Frame frame{delta, direction, actions, 0, clock += delta};
        frame.speedOffset = percent - 100;
        frame.heldDirection = (direction == NONE ? game.direction : direction) + 1;
        gpu.submit(frame, &shot);
        checkBoard(shot.state);
    };
    for (int percent : {50, 100, 300}) {
        load(manual);
        speedFrame(0, percent, RIGHT);
        const uint delay = percent == 50 ? 300 : 150;
        for (uint ms = 50; ms < delay; ms += 50) speedFrame(50, percent);
        speedFrame(49, percent);
        require(game.head == manual.header.head + 1, "Short hold moved more than one cell");
        speedFrame(1, percent);
        require(game.head == manual.header.head + 2, "First manual repeat was late");
        if (percent == 300) {
            speedFrame(50, percent);
            require(game.head == manual.header.head + 3, "Manual repeat did not return to 3x");
        }
    }
    std::puts("Manual repeat delay passed at 0.5x, 1x and 3x.");
    for (int percent : {10, 33, 100, 150, 300}) {
        auto state = fixture(INITIAL_LENGTH, 20);
        load(state);
        speedFrame(0, percent);
        speedFrame(50, percent);
        speedFrame(50, percent);
        speedFrame(40, percent);
        const uint units = 140 * percent;
        require(game.mode == PLAYING && game.head == state.header.head + 1 + units / 15000 &&
                game.elapsedUnits == units % 15000, "Speed multiplier or tick remainder failed");
    }
    auto fractional = fixture(INITIAL_LENGTH, 20);
    load(fractional);
    speedFrame(0, 10);
    for (uint i = 0; i < 10; ++i) speedFrame(1, 10);
    require(game.elapsedUnits == 100, "Submillisecond speed increments were lost");
    speedFrame(50, 300, UP);
    speedFrame(50, 300, LEFT);
    require(game.head == fractional.header.head - COLS && game.direction == LEFT,
            "Fast manual turns failed");
    const auto paused = shot.state;
    speedFrame(50, 10, NONE, ACTION_SPACE);
    speedFrame(50, 300);
    require(game.mode == PAUSED && game.head == paused.header.head &&
            game.elapsedUnits == paused.header.elapsedUnits, "Speed changes advanced a paused game");
    speedFrame(0, 300, NONE, ACTION_SPACE);
    speedFrame(50, 300);
    require(game.mode == FROZEN && game.head == paused.header.head &&
            game.elapsedUnits == paused.header.elapsedUnits, "Menu close advanced the movement clock");
    speedFrame(0, 300, NONE, ACTION_START);
    require(game.mode == PLAYING && game.head == paused.header.head &&
            game.elapsedUnits == paused.header.elapsedUnits, "Resume discarded fractional simulation time");

    // A red apple used to shorten the next interval from 150 ms to 70 ms.
    {
        auto apple = fixture(INITIAL_LENGTH, 0);
        apple.cells[0] = 0;
        apple.cells[apple.header.head + 1] = APPLE_CELL | RED;
        load(apple);
        auto advanceHeld = [&](uint ms) {
            Frame frame{ms, RIGHT, 0, 0, clock += ms};
            frame.heldDirection = RIGHT + 1;
            gpu.submit(frame, &shot);
        };
        advanceHeld(50);
        require(game.score == 32 && game.head == apple.header.head + 1, "Red apple pickup failed");
        advanceHeld(50);
        advanceHeld(50);
        advanceHeld(49);
        require(game.head == apple.header.head + 1 && game.elapsedUnits == 14900, "Apple accelerated movement");
        advanceHeld(1);
        require(game.head == apple.header.head + 2 && !game.elapsedUnits, "Wrong tick interval after eating");
    }
    auto collision = fixture(INITIAL_LENGTH, 20);
    for (auto& value : collision.cells) if (value && !(value & CELL_KIND_MASK)) value = 0;
    collision.header.head = 8 * COLS + COLS - 2;
    for (uint age = 1; age <= INITIAL_LENGTH; ++age)
        collision.cells[collision.header.head - INITIAL_LENGTH + age] = age;
    load(collision);
    speedFrame(50, 300);
    speedFrame(50, 300);
    require(game.mode == LOST && game.head == collision.header.head + 1 && game.soundEvents == SOUND_LOST,
            "Fast frames skipped a wall or kept moving after collision");
    auto fastShed = fixture(SHED_LENGTH - 1, 20);
    fastShed.cells[0] = 0;
    fastShed.cells[fastShed.header.head + 1] = APPLE_CELL;
    load(fastShed);
    speedFrame(50, 300);
    require((game.soundEvents & SOUND_SHED) && game.soundColumns[3] == game.head % COLS &&
            game.soundColumns[5] == game.soundColumns[3], "Missing eating or shedding sound");
    speedFrame(50, 300);
    require(game.mode == PLAYING && game.head == fastShed.header.head + 2 &&
            game.length == INITIAL_LENGTH && game.shedCount == 1 &&
            countKind(SKIN_CELL) == SHED_LENGTH - INITIAL_LENGTH &&
            Decay(shot.state.cells[fastShed.header.head + 1 - SHED_LENGTH + 1]) == SKIN_DELAY &&
            game.soundColumns[1] == game.head % COLS, "Fast movement skipped growth, shedding or skin aging");
    std::puts("Speed passed (fixed interval after eating, 0.10x to 3.00x, manual turns, pause, collisions, shedding).");
}

void smokeTest(Gpu& gpu, bool capture, Frame defaults) {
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
    uint held = NONE;
    auto advance = [&](uint frames, uint direction = NONE, uint actions = 0) {
        if (actions) held = NONE;
        if (direction != NONE) held = direction;
        for (uint i = 0; i < frames; ++i) {
            timeMs += 50;
            Frame step{50, i ? NONE : direction, i ? 0u : actions, 1234, timeMs};
            step.heldDirection = held == NONE ? 0 : held + 1;
            step.fps = 1000 / step.deltaMs; // Fixed 50 ms frames in this test.
            gpu.submit(step, i + 1 == frames ? &shot : nullptr);
        }
    };
    auto cell = [](uint x, uint y) { return y * COLS + x; };

    // Check startup in the actual output format, then capture portable SDR images.
    gpu.submit({0, NONE, ACTION_INIT, 1234, 0}, &shot);
    require(!game.soundEvents && !gpu.takeSoundEvents().events, "Startup should not play a game event");
    require(gpu.hdrStatus() != HDR_OFF, "HDR should start enabled when supported");
    if (gpu.hdrStatus() == HDR_ON) {
        checkHdr(gpu, shot, capture, defaults, [&](const GameState& state) { gpu.restoreState(state); });
        gpu.submit({0, NONE, ACTION_RESET | ACTION_TOGGLE_HDR});
        require(gpu.hdrStatus() == HDR_OFF, "Cannot switch to SDR for captures");
    }
    uint previous = 0, fixedRim = 0;
    for (int percent : {BRIGHTNESS_MIN, 100, BRIGHTNESS_MAX}) {
        Frame adjusted{0, NONE};
        adjusted.brightnessOffset = percent - 100;
        adjusted.grassOffset = -DEFAULT_GRASS;
        gpu.submit(adjusted, &shot);
        const uint green = (shot.rgba.at(402 * CANVAS_W + 622) >> 8) & 255;
        const uint rim = shot.rgba.at(366 * CANVAS_W + 636);
        if (!previous) fixedRim = rim;
        require(green > previous && rim == fixedRim, "SDR scene slider failed to isolate the rim");
        previous = green;
    }
    // At 100% the SDR calibration must match the HDR reference's display-referred
    // contrast. The old absolute 219%/20% gains washed the scene out and
    // turned the snake rim dark.
    Frame neutral{0, NONE};
    neutral.grassOffset = -DEFAULT_GRASS;
    gpu.submit(neutral, &shot);
    const uint neutralBoard = shot.rgba.at(402 * CANVAS_W + 622);
    const uint neutralRim = shot.rgba.at(366 * CANVAS_W + 636);
    const uint neutralWordmark = shot.rgba.at(68 * CANVAS_W + 278);
    const uint neutralFooter = shot.rgba.at((KEY_Y[2] + MOVE_SIZE / 2) * CANVAS_W + KEY_X[2] + MOVE_SIZE / 2);
    const uint neutralApple = shot.rgba.at(378 * CANVAS_W + 822);
    require(((neutralBoard >> 8) & 255) < 40, "SDR scene is washed out at 100%");
    require((neutralRim & 255) > 180, "SDR snake rim is too dark at 100%");
    require((neutralWordmark & 0x00ffffff) != 0x00ffffff, "SDR chrome clips to white");
    require(((neutralFooter >> 8) & 255) < 230, "SDR footer text clips to white");
    require((neutralApple & 255) > 150 && ((neutralApple >> 8) & 255) > 150,
            "SDR apple highlight is too dark");
    const uint halo = shot.rgba.at(380 * CANVAS_W + 866) & 255;
    for (int radius : {GLOW_MIN, GLOW_MAX}) {
        Frame glow{0, NONE};
        glow.glowOffset = radius - 100;
        glow.grassOffset = -DEFAULT_GRASS;
        gpu.submit(glow, &shot);
        const uint changed = shot.rgba.at(380 * CANVAS_W + 866) & 255;
        require((radius == 0 ? changed < halo : changed > halo) &&
                shot.rgba.at(378 * CANVAS_W + 822) == neutralApple &&
                shot.rgba.at(366 * CANVAS_W + 636) == neutralRim,
                "SDR halo radius or isolation failed");
        checkImage(shot, radius == 0 ? "glow-off.ppm" : "glow-max.ppm", capture);
    }
    // Hold the simulation still and sample a blink and the apple bob.
    // Count the moving apple's opaque white reflection to exclude its glow.
    gpu.submit(neutral, &shot);
    const auto still = shot.rgba;
    Frame animated{0, NONE};
    animated.grassOffset = -DEFAULT_GRASS;
    animated.timeMs = 650; // Head frame 5, body phase 7, apple frame 7.
    gpu.submit(animated, &shot);
    auto changes = [&](uint cx, uint cy, bool whiteOnly = false) {
        uint count = 0;
        for (uint y = cy-CELL_SIZE/2; y < cy+CELL_SIZE/2; ++y) {
            for (uint x = cx-CELL_SIZE/2; x < cx+CELL_SIZE/2; ++x) {
                uint pos = y * CANVAS_W + x;
                if (whiteOnly && ((still[pos] >> 8) & 255) < 170) continue;
                count += still[pos] != shot.rgba[pos];
            }
        }
        return count;
    };
    // The tail tip sits on the bottom row of the initial path.
    const uint tailX = BOARD_X + (START_X - 2) * CELL_SIZE + CELL_SIZE / 2;
    require(game.mode == READY && changes(640, 380) > 50 && changes(820, 380, true) > 1 &&
            changes(604, 380) > 0 && changes(tailX, BOARD_Y + 9 * CELL_SIZE + CELL_SIZE / 2) > 10,
            "Stationary atlas animation failed");
    require(still[68 * CANVAS_W + 278] == shot.rgba[68 * CANVAS_W + 278],
            "Unexpected change to the font during animation");
    const uint treeX = (CANVAS_W - COLS * CELL_SIZE) / 2 + (game.trees[0] % COLS) * CELL_SIZE + CELL_SIZE / 2;
    const uint treeY = BOARD_Y + (game.trees[0] / COLS) * CELL_SIZE + CELL_SIZE / 2;
    require(changes(treeX, treeY - CELL_SIZE / 2) > 100, "Tree canopy did not sway");
    // Compare empty cells far from the center prompt, fruit glow and tree canopy.
    Frame plantStill = neutral;
    plantStill.grassOffset = 0;
    gpu.submit(plantStill, &shot);
    const auto plantStillPixels = shot.rgba;
    plantStill.timeMs = 650;
    gpu.submit(plantStill, &shot);
    uint movingPlants = 0, movingPixels = 0;
    for (uint y = 0; y < ROWS; ++y) {
        for (uint x = 0; x < COLS; ++x) {
            if (x >= 9 && x < 25) continue;
            if (shot.state.cells[cell(x, y)] != 0) continue;
            const uint cx = BOARD_X + x * CELL_SIZE + CELL_SIZE / 2;
            const uint cy = BOARD_Y + y * CELL_SIZE + CELL_SIZE / 2;
            uint moved = 0;
            for (uint py = cy - CELL_SIZE / 2; py < cy + CELL_SIZE / 2; ++py)
                for (uint px = cx - CELL_SIZE / 2; px < cx + CELL_SIZE / 2; ++px)
                    moved += shot.rgba[py * CANVAS_W + px] != plantStillPixels[py * CANVAS_W + px];
            movingPixels += moved;
            if (moved > 1) ++movingPlants;
        }
    }
    require(movingPlants > 30 && movingPixels > 300, "Spine plants did not move on empty tiles");
    std::printf("Spine motion passed: %u moving outer tiles, %u pixels at 650 ms\n", movingPlants, movingPixels);
    std::puts("Sprite animation passed (head, body, tail, apple, tree canopy).");
    advance(1, NONE, ACTION_CHECK_DISPLAY);
    require(game.mode == READY && game.head == cell(16, 7) && game.length == INITIAL_LENGTH &&
            shot.state.cells[cell(START_X - 2, 9)] == 1 && game.appleCount == 1 &&
            shot.state.cells[cell(21, 7)] == APPLE_CELL, "Initial state");
    checkBoard(shot.state);
    require(game.treeCount == TreeCount(game.stage), "Initial orchard count");
    for (uint i = 0; i < game.treeCount; ++i) {
        const int tx = game.trees[i] % COLS, ty = game.trees[i] / COLS;
        require(tx >= 3 && tx < int(COLS) - 3 && ty >= 3 && ty < int(ROWS) - 3 &&
                (tx < 6 || tx > 24 || ty < 4 || ty > 12), "Unsafe initial tree placement");
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
                require(shot.state.cells[game.trees[i] + y * COLS + x] == TREE_CELL, "Tree footprint");
        for (uint j = 0; j < i; ++j) {
            const int dx = std::abs(tx - int(game.trees[j] % COLS));
            const int dy = std::abs(ty - int(game.trees[j] / COLS));
            require(std::max(dx, dy) > int(TREE_SPACING), "Initial trees sit too close together");
        }
    }
    checkImage(shot, "ready.ppm", capture);
    const auto english = shot.rgba;
    Frame localized{0, NONE};
    localized.language = LANG_ZH;
    gpu.submit(localized, &shot);
    checkImage(shot, "ready-zh.ppm", capture);
    auto changedArea = [&](int left, int top, int right, int bottom) {
        int count = 0;
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x)
                count += english[y * CANVAS_W + x] != shot.rgba[y * CANVAS_W + x];
        return count;
    };
    require(game.mode == READY && !changedArea(108, 30, 306, 90) &&
            changedArea(350, 18, 420, 46) > 40 && changedArea(CN_X - 32, 29, US_X + 32, 75) > 80, "Language switch changed logo or missed flag selection");
    Frame restored{0, NONE};
    restored.fps = 1234;
    gpu.submit(restored, &shot);
    require(changedArea(0, 0, 80, 38) > 30, "Missing upper-left frame rate");
    require(!changedArea(80, 0, CANVAS_W, 110) && !changedArea(0, FOOTER_Y, CANVAS_W, CANVAS_H),
            "English labels failed to restore after switching languages");
    require(KeyHit(840, 579, true) == DEFAULTS_HIT && KeyHit(840, 519, true) == EXIT_HIT &&
            KeyHit(830, 279, true) == 11 && KeyHit(840, 339, true) == 7 &&
            KeyHit(840, 399, true) == 12 && KeyHit(840, 459, true) == 13,
            "Pause column hit regions incorrect");
    require(KeyHit(310, 277, true) == RESET_HIT && KeyHit(388, 345, true) == 5 && !KeyHit(932, 549, true) &&
            KeyHit(960, 754, false) == UNDO_HIT && KeyHit(960, 754, true) == UNDO_HIT &&
            !KeyHit(388, 277, false),
            "Footer key or label hit testing failed");
    const auto* row = shot.rgba.data() + CANVAS_W * (CANVAS_H / 2);
    for (uint x = 0; x < BOARD_X - BOARD_BORDER; ++x)
        require(row[x] == row[0] && row[CANVAS_W - 1 - x] == row[0], "Unexpected side margin");
    require(row[BOARD_X - BOARD_BORDER] != row[0] && row[CANVAS_W - 1 - (BOARD_X - BOARD_BORDER)] == row[BOARD_X - BOARD_BORDER], "Expected symmetric board borders");
    if (capture) checkSavedPng(shot);

    gpu.takeSoundEvents();
    require(!game.safety && !game.undoCount, "New games should default to safety off");
    advance(1, NONE, ACTION_SPACE);
    require(game.soundEvents == SOUND_START && gpu.takeSoundEvents().events == SOUND_START, "Start sound missing");
    advance(2);
    require(game.soundEvents == SOUND_MOVE && gpu.takeSoundEvents().events == SOUND_MOVE, "Automatic step sound missing");
    require(game.mode == PLAYING && game.head == cell(17, 7) && shot.state.cells[cell(START_X - 4, 9)] == 0,
            "First automatic tick");
    advance(9);
    require(game.treeSteps == 4 && game.appleCount == 1, "Premature tree drop");
    {
        Frame preview{0, NONE, 0, 0, timeMs};
        preview.language = LANG_ZH;
        gpu.submit(preview, &shot);
        checkImage(shot, "spine-playing-zh.ppm", capture);
        const auto playing = shot.rgba;
        const auto before = game;
        preview.actions = ACTION_START;
        advanceClock(preview, 17, game.mode, 1);
        gpu.submit(preview, &shot);
        require(game.mode == FROZEN && game.soundEvents == SOUND_PAUSE &&
                std::equal(playing.begin(), playing.begin() + FOOTER_Y * CANVAS_W, shot.rgba.begin()) &&
                !std::equal(playing.begin() + ACTION_TOP * CANVAS_W, playing.begin() + (ACTION_TOP + 34) * CANVAS_W,
                            shot.rgba.begin() + ACTION_TOP * CANVAS_W) &&
                std::equal(playing.begin() + (ACTION_TOP + 34) * CANVAS_W, playing.end(), shot.rgba.begin() + (ACTION_TOP + 34) * CANVAS_W),
                "Freeze changed the board or failed to update the footer");
        checkImage(shot, "frozen-zh.ppm", capture);
        const auto frozen = shot.rgba;
        const GameState frozenState = shot.state;
        preview.actions = 0;
        preview.direction = NONE;
        advanceClock(preview, 5000, game.mode, 1);
        gpu.submit(preview, &shot);
        require(shot.rgba == frozen && game.mode == FROZEN && game.elapsedUnits == before.elapsedUnits &&
                game.undoCount == before.undoCount && game.head == before.head, "Frozen scene advanced");
        const auto frozenTime = preview.timeMs;
        for (uint action : {ACTION_ESCAPE, 0u, ACTION_ESCAPE}) {
            preview.actions = action;
            advanceClock(preview, 1000, game.mode, 1);
            gpu.submit(preview, &shot);
            require(preview.timeMs == frozenTime && game.head == before.head && game.elapsedUnits == before.elapsedUnits,
                    "Menu advanced a frozen scene");
            if (action == 0) {
                require(game.mode == FROZEN_MENU, "Frozen menu closed without input");
                checkImage(shot, "frozen-menu-zh.ppm", capture);
            }
        }
        require(game.mode == FROZEN && shot.rgba == frozen, "Esc menu did not restore the frozen frame");
        // Direction keys dismiss the frozen frame without changing the footer hint.
        preview.actions = 0;
        preview.direction = NONE;
        const Frame restingFrame = preview;
        preview.direction = UP;
        advanceClock(preview, 16, game.mode, 1);
        gpu.submit(preview, &shot);
        require(game.mode == PLAYING && (game.soundEvents & SOUND_RESUME) && game.turnState,
                "Direction key did not resume from the frozen frame");
        preview.direction = NONE;
        for (int i = 0; i < 4 && game.head == before.head; ++i) {
            advanceClock(preview, 50, game.mode, 1);
            gpu.submit(preview, &shot);
        }
        require(game.mode == PLAYING && game.direction == UP && game.head == before.head - COLS,
                "Queued direction turn was lost after resuming the frozen frame");
        gpu.restoreState(frozenState);
        preview = restingFrame;
        gpu.submit(preview, &shot);
        require(shot.rgba == frozen && game.mode == FROZEN, "Restoring the frozen frame failed");
        preview.actions = ACTION_START;
        advanceClock(preview, 16, game.mode, 1);
        gpu.submit(preview, &shot);
        require(game.mode == PLAYING && game.soundEvents == SOUND_RESUME && shot.rgba == playing,
                "Space did not resume from the frozen frame");
        std::puts("Freeze passed (full brightness, static board, footer, resume).");
    }
    advance(3);
    require(game.head == cell(21, 7) && game.length == INITIAL_LENGTH + 1 && game.score == 1 && game.best == 1,
            "Eating and scoring");
    require(game.eatenCell == game.head && game.eatenMs == timeMs, "Missing eating animation event");
    require(game.soundEvents == SOUND_APPLE, "Apple sound missing");
    checkBoard(shot.state);
    require(game.whiteEaten == 1 && game.appleCount == 2 && !game.treeSteps &&
            std::count(std::begin(shot.state.cells), std::end(shot.state.cells), APPLE_CELL) == 2,
            "Food must respawn on a free cell");
    bool nearTree = false;
    const int tx = int(game.trees[0] % COLS), ty = int(game.trees[0] / COLS);
    for (uint i = 0; i < CELL_COUNT; ++i) if (shot.state.cells[i] == APPLE_CELL) {
        int distance = std::max(std::abs(int(i % COLS) - tx), std::abs(int(i / COLS) - ty));
        nearTree |= distance == 2 || distance == 3;
    }
    require(nearTree, "Missing fruit in the tree rings");
    checkImage(shot, "playing.ppm", capture);
    if (capture) {
        Frame padFrame{0, NONE};
        padFrame.padHints = 1;
        gpu.submit(padFrame, &shot);
        checkImage(shot, "playing-pad.ppm", true);
    }

    gpu.takeSoundEvents();
    advance(5, NONE, ACTION_SPACE);
    require(game.mode == PAUSED && game.head == cell(21, 7), "Pause did not freeze movement");
    require(!game.soundEvents && gpu.takeSoundEvents().events == SOUND_PAUSE, "Pause sound repeated or missing");
    checkImage(shot, "paused.ppm", capture);
    const auto history = game.undoCount;
    // The panel marks the stage pace, so the captures carry it like the game does.
    localized.pacePercent = uint(StageSpeedPercent(game.stage, SnakeLevel(game.shedCount)));
    gpu.submit(localized, &shot);
    require(game.mode == PAUSED && game.head == cell(21, 7) && game.undoCount == history,
            "Language switch changed paused progress");
    checkImage(shot, "paused-zh.ppm", capture);
    {
        Frame density = localized;
        density.pauseView = PAUSE_REWIND;
        density.grassOffset = -DEFAULT_GRASS;
        gpu.submit(density, &shot);
        const auto bare = shot.rgba;
        uint previousCoverage = 0, firstBatchCoverage = 0;
        for (int count : {1, 31, 32, 33, DEFAULT_GRASS, 65536, MAX_GRASS}) {
            density.grassOffset = count - DEFAULT_GRASS;
            gpu.submit(density, &shot);
            uint coverage = 0;
            for (size_t i = 0; i < bare.size(); ++i) coverage += shot.rgba[i] != bare[i];
            std::printf("Spine scatter: %d plants, %u changed pixels\n", count, coverage);
            // A plant scattered into an apron can be clipped away, so single
            // plants only have to stay monotonic; larger steps must add pixels.
            require(count <= 33 ? coverage >= previousCoverage : coverage > previousCoverage,
                    "Spine scatter lost plants across a batch boundary");
            if (count == 33) firstBatchCoverage = coverage;
            previousCoverage = coverage;
        }
        require(firstBatchCoverage > 0, "Spine scatter drew no plants in the first batch");
        // Check that grass stays visible in occupied cells, fills the seams and
        // never draws over opaque snake, apple or tree art.
        uint boardCovered = 0, boardTotal = 0;
        for (uint y = BOARD_Y; y < BOARD_Y + ROWS * CELL_SIZE; ++y)
            for (uint x = BOARD_X; x < BOARD_X + COLS * CELL_SIZE; ++x) {
                const uint p = y * CANVAS_W + x;
                boardCovered += shot.rgba[p] != bare[p];
                ++boardTotal;
            }
        auto entityUnchanged = [&](uint cell, uint margin, const char* name) {
            const uint cx = BOARD_X + (cell % COLS) * CELL_SIZE + CELL_SIZE / 2;
            const uint cy = BOARD_Y + (cell / COLS) * CELL_SIZE + CELL_SIZE / 2;
            for (uint y = cy - margin; y < cy + margin; ++y)
                for (uint x = cx - margin; x < cx + margin; ++x)
                    if (shot.rgba[y * CANVAS_W + x] != bare[y * CANVAS_W + x])
                        throw std::runtime_error(name);
        };
        const uint head = shot.state.header.head;
        const uint headX = BOARD_X + (head % COLS) * CELL_SIZE;
        const uint headY = BOARD_Y + (head / COLS) * CELL_SIZE;
        uint headCovered = 0;
        for (uint y = headY; y < headY + CELL_SIZE; ++y)
            for (uint x = headX; x < headX + CELL_SIZE; ++x)
                headCovered += shot.rgba[y * CANVAS_W + x] != bare[y * CANVAS_W + x];
        std::printf("Foliage layers: head cell %u/%u changed\n", headCovered, CELL_SIZE * CELL_SIZE);
        require(headCovered > CELL_SIZE * CELL_SIZE / 10, "Foliage must stay visible in occupied cells");
        const uint tree = shot.state.header.trees[0];
        uint seamCovered = 0, seamTotal = 0;
        for (uint k = 1; k < COLS; ++k)
            for (int off : {-1, 0})
                for (uint y = BOARD_Y; y < BOARD_Y + ROWS * CELL_SIZE; ++y) {
                    const uint p = y * CANVAS_W + BOARD_X + k * CELL_SIZE + off;
                    seamCovered += shot.rgba[p] != bare[p];
                    ++seamTotal;
                }
        for (uint k = 1; k < ROWS; ++k)
            for (int off : {-1, 0})
                for (uint x = BOARD_X; x < BOARD_X + COLS * CELL_SIZE; ++x) {
                    const uint p = (BOARD_Y + k * CELL_SIZE + off) * CANVAS_W + x;
                    seamCovered += shot.rgba[p] != bare[p];
                    ++seamTotal;
                }
        std::printf("Foliage overlay: board %u/%u, occupied %u/%u, seams %u/%u changed\n",
                    boardCovered, boardTotal, headCovered, CELL_SIZE * CELL_SIZE, seamCovered, seamTotal);
        require(uint64_t(seamCovered) * boardTotal * 5 > uint64_t(boardCovered) * seamTotal * 4,
                "Foliage must cover the seams between cells");
        // The size slider scales every plant; larger foliage covers more ground,
        // while the small scales still leave cell occupants untouched.
        density.grassOffset = 0;
        uint scaledCoverage[3]{};
        const int scaleOffsets[] = {GRASS_SCALE_MIN - DEFAULT_GRASS_SCALE, 0, GRASS_SCALE_MAX - DEFAULT_GRASS_SCALE};
        for (int i = 0; i < 3; ++i) {
            density.grassScaleOffset = scaleOffsets[i];
            gpu.submit(density, &shot);
            uint changed = 0;
            for (size_t p = 0; p < bare.size(); ++p) changed += shot.rgba[p] != bare[p];
            scaledCoverage[i] = changed;
            // The minimum scale keeps occupants untouched even at maximum density.
            if (i == 0) {
                entityUnchanged(head, 6, "Grass scale overlapped the snake head");
                entityUnchanged(tree, 6, "Grass scale overlapped the tree");
                for (uint c = 0; c < CELL_COUNT; ++c)
                    if ((shot.state.cells[c] & CELL_KIND_MASK) == APPLE_CELL) {
                        entityUnchanged(c, 4, "Grass scale overlapped an apple");
                        break;
                    }
            }
            if (i == 2) {
                density.pauseView = PAUSE_BRIGHTNESS;
                density.menuFocus = 0;
                gpu.submit(density, &shot);
                checkImage(shot, "grass-scale-max-zh.ppm", capture);
                density.pauseView = PAUSE_REWIND;
                density.menuFocus = 0;
            }
        }
        std::printf("Grass scale coverage: min %u, default %u, max %u\n",
                    scaledCoverage[0], scaledCoverage[1], scaledCoverage[2]);
        require(scaledCoverage[0] < scaledCoverage[1] && scaledCoverage[1] < scaledCoverage[2],
                "Grass scale offset did not resize the foliage");
        density.grassScaleOffset = 0;
        density.grassOffset = MAX_GRASS - DEFAULT_GRASS;
        density.pauseView = PAUSE_BRIGHTNESS;
        density.menuFocus = 0;
        gpu.submit(density, &shot);
        checkImage(shot, "grass-max-zh.ppm", capture);
        density.pauseView = PAUSE_REWIND;
        density.menuFocus = 0;
        gpu.submit(density, &shot);
        checkImage(shot, "grass-max-board-zh.ppm", capture);
        // At maximum density and the default 800% size, roots below an occupant's
        // bottom pivot draw over its lower edge while higher grass stays behind.
        const int ysortScale = 0;
        density.grassScaleOffset = ysortScale;
        gpu.submit(density, &shot);
        checkImage(shot, "ysort-board-zh.ppm", capture);
        uint apple = CELL_COUNT;
        for (uint c = 0; c < CELL_COUNT; ++c)
            if ((shot.state.cells[c] & CELL_KIND_MASK) == APPLE_CELL) { apple = c; break; }
        require(apple < CELL_COUNT, "Missing apple for foliage sorting");
        const uint body = head - 1;
        require(body != head && shot.state.cells[body] && !(shot.state.cells[body] & CELL_KIND_MASK),
                "Missing straight body segment for foliage sorting");
        auto frontCovered = [&](uint cell, uint lift, uint halfWidth) {
            const uint cx = BOARD_X + (cell % COLS) * CELL_SIZE + CELL_SIZE / 2;
            const uint bottom = BOARD_Y + ((cell / COLS) + 1) * CELL_SIZE;
            uint covered = 0;
            for (uint y = bottom - lift; y < bottom; ++y)
                for (uint x = cx - halfWidth; x < cx + halfWidth; ++x)
                    covered += shot.rgba[y * CANVAS_W + x] != bare[y * CANVAS_W + x];
            return covered;
        };
        const uint treeCenter = shot.state.header.trees[0];
        const uint treeBottomX = BOARD_X + (treeCenter % COLS) * CELL_SIZE + CELL_SIZE / 2;
        const uint treeBottom = BOARD_Y + ((treeCenter / COLS) + 2) * CELL_SIZE;
        uint treeFront = 0;
        for (uint y = treeBottom - 12; y < treeBottom; ++y)
            for (uint x = treeBottomX - 12; x < treeBottomX + 12; ++x)
                treeFront += shot.rgba[y * CANVAS_W + x] != bare[y * CANVAS_W + x];
        const uint headFront = frontCovered(head, 12, 8);
        const uint bodyFront = frontCovered(body, 12, 8);
        const uint appleFront = frontCovered(apple, 12, 6);
        std::printf("Foliage y-sort front pixels: head %u, body %u, apple %u, tree %u\n",
                    headFront, bodyFront, appleFront, treeFront);
        require(headFront && bodyFront && appleFront && treeFront,
                "Grass rooted below an occupant must draw in front of it");
        // A vertical snake sorts as one object: only roots below its lowest
        // cell may draw over it. Roots in cells between segments stay behind.
        const GameState saved = shot.state;
        GameState vertical{};
        auto& vg = vertical.header;
        vg.mode = PLAYING;
        vg.head = 13 * COLS + 20;
        vg.direction = DOWN;
        vg.length = 10;
        vg.seed = 1234;
        vg.eatenCell = CELL_COUNT;
        for (uint age = 1; age <= vg.length; ++age)
            vertical.cells[vg.head - (vg.length - age) * COLS] = age;
        Frame verticalFrame = localized;
        verticalFrame.grassOffset = -DEFAULT_GRASS;
        verticalFrame.grassScaleOffset = 0;
        gpu.restoreState(vertical);
        gpu.submit(verticalFrame, &shot);
        const auto verticalBare = shot.rgba;
        verticalFrame.grassOffset = MAX_GRASS - DEFAULT_GRASS;
        verticalFrame.grassScaleOffset = 0;
        gpu.restoreState(vertical);
        gpu.submit(verticalFrame, &shot);
        checkImage(shot, "ysort-vertical-zh.ppm", capture);
        for (uint checkRow : {6u, 12u}) {
            const uint cx = BOARD_X + 20 * CELL_SIZE + CELL_SIZE / 2;
            const uint bottom = BOARD_Y + (checkRow + 1) * CELL_SIZE;
            for (uint y = bottom - 12; y < bottom; ++y)
                for (uint x = cx - 6; x < cx + 6; ++x)
                    require(shot.rgba[y * CANVAS_W + x] == verticalBare[y * CANVAS_W + x],
                            "Foliage from lower snake cells crossed the snake body");
        }
        const uint verticalCx = BOARD_X + 20 * CELL_SIZE + CELL_SIZE / 2;
        const uint verticalBottom = BOARD_Y + 14 * CELL_SIZE;
        uint verticalFront = 0;
        for (uint y = verticalBottom - 12; y < verticalBottom; ++y)
            for (uint x = verticalCx - 6; x < verticalCx + 6; ++x)
                verticalFront += shot.rgba[y * CANVAS_W + x] != verticalBare[y * CANVAS_W + x];
        std::printf("Foliage vertical sort: bottom front %u\n", verticalFront);
        // A U-shaped snake sorts each horizontal section by its own cells, so
        // grass in the empty interior draws over the lower edge of the top row
        // as well as below the bottom row. Roots in the snake's own cells sit
        // above the cell bottom and stay behind.
        GameState u{};
        auto& ug = u.header;
        ug.mode = PLAYING;
        ug.head = 4 * COLS + 10;
        ug.direction = LEFT;
        ug.length = 44;
        ug.seed = 1234;
        ug.eatenCell = CELL_COUNT;
        uint uAge = 1;
        for (uint x = 5; x <= 27; ++x) u.cells[8 * COLS + x] = uAge++;
        for (int y = 7; y >= 4; --y) u.cells[uint(y) * COLS + 27] = uAge++;
        for (int x = 26; x >= 10; --x) u.cells[4 * COLS + uint(x)] = uAge++;
        require(uAge == 45 && u.cells[ug.head] == 44, "Invalid U-snake fixture");
        Frame uFrame = localized;
        uFrame.grassOffset = -DEFAULT_GRASS;
        uFrame.grassScaleOffset = 0;
        gpu.restoreState(u);
        gpu.submit(uFrame, &shot);
        const auto uBare = shot.rgba;
        uFrame.grassOffset = MAX_GRASS - DEFAULT_GRASS;
        gpu.restoreState(u);
        gpu.submit(uFrame, &shot);
        checkImage(shot, "ysort-u-zh.ppm", capture);
        auto frontVs = [&](uint cell, uint lift, uint halfWidth, const std::vector<uint>& ref) {
            const uint cx = BOARD_X + (cell % COLS) * CELL_SIZE + CELL_SIZE / 2;
            const uint bottom = BOARD_Y + ((cell / COLS) + 1) * CELL_SIZE;
            uint covered = 0;
            for (uint y = bottom - lift; y < bottom; ++y)
                for (uint x = cx - halfWidth; x < cx + halfWidth; ++x) {
                    const uint index = y * CANVAS_W + x;
                    const uint base = ref[index];
                    const bool body = ((base >> 16) & 255) > 70 || ((base >> 8) & 255) > 70 || (base & 255) > 70;
                    covered += body && shot.rgba[index] != base;
                }
            return covered;
        };
        const uint uTopFront = frontVs(4 * COLS + 15, 12, 8, uBare);
        const uint uBottomFront = frontVs(8 * COLS + 15, 12, 8, uBare);
        std::printf("Foliage U-sort front pixels: top %u, bottom %u\n", uTopFront, uBottomFront);
        require(uTopFront && uBottomFront, "Interior grass must draw over both U-snake rows");
        // The foliage field extends one cell past each board edge. Roots in the
        // bottom apron sit below the board edge, so they sort in front of a
        // bottom-row snake while the clip keeps every root off the board.
        GameState floorRow{};
        auto& fg = floorRow.header;
        fg.mode = PLAYING;
        fg.head = (ROWS - 1) * COLS + 31;
        fg.direction = RIGHT;
        fg.length = 31;
        fg.seed = 1234;
        fg.eatenCell = CELL_COUNT;
        for (uint age = 1; age <= fg.length; ++age)
            floorRow.cells[uint(ROWS - 1) * COLS + 31 - (fg.length - age)] = age;
        require(floorRow.cells[fg.head] == fg.length, "Invalid bottom-row snake fixture");
        Frame floorFrame = localized;
        floorFrame.grassOffset = -DEFAULT_GRASS;
        floorFrame.grassScaleOffset = 0;
        gpu.restoreState(floorRow);
        gpu.submit(floorFrame, &shot);
        const auto floorBare = shot.rgba;
        for (int count : {DEFAULT_GRASS, MAX_GRASS}) {
            floorFrame.grassOffset = count - DEFAULT_GRASS;
            gpu.restoreState(floorRow);
            gpu.submit(floorFrame, &shot);
            if (count == DEFAULT_GRASS) checkImage(shot, "ysort-bottom-zh.ppm", capture);
            uint bottomFront = 0;
            for (uint x = 1; x <= 31; ++x)
                bottomFront += frontVs(uint(ROWS - 1) * COLS + x, 12, 8, floorBare);
            std::printf("Foliage bottom-row sort, %d plants: front pixels %u\n", count, bottomFront);
            require(bottomFront, "Bottom-row grass must draw over a bottom-row snake");
        }
        // At minimum scale the apron plants are shorter than the apron itself,
        // so the bottom-row snake stays untouched: no root ever paints on it.
        floorFrame.grassOffset = MAX_GRASS - DEFAULT_GRASS;
        floorFrame.grassScaleOffset = GRASS_SCALE_MIN - DEFAULT_GRASS_SCALE;
        gpu.restoreState(floorRow);
        gpu.submit(floorFrame, &shot);
        uint bottomRooted = 0;
        for (uint x = 1; x <= 31; ++x) {
            const uint cx = BOARD_X + x * CELL_SIZE + CELL_SIZE / 2;
            const uint bottom = BOARD_Y + ROWS * CELL_SIZE;
            // Check opaque body pixels above the art's bottom padding, where a
            // root in front would have painted at this scale.
            for (uint y = bottom - 12; y < bottom - 6; ++y)
                for (uint px = cx - 8; px < cx + 8; ++px) {
                    const uint index = y * CANVAS_W + px;
                    const uint base = floorBare[index];
                    const bool body = ((base >> 16) & 255) > 70 || ((base >> 8) & 255) > 70 || (base & 255) > 70;
                    bottomRooted += body && shot.rgba[index] != base;
                }
        }
        require(!bottomRooted, "Bottom-row grass roots must stay below the board");
        gpu.restoreState(saved);
        gpu.submit(localized, &shot);
        density.grassOffset = -DEFAULT_GRASS;
        density.grassScaleOffset = 0;
        gpu.submit(density, &shot);
        require(shot.rgba == bare && game.mode == PAUSED && game.undoCount == history,
                "Clearing grass left stale pixels or changed pause state");
        gpu.submit(localized, &shot);
    }
    auto uniformArea = [&](uint x, uint y, uint w, uint h) {
        const auto color = shot.rgba[y * CANVAS_W + x];
        for (uint row = y; row < y + h; ++row)
            for (uint col = x; col < x + w; ++col)
                if (shot.rgba[row * CANVAS_W + col] != color) return false;
        return true;
    };
    for (uint pad : {0u, 1u}) {
        Frame focus = localized;
        focus.padHints = pad;
        for (uint hit : {5u, 7u, RESET_HIT, 11u, 12u, 13u}) {
            focus.menuFocus = hit;
            gpu.submit(focus, &shot);
            require(!uniformArea(MENU_LEFT, ACTION_TOP, FullscreenLeft(PAUSED) - MENU_LEFT, 34) &&
                    !uniformArea(ShotLeft(PAUSED), ACTION_TOP, REWIND_LEFT - ShotLeft(PAUSED), 34) &&
                    !uniformArea(KEY_X[UNDO_HIT - 1], ACTION_TOP, 160, 34) && !uniformArea(1090, ACTION_TOP, 80, 34),
                    "Incorrect paused footer hints");
            const uint x = KEY_X[hit - 1], y = KEY_Y[hit - 1];
            if (hit == RESET_HIT) {
                require(uniformArea(x + 10, y + 3, 60, 28) && !uniformArea(x + 135, y, 50, 34) &&
                        uniformArea(x + 250, y + 3, 60, 28), "Action label not centered");
            } else {
                require(!uniformArea(x, y, 24, 34) && !uniformArea(x + KEY_WIDTH[hit - 1] - 55, y + 5, 36, 24) &&
                        uniformArea(x + 130, y, 40, 34), "Toggle label or state not aligned to edge");
            }
            if (hit == 7) checkImage(shot, pad ? "sound-pad.ppm" : "sound-keyboard.ppm", capture);
        }
    }
    gpu.submit(localized, &shot);
    std::puts("Pause hints passed (unbound rows, keyboard and gamepad footers).");
    if (capture) {
        defaults.language = LANG_EN;
        gpu.submit(defaults, &shot);
        checkImage(shot, "defaults-en.ppm", true);
        defaults.language = LANG_ZH;
        defaults.hover = DEFAULTS_HIT;
        gpu.submit(defaults, &shot);
        checkImage(shot, "defaults-zh.ppm", true);
        for (uint language : {LANG_EN, LANG_ZH}) {
            Frame menu = localized;
            menu.language = language;
            menu.padHints = 1;
            menu.menuFocus = RESET_HIT;
            menu.hover = 0;
            gpu.submit(menu, &shot);
            checkImage(shot, language == LANG_ZH ? "menu-zh.ppm" : "menu-en.ppm", true);
            menu.menuFocus = MUSIC_Y;
            gpu.submit(menu, &shot);
            checkImage(shot, language == LANG_ZH ? "sliders-zh.ppm" : "sliders-en.ppm", true);
            menu.menuFocus = DEFAULTS_HIT;
            gpu.submit(menu, &shot);
            checkImage(shot, language == LANG_ZH ? "grass-scale-zh.ppm" : "grass-scale-en.ppm", true);
            menu.dialogAction = EXIT_HIT;
            menu.menuFocus = CANCEL_HIT;
            gpu.submit(menu, &shot);
            checkImage(shot, language == LANG_ZH ? "exit-zh.ppm" : "exit-en.ppm", true);
            menu.dialogAction = DEFAULTS_HIT;
            gpu.submit(menu, &shot);
            checkImage(shot, language == LANG_ZH ? "restore-zh.ppm" : "restore-en.ppm", true);
            menu.dialogAction = RESET_HIT;
            gpu.submit(menu, &shot);
            checkImage(shot, language == LANG_ZH ? "reset-zh.ppm" : "reset-en.ppm", true);
        }
        gpu.submit(localized, &shot);
    }
    require(uniformArea(490, 188, 110, 40) && !uniformArea(620, 198, 50, 20) &&
            !uniformArea(690, 198, 60, 20), "Expected Enter and Space in the pause header");
    auto peakGreen = [&](int x, int y, int width, int height) {
        uint peak = 0;
        for (int row = y; row < y + height; ++row)
            for (int col = x; col < x + width; ++col)
                peak = std::max(peak, (shot.rgba[row * CANVAS_W + col] >> 8) & 255u);
        return peak;
    };
    const uint logoWhite = peakGreen(190, 46, 116, 28);
    const uint pausedKey = peakGreen(KEY_X[0], KEY_Y[0], MOVE_SIZE, MOVE_SIZE);
    const uint panelWhite = peakGreen(306, 261, 160, 32);
    require(panelWhite > logoWhite && peakGreen(680, 261, 160, 32) > logoWhite,
            "Pause labels should remain brighter than the dimmed header");
    const auto pausedPixels = shot.rgba;
    Frame previewFrame = localized;
    previewFrame.pauseView = PAUSE_REWIND;
    gpu.submit(previewFrame, &shot);
    checkImage(shot, "rewind-zh.ppm", capture);
    const uint previewLogo = peakGreen(190, 46, 116, 28);
    const uint previewKey = peakGreen(KEY_X[0], KEY_Y[0], MOVE_SIZE, MOVE_SIZE);
    require(previewLogo > logoWhite && previewKey > pausedKey && panelWhite >= previewLogo * 95 / 100,
            "Pause must dim both UI bars without dimming the panel");
    const auto boardPreview = shot.rgba;
    const uint center = 416 * CANVAS_W + 640;
    const uint outside = 400 * CANVAS_W + 130;
    require(game.mode == PAUSED && boardPreview[center] != pausedPixels[center] &&
            boardPreview[outside] != pausedPixels[outside], "Rewind preview did not uncover the board");
    previewFrame.pauseView = PAUSE_BRIGHTNESS;
    gpu.submit(previewFrame, &shot);
    checkImage(shot, "brightness-zh.ppm", capture);
    require(game.mode == PAUSED && shot.rgba[center] == pausedPixels[center] &&
            shot.rgba[outside] == boardPreview[outside] && peakGreen(190, 46, 116, 28) == previewLogo &&
            peakGreen(KEY_X[0], KEY_Y[0], MOVE_SIZE, MOVE_SIZE) == previewKey, "Brightness preview must restore board and UI exposure");
    gpu.submit(localized, &shot);
    require(shot.rgba == pausedPixels && game.undoCount == history && game.mode == PAUSED,
            "Preview release did not restore the paused view");
    advance(1, NONE, ACTION_SPACE);
    require(game.mode == FROZEN && !game.soundEvents && !gpu.takeSoundEvents().events,
            "Closing the menu should leave the board frozen and silent");
    advance(1, NONE, ACTION_START);
    require(game.mode == PLAYING, "Resume");
    require(game.soundEvents == SOUND_RESUME && gpu.takeSoundEvents().events == SOUND_RESUME, "Resume sound missing");
    advance(4, NONE, ACTION_BLUR);
    require(game.mode == PAUSED && game.head == cell(21, 7), "Focus loss");
    require(!game.soundEvents && gpu.takeSoundEvents().events == SOUND_PAUSE, "Focus loss sound missing or repeated");
    advance(1, NONE, ACTION_RESET);
    checkBoard(shot.state);
    require(game.mode == READY && game.score == 0 && game.best == 1 && game.treeCount &&
            game.trees[0] && !game.treeSteps && game.appleCount == 1, "Reset and high score");
    require(game.soundEvents == SOUND_RESET && gpu.takeSoundEvents().events == SOUND_RESET, "Reset sound missing");

    // Switch directions after the initial manual step. They must execute in order.
    advance(1, UP);
    require(game.head == cell(16, 6) && (game.soundEvents & SOUND_TURN), "First manual turn");
    advance(3, LEFT);
    require(game.head == cell(15, 6) && game.soundEvents == SOUND_TURN, "Second manual turn");
    advance(3, DOWN);
    require(game.mode == LOST && game.lostMs == timeMs, "Self collision or missing death animation");
    require(game.soundEvents == SOUND_LOST, "Self collision sound missing");
    checkImage(shot, "lost.ppm", capture);
    const auto lost = shot.state;
    Frame result = localized;
    result.padHints = 1;
    gpu.submit(result, &shot);
    require(game.undoCount && !uniformArea(500, 584, 70, 42) && !uniformArea(720, 584, 70, 42),
            "Expected both retry and undo on the result panel");
    checkImage(shot, "lost-pad-zh.ppm", capture);
    auto noHistory = lost;
    noHistory.header.undoCount = 0;
    gpu.restoreState(noHistory);
    gpu.submit(result, &shot);
    require(uniformArea(500, 584, 70, 42) && uniformArea(720, 584, 70, 42) &&
            !uniformArea(580, 584, 120, 42), "Retry should stand alone without undo history");
    checkImage(shot, "lost-no-history.ppm", capture);
    gpu.restoreState(lost);
    if (capture) {
        result.language = LANG_EN;
        gpu.submit(result, &shot);
        checkImage(shot, "lost-pad.ppm", true);
        gpu.submit(localized, &shot);
        checkImage(shot, "lost-zh.ppm", true);
        auto won = lost;
        won.header.mode = WON;
        gpu.restoreState(won);
        gpu.submit(localized, &shot);
        checkImage(shot, "won-zh.ppm", true);
        gpu.restoreState(lost);
    }
    advance(1, NONE, ACTION_SPACE);
    require(game.mode == PLAYING && game.head == cell(16, 7) && game.eatenCell == CELL_COUNT &&
            game.lostMs == 0, "Restart after loss");
    require(game.soundEvents == SOUND_START, "Retry sound missing");
    gpu.takeSoundEvents();
    advance(22, UP);
    require(game.mode == LOST, "Wall collision");
    require(game.soundEvents == SOUND_LOST && gpu.takeSoundEvents().events == (SOUND_TURN | SOUND_MOVE | SOUND_LOST),
            "Wall collision sound missing");
    advance(1);
    require(!game.soundEvents && !gpu.takeSoundEvents().events, "Loss sound repeated on an idle frame");

    // The head may enter the cell the tail vacates on the same tick. The body
    // closes an even loop, so the head sits directly in front of the old tail.
    auto looped = shot.state;
    std::fill(std::begin(looped.cells), std::end(looped.cells), 0u);
    const uint ring[] = {cell(4, 4), cell(5, 4), cell(6, 4), cell(7, 4),
                         cell(7, 5), cell(6, 5), cell(5, 5), cell(4, 5)};
    for (uint age = 1; age <= 8; ++age) looped.cells[ring[age - 1]] = age;
    looped.cells[cell(20, 2)] = APPLE_CELL;
    looped.header.mode = PLAYING;
    looped.header.head = cell(4, 5);
    looped.header.length = 8;
    looped.header.direction = UP;
    looped.header.appleCount = 1;
    looped.header.moving = 0;
    looped.header.turnState = 0;
    looped.header.elapsedUnits = 0;
    looped.header.shedCount = 0;
    gpu.restoreState(looped);
    advance(1);
    require(game.mode == PLAYING && game.head == cell(4, 4), "Entering the departing tail");

    // Cross the new columns and verify the right wall is just beyond the last one.
    advance(1, NONE, ACTION_RESET);
    advance(48, RIGHT);
    require(game.mode == PLAYING && game.head == cell(COLS - 1, 7) &&
            shot.state.cells[game.head] == game.length, "Cannot reach the final column");
    advance(3);
    require(game.mode == LOST && game.head == cell(COLS - 1, 7), "Right wall collision");
    std::puts("GPU smoke passed (rendering, movement, growth, pause, restart, collisions).");
    checkRules(gpu, capture, [&](const GameState& fixture) { gpu.restoreState(fixture); });
    checkProgress(gpu, capture);
    std::puts("GPU sound events passed (start, move, turn, apple, bonus, shed, ripen, eat skin, pause, resume, reset, loss, async delivery).");
}

} // namespace snake
