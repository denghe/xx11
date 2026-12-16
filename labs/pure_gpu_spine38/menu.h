#pragma once

struct Menu {
    struct Scene {
        const char *model;
        const wchar_t *title;
        const wchar_t *description;
        bool aim;
    };
    static constexpr Scene scenes[] = {{"spineboy-ess", L"Spineboy ESS", L"基础骨骼动画", false},
                                       {"spineboy-pro", L"Spineboy Pro", L"网格变形 + IK", false},
                                       {"spineboy-pro", L"Spineboy Aim", L"瞄准约束 + IK", true},
                                       {"raptor-pro", L"Raptor Pro", L"骑乘动画 + IK", false}};
    static constexpr uint counts[] = {10000, 50000, 100000};
    static constexpr COLORREF background = RGB(16, 24, 38);
    static constexpr COLORREF accent = RGB(92, 223, 196);
    HWND window{};
    HBRUSH brush = CreateSolidBrush(background);
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> thumbnails{nullptr, stbi_image_free};
    std::future<Gpu::Result> task;
    int model = 0, amount = 2, resolution = 0;
    bool smoke = false;
    bool previewing = false;
    int step = 0;
    ~Menu() { DeleteObject(brush); }

    void draw(const DRAWITEMSTRUCT &item) {
        auto dc = item.hDC;
        int id = int(item.CtlID);
        bool card = id >= IDC_MODEL && id < IDC_MODEL + 4;
        bool selected = id == IDC_MODEL + model || id == IDC_COUNT + amount || id == IDC_RESOLUTION + resolution;
        bool primary = id == IDC_PREVIEW;
        bool disabled = item.itemState & ODS_DISABLED;
        RECT box = item.rcItem;
        auto fill = [&](COLORREF color) {
            SetDCBrushColor(dc, color);
            FillRect(dc, &box, (HBRUSH)GetStockObject(DC_BRUSH));
        };
        fill(selected ? accent : RGB(53, 69, 89));
        InflateRect(&box, selected ? -2 : -1, selected ? -2 : -1);
        fill(disabled                        ? RGB(31, 40, 55)
             : item.itemState & ODS_SELECTED ? RGB(60, 139, 133)
             : primary                       ? accent
             : selected                      ? RGB(24, 67, 72)
                                             : RGB(31, 44, 63));
        SetBkMode(dc, TRANSPARENT);
        auto old = SelectObject(dc, (HFONT)SendMessageW(item.hwndItem, WM_GETFONT, 0, 0));
        auto line = [&](const wchar_t *text, RECT area, COLORREF color) {
            SetTextColor(dc, disabled ? RGB(126, 143, 161) : color);
            DrawTextW(dc, text, -1, &area, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        };
        if (card) {
            int i = id - IDC_MODEL;
            int width = box.right - box.left, height = box.bottom - box.top;
            int split = box.top + height * 68 / 100;
            int w = std::min<int>(width, (split - box.top) * 240 / 270);
            int h = w * 270 / 240;
            RECT imageArea{box.left, box.top, box.right, split};
            SetDCBrushColor(dc, RGB(14, 24, 40));
            FillRect(dc, &imageArea, (HBRUSH)GetStockObject(DC_BRUSH));
            BITMAPINFO bitmap{};
            bitmap.bmiHeader = {sizeof(BITMAPINFOHEADER), 960, -270, 1, 32, BI_RGB};
            SetStretchBltMode(dc, HALFTONE);
            SetBrushOrgEx(dc, 0, 0, nullptr);
            StretchDIBits(dc, box.left + (width - w) / 2, box.top + (split - box.top - h) / 2, w, h, i * 240, 0,
                          240, 270, thumbnails.get(), &bitmap, DIB_RGB_COLORS, SRCCOPY);
            int middle = (split + box.bottom) / 2;
            line(scenes[i].title, {box.left, split, box.right, middle}, selected ? accent : RGB(242, 247, 255));
            line(scenes[i].description, {box.left, middle - 2, box.right, box.bottom - 2}, RGB(173, 195, 214));
        } else {
            wchar_t label[64]{};
            GetWindowTextW(item.hwndItem, label, 64);
            line(label, box, primary ? background : selected ? accent : RGB(238, 244, 255));
        }
        if (item.itemState & ODS_FOCUS) {
            InflateRect(&box, -3, -3);
            DrawFocusRect(dc, &box);
        }
        SelectObject(dc, old);
    }

    void status(const wchar_t *text) { SetDlgItemTextW(window, IDC_STATUS, text); }
    void controls(bool enabled) {
        for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            int id = GetDlgCtrlID(child);
            if (id >= IDC_MODEL && id != IDC_STATUS)
                EnableWindow(child, enabled);
        }
    }
    void select(int id) {
        if (id >= IDC_MODEL && id < IDC_MODEL + 4)
            model = id - IDC_MODEL;
        else if (id >= IDC_COUNT && id < IDC_COUNT + 3)
            amount = id - IDC_COUNT;
        else if (id >= IDC_RESOLUTION && id < IDC_RESOLUTION + 2)
            resolution = id - IDC_RESOLUTION;
        else
            return;
        status(L"预览中滚轮缩放，右键拖动，Esc 返回菜单。\n性能测试将预热 96 帧，再逐帧测量 512 帧。");
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    void command(int id) {
        if (id == IDCANCEL) {
            EndDialog(window, 0);
            return;
        }
        if (task.valid())
            return;
        if (id != IDC_PREVIEW && id != IDC_BENCH) {
            select(id);
            return;
        }
        auto scene = scenes[model];
        uint count = counts[amount], width = 1920u << resolution, height = 1080u << resolution;
        if (id == IDC_PREVIEW) {
            previewing = true;
            ShowWindow(window, SW_HIDE);
            Model data(scene.model, scene.aim);
            Gpu gpu(data, count, width, height);
            gpu.preview(smoke ? 1 : 0, scene.title, true);
            previewing = false;
            ShowWindow(window, SW_SHOW);
            SetFocus(GetDlgItem(window, IDC_PREVIEW));
            return;
        }
        controls(false);
        status(L"正在验证骨骼和网格，随后测量 512 帧…");
        task = std::async(std::launch::async, [=] {
            Model data(scene.model, scene.aim);
            Gpu gpu(data, count, width, height);
            gpu.validate(data, nullptr);
            return gpu.benchmark(512, 1);
        });
    }
    void capture(const char *path) {
        RECT area{};
        GetClientRect(window, &area);
        int w = area.right, h = area.bottom;
        HDC dc = CreateCompatibleDC(nullptr);
        require(dc != nullptr, "Menu capture DC failed");
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
        void *bits = nullptr;
        auto bmp = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bmp) {
            DeleteDC(dc);
            throw std::runtime_error("Menu capture bitmap failed");
        }
        auto old = SelectObject(dc, bmp);
        POINT origin{};
        ClientToScreen(window, &origin);
        GetWindowRect(window, &area);
        SetViewportOrgEx(dc, area.left - origin.x, area.top - origin.y, nullptr);
        SendMessageW(window, WM_PRINT, (WPARAM)dc, PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
        GdiFlush();
        auto pixels = static_cast<unsigned char *>(bits);
        for (int i = 0; i < w * h * 4; i += 4) {
            std::swap(pixels[i], pixels[i + 2]);
            pixels[i + 3] = 255;
        }
        int ok = stbi_write_png(path, w, h, 4, pixels, w * 4);
        SelectObject(dc, old);
        DeleteObject(bmp);
        DeleteDC(dc);
        require(ok, "Menu capture failed");
    }
    void tick() {
        if (task.valid()) {
            if (task.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            auto r = task.get();
            controls(true);
            wchar_t result[256];
            std::swprintf(result, 256,
                          L"GPU 平均 %.3f ms     动画 %.3f ms     绘制 %.3f ms\n离屏吞吐量 %.1f FPS     ·     512 "
                          L"帧，逐帧提交",
                          r.total, r.animation, r.draw, r.fps);
            status(result);
            SetFocus(GetDlgItem(window, IDC_BENCH));
            if (smoke)
                capture("menu-result.png");
        }
        if (!smoke)
            return;
        if (step == 0) {
            ShowWindow(window, SW_SHOWNOACTIVATE);
            capture("menu-smoke.png");
        }
        // Invoke the same control callbacks without synthesizing user input.
        if (step < 4) {
            int i = step++;
            SendDlgItemMessageW(window, IDC_MODEL + i, BM_CLICK, 0, 0);
            SendDlgItemMessageW(window, IDC_COUNT + i % 3, BM_CLICK, 0, 0);
            SendDlgItemMessageW(window, IDC_RESOLUTION + (i == 1), BM_CLICK, 0, 0);
            require(model == i && amount == i % 3 && resolution == (i == 1), "Menu selection failed");
            SendDlgItemMessageW(window, i == 2 ? IDC_BENCH : IDC_PREVIEW, BM_CLICK, 0, 0);
            require(task.valid() == (i == 2), "Menu action failed");
        } else {
            printf("Menu smoke passed: four models, three previews, one benchmark\n");
            command(IDCANCEL);
        }
    }
    static INT_PTR CALLBACK handle(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        auto self = reinterpret_cast<Menu *>(GetWindowLongPtrW(hwnd, DWLP_USER));
        if (msg == WM_INITDIALOG) {
            self = reinterpret_cast<Menu *>(l);
            self->window = hwnd;
            SetWindowLongPtrW(hwnd, DWLP_USER, l);
            self->select(IDC_MODEL);
            if (!SetTimer(hwnd, 1, 100, nullptr))
                EndDialog(hwnd, 1);
            return TRUE;
        }
        if (!self)
            return FALSE;
        try {
            switch (msg) {
            case WM_CTLCOLORDLG:
                return reinterpret_cast<INT_PTR>(self->brush);
            case WM_CTLCOLORSTATIC:
                SetTextColor((HDC)w, RGB(204, 219, 235));
                SetBkColor((HDC)w, background);
                return reinterpret_cast<INT_PTR>(self->brush);
            case WM_DRAWITEM:
                self->draw(*reinterpret_cast<const DRAWITEMSTRUCT *>(l));
                return TRUE;
            case WM_COMMAND:
                if (HIWORD(w) == BN_CLICKED)
                    self->command(LOWORD(w));
                return TRUE;
            case WM_TIMER:
                if (!self->previewing)
                    self->tick();
                return TRUE;
            case WM_CLOSE:
                self->command(IDCANCEL);
                return TRUE;
            }
        } catch (const std::exception &e) {
            self->previewing = false;
            fprintf(stderr, "Menu error: %s\n", e.what());
            if (self->smoke)
                EndDialog(hwnd, 1);
            else {
                ShowWindow(hwnd, SW_SHOW);
                self->controls(true);
                SetDlgItemTextA(hwnd, IDC_STATUS, e.what());
            }
            return TRUE;
        }
        return FALSE;
    }
    int run(bool test) {
        smoke = test;
        int w, h, n;
        auto data = resource(IDR_THUMBS, "Menu thumbnails");
        thumbnails.reset(stbi_load_from_memory(reinterpret_cast<const stbi_uc *>(data.data()), int(data.size()),
                                               &w, &h, &n, 4));
        require(thumbnails && w == 960 && h == 270, "Invalid menu thumbnails");
        for (int i = 0; i < w * h * 4; i += 4)
            std::swap(thumbnails.get()[i], thumbnails.get()[i + 2]);
        auto result = DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_MENU), nullptr, handle,
                                      reinterpret_cast<LPARAM>(this));
        require(result != -1, "Menu creation failed");
        return int(result);
    }
};
