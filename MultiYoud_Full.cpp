// MultiYoud_Full.cpp — Roblox çoklu örnek aracı (Sonsuz Örnek)
#define _WIN32_WINNT 0x0601

#include <windows.h>
#include <objidl.h>      // GDI+ için kritik
#include <gdiplus.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <string>
#include <vector>
#include <set>
#include <map>
#include <thread>
#include <atomic>
#include <chrono>
#include <random>
#include <cmath>
#include <algorithm>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

using namespace Gdiplus;

#define IDI_APP        1
#define WM_STATUS_UPDATE (WM_APP + 1)
#define WINDOW_W 820
#define WINDOW_H 620

// Global durum
std::atomic<bool> g_running(true);
std::atomic<bool> g_monitoring(true);
std::atomic<int>  g_robloxCount(0);
std::atomic<int>  g_closedHandles(0);

ULONG_PTR g_gdiplusToken = 0;
Gdiplus::Image* g_pYoudImage = nullptr; // IntelliSense'i susturmak için Gdiplus:: eklendi
HWND g_hwnd = nullptr;

struct MovingIcon {
    float x, y, vx, vy, size, alpha;
};
std::vector<MovingIcon> g_movingIcons;

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

// NT API typedef'leri
typedef NTSTATUS(WINAPI* NtQuerySystemInformation_t)(ULONG, PVOID, ULONG, PULONG);
typedef NTSTATUS(WINAPI* NtQueryObject_t)(HANDLE, ULONG, PVOID, ULONG, PULONG);

struct SYSTEM_HANDLE_ENTRY {
    ULONG       ProcessId;
    BYTE        ObjectTypeNumber;
    BYTE        Flags;
    USHORT      Handle;
    PVOID       Object;
    ACCESS_MASK GrantedAccess;
};

struct SYSTEM_HANDLE_INFORMATION {
    ULONG               HandleCount;
    SYSTEM_HANDLE_ENTRY Handles[1];
};

bool EnableDebugPrivilege() {
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) return false;
    LUID luid;
    if (!LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &luid)) { CloseHandle(hToken); return false; }
    TOKEN_PRIVILEGES tp{};
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    bool ok = AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(tp), nullptr, nullptr) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(hToken);
    return ok;
}

std::set<DWORD> FindAllRobloxPids() {
    std::set<DWORD> pids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return pids;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"RobloxPlayerBeta.exe") == 0)
                pids.insert(pe.th32ProcessID);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pids;
}

struct RawHandle {
    DWORD       pid;
    HANDLE      handleValue;
    std::wstring name;
};

std::vector<RawHandle> EnumAllHandles() {
    std::vector<RawHandle> result;
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return result;

    auto NtQuerySystemInformation = (NtQuerySystemInformation_t)GetProcAddress(ntdll, "NtQuerySystemInformation");
    auto NtQueryObject = (NtQueryObject_t)GetProcAddress(ntdll, "NtQueryObject");
    if (!NtQuerySystemInformation || !NtQueryObject) return result;

    ULONG bufSize = 2 * 1024 * 1024;
    std::vector<BYTE> buffer(bufSize);
    ULONG retLen = 0;

    NTSTATUS status = NtQuerySystemInformation(16, buffer.data(), bufSize, &retLen);
    while (status == 0xC0000004L && bufSize < 256 * 1024 * 1024) {
        bufSize *= 2;
        buffer.resize(bufSize);
        status = NtQuerySystemInformation(16, buffer.data(), bufSize, &retLen);
    }
    if (status != 0) return result;

    auto info = (SYSTEM_HANDLE_INFORMATION*)buffer.data();
    std::map<DWORD, HANDLE> procCache;

    for (ULONG i = 0; i < info->HandleCount; ++i) {
        auto& entry = info->Handles[i];
        HANDLE hProc = nullptr;
        auto it = procCache.find(entry.ProcessId);
        if (it == procCache.end()) {
            hProc = OpenProcess(PROCESS_DUP_HANDLE, FALSE, entry.ProcessId);
            procCache[entry.ProcessId] = hProc;
        } else {
            hProc = it->second;
        }
        if (!hProc) continue;

        HANDLE dup = nullptr;
        if (!DuplicateHandle(hProc, (HANDLE)(ULONG_PTR)entry.Handle, GetCurrentProcess(), &dup, 0, FALSE, DUPLICATE_SAME_ACCESS)) continue;

        wchar_t nameBuf[512] = { 0 };
        ULONG nameLen = 0;
        NtQueryObject(dup, 1, nameBuf, sizeof(nameBuf) - sizeof(wchar_t), &nameLen);

        RawHandle rh;
        rh.pid = entry.ProcessId;
        rh.handleValue = (HANDLE)(ULONG_PTR)entry.Handle;
        rh.name.assign(nameBuf);
        if (!rh.name.empty()) result.push_back(std::move(rh));
        CloseHandle(dup);
    }
    for (auto& p : procCache) if (p.second) CloseHandle(p.second);
    return result;
}

