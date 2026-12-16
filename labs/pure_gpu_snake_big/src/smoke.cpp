#include "gpu.h"
#include "capture.h"

#include <DirectXPackedVector.h>
#include <wincodec.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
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
    const float rim = nits(640, 384), bodyRim = nits(604, 385), glint = nits(814, 396);
    // The wordmark and the footer keycap text apply the 2x UI gain to paper white.
    const float wordmark = nits(278, 43), footerKey = nits(1171, FOOTER_KEYS_Y - 7);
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
                scaled(nits(814, 396), glint, scenePercent) && scaled(nits(278, 43), wordmark, scenePercent) &&
                scaled(nits(1171, FOOTER_KEYS_Y - 7), footerKey, scenePercent), "Incorrect HDR scene brightness");
        require(scaled(nits(640, 384), rim, rimPercent) && scaled(nits(604, 385), bodyRim, rimPercent),
                "Incorrect HDR snake rim brightness");
        std::printf("HDR scene %d%%, rim %d%% (nits): rim %.1f, apple %.1f\n",
                    scenePercent, rimPercent, nits(640, 384), nits(814, 396));
    };
    for (int y : {SCENE_SLIDER_Y, RIM_SLIDER_Y}) {
        // The thumb has a dark center between two bright edges.
        require(nits(SLIDER_X, y) < 2 && nits(SLIDER_X - 5, y) > 100 && nits(SLIDER_X + 5, y) > 100,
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
                std::abs(nits(278, 43) - wordmark) < 0.01f,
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

static void checkBody(const GameState& state) {
    const auto& g = state.header;
    require(g.length == 10 + g.score && g.length <= CELL_COUNT && g.tailSlot >= 1 && g.tailSlot <= CELL_COUNT,
            "Invalid snake length or tail slot");
    std::vector<uint> positions(g.length + 1, CELL_COUNT);
    for (uint cell = 0; cell < CELL_COUNT; ++cell) {
        uint slot = state.cells[cell];
        if (!slot) continue;
        uint age = CellAge(slot, g.tailSlot);
        require(slot <= CELL_COUNT && age <= g.length && positions[age] == CELL_COUNT, "Invalid or duplicate slot");
        positions[age] = cell;
    }
    require(positions[1] == g.tail && positions[g.length] == g.head, "Body endpoints disagree with header");
    for (uint age = 2; age <= g.length; ++age) {
        uint a = positions[age - 1], b = positions[age];
        uint gap = std::max(a, b) - std::min(a, b);
        require(b < CELL_COUNT && (gap == COLS || (gap == 1 && a / COLS == b / COLS)), "Disconnected body");
    }
    require(g.food < CELL_COUNT && !state.cells[g.food], "Food must respawn on a free cell");
}

static void bigSmokeTest(Gpu& gpu, bool capture) {
    Snapshot shot{};
    const Game& game = shot.state.header;
    const auto cell = [](uint x, uint y) { return y * COLS + x; };
    uint timeMs = 0;
    auto advance = [&](uint frames, uint direction = NONE, uint actions = 0, float speed = 1.0f) {
        for (uint i = 0; i < frames; ++i) {
            timeMs += 50;
            Frame input{50, i ? NONE : direction, i ? 0u : actions, 1234, timeMs};
            input.fps = 1000 / input.deltaMs;
            input.zoom = 16.0f;
            input.speed = speed;
            gpu.submit(input, i + 1 == frames ? &shot : nullptr);
        }
    };

    Frame initial{0, NONE, ACTION_INIT, 1234, 0};
    initial.zoom = 16.0f;
    initial.speed = 1.0f;
    gpu.submit(initial, &shot);
    require(gpu.hdrStatus() != HDR_OFF, "HDR should start enabled when supported");
    if (gpu.hdrStatus() == HDR_ON) {
        Frame sdr{0, NONE, ACTION_RESET | ACTION_TOGGLE_HDR, 1234, 0};
        sdr.zoom = 16.0f;
        sdr.speed = 1.0f;
        gpu.submit(sdr, &shot);
        require(gpu.hdrStatus() == HDR_OFF, "Cannot switch to SDR for captures");
    }

    require(game.mode == READY && game.head == cell(START_X, START_Y) && game.length == 10 &&
            game.score == 0 && game.food == cell(START_X + 5, START_Y), "Initial state");
    require(game.tail == game.head - 9 && game.tailSlot == 1, "Initial tail");
    checkBody(shot.state);
    if (capture) {
        checkImage(shot, "big-ready.ppm", true);
        checkSavedPng(shot);
    }

    // Start and let one fixed tick run. The default camera should keep the
    // initial head near the center of the viewport.
    advance(3, NONE, ACTION_SPACE);
    require(game.mode == PLAYING && game.head == cell(START_X + 1, START_Y) && game.length == 10,
            "Initial move");
    advance(12);
    require(game.head == cell(START_X + 5, START_Y) && game.length == 11 && game.score == 1,
            "Eating and scoring");
    checkBody(shot.state);
    if (capture) {
        checkImage(shot, "big-playing.ppm", true);
        checkSavedPng(shot);
    }

    advance(1, NONE, ACTION_SPACE);
    require(game.mode == PAUSED && game.head == cell(START_X + 5, START_Y), "Pause");
    advance(1, NONE, ACTION_SPACE);
    require(game.mode == PLAYING, "Resume");
    advance(1, NONE, ACTION_RESET);
    require(game.mode == READY && game.score == 0 && game.head == cell(START_X, START_Y), "Reset");

    advance(3, UP, ACTION_SPACE);
    require(game.head == cell(START_X, START_Y - 1), "First queued turn");
    advance(3, LEFT);
    require(game.head == cell(START_X - 1, START_Y - 1), "Second queued turn");

    advance(3, DOWN);
    require(game.mode == LOST, "Expected a collision with the body");
    advance(1, NONE, ACTION_RESET);
    advance(3, UP);
    advance(12, LEFT);
    advance(3, DOWN);
    require(game.mode == PLAYING && game.head == cell(START_X - 4, START_Y), "Could not enter vacated tail");
    checkBody(shot.state);

    // Drive to the top edge. The camera should stop at the board boundary
    // instead of centering the head and revealing empty space above it.
    advance(1, NONE, ACTION_RESET);
    advance(450, UP);
    require(game.mode == PLAYING && game.head == cell(START_X, 0), "Top edge");
    if (capture) {
        checkImage(shot, "big-edge.ppm", true);
        checkSavedPng(shot);
    }

    // Auto mode starts on the cycle and follows the normal random food.
    advance(1, NONE, ACTION_RESET);
    advance(1, NONE, ACTION_TOGGLE_AUTO);
    require(game.food == cell(START_X + 5, START_Y), "Auto changed the random initial food");
    advance(3);
    require(game.autoMode == 1 && game.mode == PLAYING && game.head == cell(START_X + 1, START_Y),
            "Auto cycle did not start");
    advance(12);
    require(game.length == 11 && game.score == 1 && game.head == cell(START_X + 5, START_Y),
            "Auto cycle did not eat the initial food");
    advance(1, NONE, ACTION_TOGGLE_AUTO);
    require(game.autoMode == 0, "Auto mode did not turn off");

    // Two replays cover the same simulation time with different frame counts.
    const uint replaySeed = game.seed;
    advance(1, NONE, ACTION_RESET);
    advance(1, NONE, ACTION_TOGGLE_AUTO);
    advance(600, NONE, 0, 10000.0f);
    require(game.autoMode == 1 && game.mode == PLAYING && game.score == 3149,
            "High speed auto diverged from the fixed-seed replay");
    checkBody(shot.state);
    const auto* status = shot.rgba.data() + (FOOTER_STATUS_Y - 7) * CANVAS_W;
    require(status[1134] != status[0] && status[1220] != status[0] && status[1232] == status[1220],
            "Unexpected FPS readout");
    const Game expected = game;
    const std::vector<uint> grid(shot.state.cells, shot.state.cells + CELL_COUNT);
    gpu.submit({0, NONE, ACTION_INIT, replaySeed});
    advance(1, NONE, ACTION_TOGGLE_AUTO);
    advance(60, NONE, 0, SPEED_MAX);
    require(!std::memcmp(&expected, &game, sizeof(Game)) &&
            std::equal(grid.begin(), grid.end(), shot.state.cells),
            "100000x replay differs from ten times as many 10000x frames");
    checkBody(shot.state);
    if (capture) checkImage(shot, "big-fast.ppm", true);
    std::printf("Auto high-speed score %u, length %u\n", game.score, game.length);
    advance(1, NONE, ACTION_RESET);
    advance(1, NONE, ACTION_TOGGLE_AUTO);
    require(game.autoMode == 0, "High speed auto did not turn off");

    // A bent body cannot join the cycle; the UI must report a blocked state.
    advance(1, NONE, ACTION_RESET);
    advance(3, UP, ACTION_SPACE);
    advance(3, LEFT);
    advance(1, NONE, ACTION_TOGGLE_AUTO);
    require(game.autoMode == 2, "Bent auto body was not blocked");
    advance(1, NONE, ACTION_RESET);
    require(game.autoMode == 0 && game.mode == READY, "Reset did not clear blocked auto");

    std::puts("GPU smoke passed (300-row board, movement, growth, pause, reset, camera edge, auto cycle).");
}

void smokeTest(Gpu& gpu, bool capture) {
    require(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "Cannot initialize WIC");
    struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
    checkSdrClipboard();
    checkHdrClipboard();
    if constexpr (CELL_COUNT != 528) {
        bigSmokeTest(gpu, capture);
        return;
    }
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
            input.speed = 1.0f;
            gpu.submit(input, i + 1 == frames ? &shot : nullptr);
        }
    };
    auto cell = [](uint x, uint y) { return y * COLS + x; };

    // Check startup in the actual output format, then capture portable SDR images.
    gpu.submit({0, NONE, ACTION_INIT, 1234, 0}, &shot);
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
        const uint rim = shot.rgba.at(384 * CANVAS_W + 640);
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
    const uint neutralRim = shot.rgba.at(384 * CANVAS_W + 640);
    const uint neutralWordmark = shot.rgba.at(43 * CANVAS_W + 278);
    const uint neutralFooter = shot.rgba.at((FOOTER_KEYS_Y - 7) * CANVAS_W + 186);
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
            (shot.rgba.at(384 * CANVAS_W + 640) & 255) < (fixedRim & 255),
            "SDR rim slider failed to isolate the scene");
    advance(1, NONE, ACTION_CHECK_DISPLAY);
    require(game.mode == READY && game.head == cell(16, 7) && game.length == 10 &&
            shot.state.cells[cell(9, 9)] == 1 && game.food == cell(21, 7), "Initial state");
    checkImage(shot, "ready.ppm", capture);
    const auto* row = shot.rgba.data() + CANVAS_W * (CANVAS_H / 2);
    for (uint x = 0; x < 40; ++x)
        require(row[x] == row[0] && row[CANVAS_W - 1 - x] == row[0], "Unexpected side margin");
    require(row[40] != row[0] && row[CANVAS_W - 41] == row[40], "Expected two 40-pixel margins");
    if (capture) checkSavedPng(shot);

    advance(1, NONE, ACTION_SPACE);
    advance(2, LEFT);
    require(game.mode == PLAYING && game.head == cell(17, 7) && shot.state.cells[cell(9, 9)] == 0,
            "First tick or reverse rejection");
    advance(12);
    require(game.head == cell(21, 7) && game.length == 11 && game.score == 1 && game.best == 1,
            "Eating and scoring");
    require(game.food < CELL_COUNT && !shot.state.cells[game.food], "Food must respawn on a free cell");
    checkImage(shot, "playing.ppm", capture);

    advance(5, NONE, ACTION_SPACE);
    require(game.mode == PAUSED && game.head == cell(21, 7), "Pause did not freeze movement");
    checkImage(shot, "paused.ppm", capture);
    advance(1, NONE, ACTION_SPACE);
    require(game.mode == PLAYING, "Resume");
    advance(4, NONE, ACTION_BLUR);
    require(game.mode == PAUSED && game.head == cell(21, 7), "Focus loss");
    advance(1, NONE, ACTION_RESET);
    require(game.mode == READY && game.score == 0 && game.best == 1, "Reset and high score");

    // Both turns arrive before the first 150 ms tick. They must execute in order.
    advance(1, UP);
    advance(2, LEFT);
    require(game.head == cell(16, 6), "First queued turn");
    advance(3);
    require(game.head == cell(15, 6), "Second queued turn");
    advance(3, DOWN);
    require(game.mode == LOST, "Self collision");
    checkImage(shot, "lost.ppm", capture);
    advance(1, NONE, ACTION_SPACE);
    require(game.mode == PLAYING && game.head == cell(16, 7), "Restart after loss");
    advance(24, UP);
    require(game.mode == LOST, "Wall collision");

    // Approach the initial bend from above just as the tail vacates that cell.
    advance(1, NONE, ACTION_RESET);
    advance(3, UP);
    advance(12, LEFT);
    require(game.tail == cell(12, 7), "Expected tail at the bend");
    advance(3, DOWN);
    require(game.mode == PLAYING && game.head == cell(12, 7), "Entering the departing tail");

    // Cross the new columns and verify the right wall is just beyond the last one.
    advance(1, NONE, ACTION_RESET);
    advance(48, RIGHT);
    require(game.mode == PLAYING && game.head == cell(COLS - 1, 7) &&
            CellAge(shot.state.cells[game.head], game.tailSlot) == game.length, "Cannot reach the final column");
    advance(3);
    require(game.mode == LOST && game.head == cell(COLS - 1, 7), "Right wall collision");
    std::puts("GPU smoke passed (rendering, movement, growth, pause, restart, collisions).");
}

} // namespace snake
