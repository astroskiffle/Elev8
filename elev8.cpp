// Elev8 1.0 by Astroskiffle (https://github.com/astroskiffle). Win32 app. Build with MinGW-w64:
// g++ -O2 -std=c++17 -municode -mwindows -static obj2heightmap.cpp -o Elev8.exe -lcomdlg32 -lgdi32 -lshell32 -lz
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <zlib.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

struct V { double c[3]; };
static std::vector<V> verts;
static std::vector<int> tris;          // 3 vertex indices per triangle
static std::vector<float> height;      // N*N values, 0..1
static std::vector<uint32_t> preview;
static int N = 1025;
const int PV = 600, TOP = 84;
static HWND cbAxis, cbSize, cbBits, ckInv, ckFx, ckFy, stInfo;

const int ID_ABOUT = 9;

static void about(HWND hw) {
    const wchar_t* text =
        L"Elev8\nVersion 1.0\nby Astroskiffle\n\n"
        L"Turns a Wavefront OBJ model into a PNG heightmap for Heightmap Studio, "
        L"projected along the X, Y or Z axis.\n\n"
        L"https://github.com/astroskiffle\n\nOpen the GitHub page in your browser?";
    if (MessageBoxW(hw, text, L"About Elev8", MB_YESNO | MB_ICONINFORMATION | MB_DEFBUTTON2) == IDYES)
        ShellExecuteW(hw, L"open", L"https://github.com/astroskiffle", nullptr, nullptr, SW_SHOWNORMAL);
}

static bool loadObj(const wchar_t* path) {
    std::ifstream f{std::filesystem::path(path)};
    if (!f) return false;
    std::vector<V> v; std::vector<int> t; std::string line;
    while (std::getline(f, line)) {
        std::istringstream s(line); std::string tag; s >> tag;
        if (tag == "v") {
            V p{}; if (s >> p.c[0] >> p.c[1] >> p.c[2]) v.push_back(p);
        } else if (tag == "f") {
            std::vector<int> face; std::string tok;
            while (s >> tok) {
                long i = std::strtol(tok.c_str(), nullptr, 10);
                if (i < 0) i += (long)v.size() + 1;       // relative index
                if (i >= 1 && i <= (long)v.size()) face.push_back((int)i - 1);
            }
            for (size_t k = 2; k < face.size(); k++)      // fan triangulation
                t.insert(t.end(), {face[0], face[k - 1], face[k]});
        }
    }
    if (t.empty()) return false;
    verts.swap(v); tris.swap(t);
    return true;
}

static bool checked(HWND h) { return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }

// Orthographic top-down projection with a z-buffer (highest surface wins).
static void render() {
    if (tris.empty()) return;
    int up = (int)SendMessageW(cbAxis, CB_GETCURSEL, 0, 0);
    wchar_t buf[16]; GetWindowTextW(cbSize, buf, 16); N = _wtoi(buf);
    // image right / image down axes for each up axis
    int a = up == 0 ? 1 : 0;
    int b = up == 2 ? 1 : 2;
    double sb = up == 1 ? 1 : -1;
    double sh = checked(ckInv) ? -1 : 1;
    double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
    for (int i : tris) {
        double p[3] = {verts[i].c[a], sb * verts[i].c[b], sh * verts[i].c[up]};
        for (int k = 0; k < 3; k++) { lo[k] = std::min(lo[k], p[k]); hi[k] = std::max(hi[k], p[k]); }
    }
    double w = hi[0] - lo[0], d = hi[1] - lo[1], range = hi[2] - lo[2];
    double span = std::max(w, d);
    if (span <= 0) span = 1;
    double s = (N - 1) / span;
    double ox = (N - 1 - w * s) / 2, oy = (N - 1 - d * s) / 2;   // centre the model
    height.assign((size_t)N * N, 0.f);
    for (size_t t = 0; t < tris.size(); t += 3) {
        double x[3], y[3], z[3];
        for (int k = 0; k < 3; k++) {
            const V& p = verts[tris[t + k]];
            x[k] = (p.c[a] - lo[0]) * s + ox;
            y[k] = (sb * p.c[b] - lo[1]) * s + oy;
            z[k] = range > 0 ? (sh * p.c[up] - lo[2]) / range : 1.0;
        }
        double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        if (std::fabs(area) < 1e-12) continue;                   // edge-on triangle
        int x0 = std::max(0, (int)std::ceil(std::min({x[0], x[1], x[2]}) - 1e-6));
        int x1 = std::min(N - 1, (int)std::floor(std::max({x[0], x[1], x[2]}) + 1e-6));
        int y0 = std::max(0, (int)std::ceil(std::min({y[0], y[1], y[2]}) - 1e-6));
        int y1 = std::min(N - 1, (int)std::floor(std::max({y[0], y[1], y[2]}) + 1e-6));
        for (int py = y0; py <= y1; py++)
            for (int px = x0; px <= x1; px++) {
                double w0 = ((x[1] - px) * (y[2] - py) - (x[2] - px) * (y[1] - py)) / area;
                double w1 = ((x[2] - px) * (y[0] - py) - (x[0] - px) * (y[2] - py)) / area;
                double w2 = 1 - w0 - w1;
                if (w0 < -1e-7 || w1 < -1e-7 || w2 < -1e-7) continue;
                float h = (float)std::clamp(w0 * z[0] + w1 * z[1] + w2 * z[2], 0.0, 1.0);
                float& dst = height[(size_t)py * N + px];
                dst = std::max(dst, h);
            }
    }
    bool fx = checked(ckFx), fy = checked(ckFy);
    for (int r = 0; fx && r < N; r++)
        std::reverse(height.begin() + (size_t)r * N, height.begin() + (size_t)(r + 1) * N);
    for (int r = 0; fy && r < N / 2; r++)
        std::swap_ranges(height.begin() + (size_t)r * N, height.begin() + (size_t)(r + 1) * N,
                         height.begin() + (size_t)(N - 1 - r) * N);
    preview.resize(PV * PV);
    for (int r = 0; r < PV; r++)
        for (int c = 0; c < PV; c++) {
            uint32_t g = (uint32_t)(height[(size_t)(r * N / PV) * N + c * N / PV] * 255 + .5f);
            preview[r * PV + c] = g * 0x010101u;
        }
    wchar_t info[200];
    swprintf(info, 200, L"%zu triangles. Model size: width %.3f, depth %.3f, height %.3f",
             tris.size() / 3, w, d, range);
    SetWindowTextW(stInfo, info);
}