int CloseAllRobloxSingletons() {
    std::set<DWORD> robloxPids = FindAllRobloxPids();
    if (robloxPids.empty()) return 0;
    auto allHandles = EnumAllHandles();
    if (allHandles.empty()) return 0;

    int closed = 0;
    std::map<DWORD, HANDLE> procCache;
    for (auto& h : allHandles) {
        if (robloxPids.find(h.pid) == robloxPids.end()) continue;
        if (h.name.find(L"ROBLOX_singleton") == std::wstring::npos) continue;

        HANDLE hProc = nullptr;
        auto it = procCache.find(h.pid);
        if (it == procCache.end()) {
            hProc = OpenProcess(PROCESS_DUP_HANDLE, FALSE, h.pid);
            procCache[h.pid] = hProc;
        } else {
            hProc = it->second;
        }
        if (!hProc) continue;

        HANDLE dup = nullptr;
        if (DuplicateHandle(hProc, h.handleValue, GetCurrentProcess(), &dup, 0, FALSE, DUPLICATE_CLOSE_SOURCE)) {
            CloseHandle(dup);
            ++closed;
        }
    }
    for (auto& p : procCache) if (p.second) CloseHandle(p.second);
    return closed;
}

void MonitorThread() {
    while (g_running) {
        if (g_monitoring) {
            int closed = CloseAllRobloxSingletons();
            if (closed > 0) g_closedHandles.fetch_add(closed);
            auto pids = FindAllRobloxPids();
            g_robloxCount.store((int)pids.size());
            if (g_hwnd) PostMessageW(g_hwnd, WM_STATUS_UPDATE, 0, 0);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}

void InitMovingIcons(int w, int h) {
    std::mt19937 rng((unsigned)GetTickCount64());
    std::uniform_real_distribution<float> rx(0.0f, (float)w);
    std::uniform_real_distribution<float> ry(0.0f, (float)h);
    std::uniform_real_distribution<float> rv(-0.6f, 0.6f);
    std::uniform_real_distribution<float> rs(20.0f, 42.0f);
    std::uniform_real_distribution<float> ra(0.25f, 0.55f);

    g_movingIcons.clear();
    for (int i = 0; i < 14; ++i) {
        MovingIcon ic;
        ic.x = rx(rng); ic.y = ry(rng); ic.vx = rv(rng); ic.vy = rv(rng);
        ic.size = rs(rng); ic.alpha = ra(rng);
        if (std::abs(ic.vx) < 0.15f) ic.vx = 0.35f;
        if (std::abs(ic.vy) < 0.15f) ic.vy = 0.35f;
        g_movingIcons.push_back(ic);
    }
}

void StepMovingIcons(int w, int h) {
    for (auto& ic : g_movingIcons) {
        ic.x += ic.vx; ic.y += ic.vy;
        if (ic.x < 0)                { ic.x = 0; ic.vx = -ic.vx; }
        if (ic.x > w - ic.size)      { ic.x = (float)(w - ic.size); ic.vx = -ic.vx; }
        if (ic.y < 0)                { ic.y = 0; ic.vy = -ic.vy; }
        if (ic.y > h - ic.size)      { ic.y = (float)(h - ic.size); ic.vy = -ic.vy; }
    }
}

void OnPaint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
    HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, memBmp);

    Graphics g(memDC);
    g.SetSmoothingMode(SmoothingModeHighQuality);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);

    Color colors[] = {
        Color(255, 0x2D, 0x17, 0x00),
        Color(255, 0xB8, 0x5C, 0x00),
        Color(255, 0xFF, 0x9A, 0x00)
    };
    REAL positions[] = { 0.0f, 0.5f, 1.0f };
    LinearGradientBrush bg(Rect(0, 0, w, h), colors, positions, 3);
    g.FillRectangle(&bg, 0, 0, w, h);

    if (g_pYoudImage) {
        float big = (float)std::min(w, h) * 0.78f;
        float bx = (w - big) * 0.5f;
        float by = (h - big) * 0.5f;
        ColorMatrix cmBig = { 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0.22f, 0, 0, 0, 0, 0, 1 };
        ImageAttributes iaBig;
        iaBig.SetColorMatrix(&cmBig, ColorMatrixFlagsDefault, ColorMatrixFlagsDefault);
        g.DrawImage(g_pYoudImage, RectF(bx, by, big, big), 0, 0, (REAL)g_pYoudImage->GetWidth(), (REAL)g_pYoudImage->GetHeight(), UnitPixel, &iaBig);
    }

    if (g_pYoudImage) {
        for (auto& ic : g_movingIcons) {
            ColorMatrix cmS = { 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, ic.alpha, 0, 0, 0, 0, 0, 1 };
            ImageAttributes iaS;
            iaS.SetColorMatrix(&cmS, ColorMatrixFlagsDefault, ColorMatrixFlagsDefault);
            g.DrawImage(g_pYoudImage, RectF(ic.x, ic.y, ic.size, ic.size), 0, 0, (REAL)g_pYoudImage->GetWidth(), (REAL)g_pYoudImage->GetHeight(), UnitPixel, &iaS);
        }
    }

    SolidBrush white(Color(255, 255, 255, 255));
    SolidBrush softWhite(Color(220, 255, 255, 255));
    SolidBrush shadow(Color(140, 0, 0, 0));
    FontFamily ff(L"Segoe UI");

    {
        Font fTitle(&ff, 34, FontStyleBold, UnitPixel);
        StringFormat sf;
        sf.SetAlignment(StringAlignmentCenter);
        sf.SetLineAlignment(StringAlignmentCenter);
        RectF r(0, h * 0.18f, (REAL)w, 60.0f);
        g.DrawString(L"Multi Youd'a Hoş Geldiniz", -1, &fTitle, RectF(r.X + 2, r.Y + 2, r.Width, r.Height), &sf, &shadow);
        g.DrawString(L"Multi Youd'a Hoş Geldiniz", -1, &fTitle, r, &sf, &white);
    }

    {
        Font fBody(&ff, 15, FontStyleRegular, UnitPixel);
        StringFormat sf;
        sf.SetAlignment(StringAlignmentCenter);
        sf.SetLineAlignment(StringAlignmentNear);
        const wchar_t* lines[] = {
            L"Roblox'u masaüstünden değil, tarayıcınızdan başlatın.",
            L"2 aynı hesapla aynı oyuna giremezsiniz, 1 hesabınız atılır oyundan.",
            L"Roblox'un standart güvenliğidir."
        };
        float y = h * 0.36f;
        for (auto* line : lines) {
            RectF r(0, y, (REAL)w, 30.0f);
            g.DrawString(line, -1, &fBody, RectF(r.X + 1, r.Y + 1, r.Width, r.Height), &sf, &shadow);
            g.DrawString(line, -1, &fBody, r, &sf, &softWhite);
            y += 28.0f;
        }
    }

    {
        Font fFooter(&ff, 18, FontStyleItalic | FontStyleBold, UnitPixel);
        StringFormat sf;
        sf.SetAlignment(StringAlignmentCenter);
        sf.SetLineAlignment(StringAlignmentCenter);
        RectF r(0, h * 0.62f, (REAL)w, 40.0f);
        g.DrawString(L"Youd (Darkbyte) iyi oyunlar diler!", -1, &fFooter, RectF(r.X + 1, r.Y + 1, r.Width, r.Height), &sf, &shadow);
        g.DrawString(L"Youd (Darkbyte) iyi oyunlar diler!", -1, &fFooter, r, &sf, &white);
    }

    {
        Font fSmall(&ff, 12, FontStyleRegular, UnitPixel);
        StringFormat sf;
        sf.SetAlignment(StringAlignmentNear);
        sf.SetLineAlignment(StringAlignmentNear);
        wchar_t buf[256];
        if (g_monitoring)
            swprintf_s(buf, L"● İzleniyor  |  Aktif Roblox: %d  |  Kapatılan singleton: %d", g_robloxCount.load(), g_closedHandles.load());
        else
            swprintf_s(buf, L"● Durduruldu  |  Aktif Roblox: %d", g_robloxCount.load());
        SolidBrush stBrush(Color(230, 255, 255, 255));
        RectF r(14, (REAL)h - 28, (REAL)w - 28, 22);
        g.DrawString(buf, -1, &fSmall, r, &sf, &stBrush);
    }

    {
        Font fUser(&ff, 12, FontStyleBold, UnitPixel);
        StringFormat sf;
        sf.SetAlignment(StringAlignmentFar);
        sf.SetLineAlignment(StringAlignmentNear);
        SolidBrush userBrush(Color(220, 255, 240, 200));
        RectF r(0, (REAL)h - 28, (REAL)w - 16, 22);
        g.DrawString(L"Monster", -1, &fUser, r, &sf, &userBrush);
    }

    BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        SetTimer(hwnd, 1, 16, nullptr);
        RECT rc;
        GetClientRect(hwnd, &rc);
        InitMovingIcons(rc.right, rc.bottom);
        return 0;
    }
    case WM_TIMER:
        if (wp == 1) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            StepMovingIcons(rc.right, rc.bottom);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_STATUS_UPDATE:
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        OnPaint(hwnd);
        return 0;
    case WM_SIZE: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        if (g_movingIcons.empty()) InitMovingIcons(rc.right, rc.bottom);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) { PostMessageW(hwnd, WM_CLOSE, 0, 0); }
        if (wp == 'M') { g_monitoring = !g_monitoring; InvalidateRect(hwnd, nullptr, FALSE); }
        return 0;
    case WM_CLOSE:
        g_running = false;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int nCmdShow) {
    GdiplusStartupInput gsi;
    GdiplusStartup(&g_gdiplusToken, &gsi, nullptr);

    EnableDebugPrivilege();

    HICON hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED);
    if (!hIcon) hIcon = LoadIconW(nullptr, IDI_APPLICATION);

    HICON hBig = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 512, 512, 0);
    if (hBig) {
        g_pYoudImage = Gdiplus::Bitmap::FromHICON(hBig);
    } else if (hIcon) {
        g_pYoudImage = Gdiplus::Bitmap::FromHICON(hIcon);
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = hIcon;
    wc.hIconSm = hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"MultiYoudClass";
    RegisterClassExW(&wc);

    g_hwnd = CreateWindowExW(0, L"MultiYoudClass", L"MultiYoud — Monster", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, CW_USEDEFAULT, CW_USEDEFAULT, WINDOW_W, WINDOW_H, nullptr, nullptr, hInstance, nullptr);

    if (!g_hwnd) {
        if (g_pYoudImage) delete g_pYoudImage;
        GdiplusShutdown(g_gdiplusToken);
        return 1;
    }

    if (hIcon) {
        SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
        SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
    }

    ShowWindow(g_hwnd, nCmdShow);
    UpdateWindow(g_hwnd);

    std::thread monitor(MonitorThread);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_running = false;
    if (monitor.joinable()) monitor.join();

    if (g_pYoudImage) { delete g_pYoudImage; g_pYoudImage = nullptr; }
    if (hBig) DestroyIcon(hBig);
    if (hIcon) DestroyIcon(hIcon);

    GdiplusShutdown(g_gdiplusToken);
    return 0;
}