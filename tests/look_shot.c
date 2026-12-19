/* Pictures of every page at several sizes, full screen and window, and how long a frame takes to draw. The real window
   and controls, placed off the screen so nothing shows.
     look_shot.exe <hub folder> <folder for the .bmp files>       (its RecompHub.ini should have auto_update=0, music=0) */
#define wWinMain hub_wWinMain
#include "hub.c"
#undef wWinMain

static void pump(int ms) {
    DWORD end = GetTickCount() + ms;
    MSG m;
    do {
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        Sleep(5);
    } while ((int)(end - GetTickCount()) > 0);
}
static void shot(const wchar_t* dir, const wchar_t* name) {
    RECT r;
    GetClientRect(g_wnd, &r);
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), r.right, -r.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0}};
    void* px;
    HDC sc = GetDC(NULL), dc = CreateCompatibleDC(sc);
    HBITMAP b = CreateDIBSection(sc, &bi, DIB_RGB_COLORS, &px, NULL, 0);
    SelectObject(dc, b);
    PrintWindow(g_wnd, dc, 3);
    GdiFlush();
    BITMAPFILEHEADER h = {0x4D42, 0, 0, 0, sizeof h + sizeof bi.bmiHeader};
    wchar_t p[MAX_PATH];
    path_join(p, dir, name);
    FILE* f = _wfopen(p, L"wb");
    fwrite(&h, sizeof h, 1, f);
    fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, f);
    fwrite(px, 4, (size_t)r.right * r.bottom, f);
    fclose(f);
    DeleteDC(dc);
    DeleteObject(b);
    ReleaseDC(NULL, sc);
}
static void frame_time(const wchar_t* what) { /* the picked tile growing: every frame is a new size, the slowest case */
    double worst = 0, total = 0;
    HDC dc = GetDC(g_wnd);
    for (int k = 0; k < 20; k++) {
        g_ta[1].scale = 1.f + .003f * k;
        g_ta[1].lit = 1.f;
        g_dirty = TRUE;
        double t = now_s();
        paint_window(dc);
        t = now_s() - t;
        total += t;
        if (t > worst) worst = t;
    }
    ReleaseDC(g_wnd, dc);
    wprintf(L"  %s: %.1f ms a frame, %.1f the slowest\n", what, total / 20 * 1000, worst * 1000);
}
int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 3) return 2;
    static const struct { int w, h, dpi; } sizes[] = {{0, 0, 96}, {0, 0, 144}, {1920, 1080, 96}, {2560, 1440, 96}, {1920, 1200, 96}, {3440, 1440, 96}, {1280, 1024, 96}, {3840, 2160, 144}};
    SetProcessDPIAware();
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS | ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&icc);
    wcscpy(g_dir, argv[1]);
    path_join(g_ini, g_dir, L"RecompHub.ini");
    g_inst = GetModuleHandleW(NULL);
    g_white = CreateSolidBrush(RGB(255, 255, 255));
    make_fonts();
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = g_inst;
    wc.lpszClassName = L"RecompHubShot";
    RegisterClassW(&wc);
    CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"RecompHubShot", L"", WS_POPUP | WS_CLIPCHILDREN, -20000, -20000, 880, 528, NULL, NULL, g_inst, NULL);
    ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
    for (size_t s = 0; s < sizeof sizes / sizeof *sizes; s++) {
        g_base_dpi = sizes[s].dpi;
        g_full = sizes[s].w != 0;
        fit_layout(sizes[s].w, sizes[s].h);
        int w = g_full ? sizes[s].w : S(CLIENT_W), h = g_full ? sizes[s].h : S(CLIENT_H);
        SetWindowPos(g_wnd, NULL, -20000, -20000, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        wchar_t n[64], size[40];
        _snwprintf(size, 40, L"%s%dx%d", g_full ? L"full" : L"window", w, h);
        static const int pages[] = {PAGE_HOME, PAGE_HOME, 0, PAGE_ONLINE, PAGE_OPTIONS, PAGE_MODS};
        for (int p = 0; p < 6; p++) {
            hub_set("look", p == 1 ? L"classic" : NULL);
            g_mods_game = 0;
            go_page(pages[p]);
            if (p == 0) { g_hover = HIT_FULL; redraw(); }
            if (p == 1) { g_hover = 1; set_sel(1); redraw(); }
            pump(p < 2 ? 900 : 500);
            _snwprintf(n, 64, L"%s-%d.bmp", size, p);
            if (p == 0) { shot(argv[2], n); redraw(); pump(150); } /* just after a resize, Windows hands back the old picture */
            if (p == 5) for (int i = 0; i < 2; i++) { /* two mods, so their tick boxes show */
                LVITEMW it = {LVIF_TEXT, i};
                it.pszText = L"A mod";
                g_filling_mods = TRUE;
                ListView_InsertItem(ctl(ID_MLIST), &it);
                ListView_SetCheckState(ctl(ID_MLIST), i, i);
                g_filling_mods = FALSE;
                pump(60);
            }
            shot(argv[2], n);
            if (p < 2) { set_sel(1); _snwprintf(n, 64, L"%s %s", size, p ? L"classic" : L"Wii"); frame_time(n); }
        }
    }
    hub_set("look", NULL);
    return 0;
}