static void chunk(FILE* f, const char* type, const unsigned char* data, uint32_t len) {
    auto be = [f](uint32_t v) { for (int s = 24; s >= 0; s -= 8) fputc((v >> s) & 255, f); };
    be(len);
    fwrite(type, 1, 4, f);
    uLong crc = crc32(0, (const Bytef*)type, 4);
    if (len) { fwrite(data, 1, len, f); crc = crc32(crc, data, len); }
    be((uint32_t)crc);
}

static bool savePng(const wchar_t* path, int bits) {
    int bpp = bits / 8;
    std::vector<unsigned char> raw;
    raw.reserve((size_t)N * (N * bpp + 1));
    for (int r = 0; r < N; r++) {
        raw.push_back(0);                                   // filter: none
        for (int c = 0; c < N; c++) {
            unsigned v = (unsigned)(height[(size_t)r * N + c] * (bits == 16 ? 65535 : 255) + .5f);
            if (bits == 16) raw.push_back(v >> 8);
            raw.push_back(v & 255);
        }
    }
    uLongf len = compressBound((uLong)raw.size());
    std::vector<unsigned char> z(len);
    if (compress2(z.data(), &len, raw.data(), (uLong)raw.size(), 6) != Z_OK) return false;
    FILE* f = _wfopen(path, L"wb");
    if (!f) return false;
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    unsigned char h[13] = {0, 0, (unsigned char)(N >> 8), (unsigned char)N,
                           0, 0, (unsigned char)(N >> 8), (unsigned char)N,
                           (unsigned char)bits, 0, 0, 0, 0};   // greyscale
    chunk(f, "IHDR", h, 13);
    chunk(f, "IDAT", z.data(), (uint32_t)len);
    chunk(f, "IEND", nullptr, 0);
    bool ok = !ferror(f);
    return fclose(f) == 0 && ok;
}

static HWND ctl(HWND p, const wchar_t* cls, const wchar_t* text, DWORD style,
                int x, int y, int w, int h, int id) {
    HWND c = CreateWindowW(cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h,
                           p, (HMENU)(INT_PTR)id, nullptr, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return c;
}

static HWND combo(HWND p, int x, int w, int id, std::initializer_list<const wchar_t*> items, int sel) {
    HWND c = ctl(p, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, x, 10, w, 220, id);
    for (auto s : items) SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)s);
    SendMessageW(c, CB_SETCURSEL, sel, 0);
    return c;
}

static void refresh(HWND hw) {
    SetCursor(LoadCursor(nullptr, IDC_WAIT));
    render();
    InvalidateRect(hw, nullptr, TRUE);
}

static LRESULT CALLBACK proc(HWND hw, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_CREATE) {
        ctl(hw, L"BUTTON", L"Open OBJ...", 0, 10, 9, 100, 26, 1);
        ctl(hw, L"STATIC", L"Up axis:", 0, 122, 14, 48, 18, 0);
        cbAxis = combo(hw, 172, 50, 2, {L"X", L"Y", L"Z"}, 1);
        ctl(hw, L"STATIC", L"Size:", 0, 234, 14, 32, 18, 0);
        cbSize = combo(hw, 268, 70, 3, {L"257", L"512", L"513", L"1024", L"1025", L"2048", L"2049", L"4096", L"4097"}, 4);
        cbBits = combo(hw, 348, 70, 4, {L"16-bit", L"8-bit"}, 0);
        ctl(hw, L"BUTTON", L"About (F1)", 0, 426, 9, 76, 26, ID_ABOUT);
        ctl(hw, L"BUTTON", L"Save PNG...", 0, 510, 9, 100, 26, 5);
        ckInv = ctl(hw, L"BUTTON", L"View from opposite side (invert heights)", BS_AUTOCHECKBOX, 10, 44, 250, 20, 6);
        ckFx = ctl(hw, L"BUTTON", L"Flip left/right", BS_AUTOCHECKBOX, 280, 44, 110, 20, 7);
        ckFy = ctl(hw, L"BUTTON", L"Flip top/bottom", BS_AUTOCHECKBOX, 400, 44, 120, 20, 8);
        stInfo = ctl(hw, L"STATIC", L"Open a Wavefront .obj file to begin.", 0, 10, 66, 600, 16, 0);
        return 0;
    }
    if (m == WM_COMMAND) {
        int id = LOWORD(wp), code = HIWORD(wp);
        wchar_t file[MAX_PATH] = L"";
        OPENFILENAMEW o{}; o.lStructSize = sizeof o; o.hwndOwner = hw;
        o.lpstrFile = file; o.nMaxFile = MAX_PATH;
        if (id == ID_ABOUT) { about(hw); return 0; }
        try {
            if (id == 1) {
                o.lpstrFilter = L"Wavefront OBJ\0*.obj\0All files\0*.*\0";
                o.Flags = OFN_FILEMUSTEXIST;
                if (GetOpenFileNameW(&o)) {
                    SetCursor(LoadCursor(nullptr, IDC_WAIT));
                    if (loadObj(file)) refresh(hw);
                    else MessageBoxW(hw, L"No faces could be read from that file.", L"Open failed", MB_ICONWARNING);
                }
            } else if (id == 5) {
                if (tris.empty()) { MessageBoxW(hw, L"Open an OBJ file first.", L"Nothing to save", 0); return 0; }
                wcscpy(file, L"heightmap.png");
                o.lpstrFilter = L"PNG image\0*.png\0"; o.lpstrDefExt = L"png";
                o.Flags = OFN_OVERWRITEPROMPT;
                if (GetSaveFileNameW(&o)) {
                    int bits = SendMessageW(cbBits, CB_GETCURSEL, 0, 0) == 0 ? 16 : 8;
                    SetCursor(LoadCursor(nullptr, IDC_WAIT));
                    bool ok = savePng(file, bits);
                    MessageBoxW(hw, ok ? L"Heightmap saved." : L"Could not save the file.", L"Save PNG", 0);
                }
            } else if (((id == 2 || id == 3) && code == CBN_SELCHANGE) || (id >= 6 && code == BN_CLICKED)) {
                refresh(hw);
            }
        } catch (const std::exception&) {
            MessageBoxW(hw, L"Out of memory. Try a smaller size or model.", L"Error", MB_ICONERROR);
        }
        return 0;
    }
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hw, &ps);
        if (!preview.empty()) {
            BITMAPINFO bi{};
            bi.bmiHeader = {sizeof(BITMAPINFOHEADER), PV, -PV, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
            StretchDIBits(dc, 10, TOP, PV, PV, 0, 0, PV, PV, preview.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
        }
        EndPaint(hw, &ps);
        return 0;
    }
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(hw, m, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int show) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc; wc.hInstance = hi; wc.lpszClassName = L"Elev8";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassW(&wc);
    DWORD st = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r{0, 0, PV + 20, TOP + PV + 10};
    AdjustWindowRect(&r, st, FALSE);
    HWND hw = CreateWindowW(wc.lpszClassName, L"Elev8 1.0", st, CW_USEDEFAULT, CW_USEDEFAULT,
                            r.right - r.left, r.bottom - r.top, nullptr, nullptr, hi, nullptr);
    ShowWindow(hw, show);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F1) {
            if (!(msg.lParam & (1 << 30))) about(hw);        // ignore key repeat
            continue;
        }
        if (!IsDialogMessageW(hw, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    return 0;
}
