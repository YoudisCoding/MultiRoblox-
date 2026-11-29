#include <windows.h>
#include <gdiplus.h>
#include <objidl.h>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#include <cstdlib>
#include <cwchar>
#include "resource.h"

using namespace Gdiplus;

namespace {
constexpr wchar_t kWindowClass[] = L"MultiYoudWindow";
constexpr wchar_t kWindowTitle[] = L"MultiRoblox | Youd";
constexpr int kClientWidth = 360;
constexpr int kClientHeight = 330;
constexpr UINT_PTR kAnimationTimer = 1;

struct AppState {
    ULONG_PTR gdiplusToken{};
    std::vector<std::unique_ptr<Bitmap>> frames;
    std::vector<UINT> frameDelaysMs;
    size_t currentFrame{};
    HANDLE singletonMutex{};
    HANDLE singletonEvent{};
};

AppState g_app;

void CloseHandleIfValid(HANDLE& handle) {
    if (handle) {
        CloseHandle(handle);
        handle = nullptr;
    }
}

std::wstring GetExecutableDirectory() {
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size()) return {};
    path.resize(length);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return {};
    path.resize(slash + 1);
    return path;
}

void LoadIconFrames() {
    const std::wstring iconPath = GetExecutableDirectory() + L"Youd.ico";
    Image icon(iconPath.c_str());
    if (icon.GetLastStatus() != Ok) return;

    GUID timeDimension = FrameDimensionTime;
    UINT frameCount = icon.GetFrameCount(&timeDimension);
    if (frameCount == 0) frameCount = 1;

    std::vector<UINT> delays(frameCount, 120);
    PropertyItem* delayItem = nullptr;
    const UINT propertySize = icon.GetPropertyItemSize(PropertyTagFrameDelay);
    if (propertySize > 0) {
        delayItem = static_cast<PropertyItem*>(malloc(propertySize));
        if (delayItem && icon.GetPropertyItem(PropertyTagFrameDelay, propertySize, delayItem) == Ok &&
            delayItem->value && delayItem->length >= sizeof(UINT)) {
            const UINT available = delayItem->length / sizeof(UINT);
            const auto* rawDelays = static_cast<const UINT*>(delayItem->value);
            for (UINT i = 0; i < frameCount; ++i) {
                const UINT gifHundredths = rawDelays[(i < available) ? i : available - 1];
                const UINT delayMs = gifHundredths * 10;
                delays[i] = delayMs < 80 ? 80 : (delayMs > 2000 ? 2000 : delayMs);
            }
        }
    }

    for (UINT i = 0; i < frameCount; ++i) {
        if (frameCount > 1 && icon.SelectActiveFrame(&timeDimension, i) != Ok) break;
        auto frame = std::make_unique<Bitmap>(icon.GetWidth(), icon.GetHeight(), PixelFormat32bppARGB);
        if (frame->GetLastStatus() != Ok) continue;
        Graphics graphics(frame.get());
        if (graphics.DrawImage(&icon, 0, 0, icon.GetWidth(), icon.GetHeight()) != Ok) continue;
        g_app.frames.push_back(std::move(frame));
        g_app.frameDelaysMs.push_back(delays[i]);
    }
    free(delayItem);
}

void DrawImageFit(Graphics& graphics, Image* image, int x, int y, int width, int height) {
    if (!image || image->GetWidth() == 0 || image->GetHeight() == 0) return;
    const REAL scaleX = static_cast<REAL>(width) / image->GetWidth();
    const REAL scaleY = static_cast<REAL>(height) / image->GetHeight();
    const REAL scale = scaleX < scaleY ? scaleX : scaleY;
    const int drawWidth = static_cast<int>(image->GetWidth() * scale);
    const int drawHeight = static_cast<int>(image->GetHeight() * scale);
    graphics.DrawImage(image, x + (width - drawWidth) / 2, y + (height - drawHeight) / 2,
                       drawWidth, drawHeight);
}

void DrawBackground(Graphics& graphics, int width, int height) {
    LinearGradientBrush gradient(Rect(0, 0, width, height), Color(255, 255, 145, 55),
                                 Color(255, 226, 65, 23), 35.0f);
    graphics.FillRectangle(&gradient, 0, 0, width, height);
    SolidBrush softGlow(Color(34, 255, 255, 255));
    graphics.FillEllipse(&softGlow, -95, -120, width, 230);
}

void PaintWindow(HWND window) {
    PAINTSTRUCT paint{};
    HDC target = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) {
        EndPaint(window, &paint);
        return;
    }

    HDC buffer = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, width, height);
    HGDIOBJ previous = bitmap ? SelectObject(buffer, bitmap) : nullptr;
    if (!buffer || !bitmap || !previous) {
        if (bitmap) DeleteObject(bitmap);
        if (buffer) DeleteDC(buffer);
        EndPaint(window, &paint);
        return;
    }

    Graphics graphics(buffer);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    DrawBackground(graphics, width, height);

    if (!g_app.frames.empty()) {
        DrawImageFit(graphics, g_app.frames[g_app.currentFrame].get(), width / 2 - 22, 10, 44, 44);
        // The central brand mark stays on its first frame.
        DrawImageFit(graphics, g_app.frames.front().get(), width / 2 - 48, 60, 96, 96);
    }

    SolidBrush white(Color(255, 255, 255, 255));
    FontFamily family(L"Segoe UI");
    Font title(&family, 17, FontStyleBold, UnitPixel);
    Font body(&family, 13, FontStyleRegular, UnitPixel);
    Font footer(&family, 12, FontStyleBold, UnitPixel);
    StringFormat centered;
    centered.SetAlignment(StringAlignmentCenter);
    centered.SetLineAlignment(StringAlignmentCenter);

    const RectF titleRect(12, 160, static_cast<REAL>(width - 24), 30);
    graphics.DrawString(L"MultiRoblox başarıyla çalıştı", -1, &title, titleRect, &centered, &white);
    const wchar_t* description = L"Başlatmadan önce Görev Yöneticisi'nden Roblox'un\n"
                                 L"çalışmadığını kontrol edin. Çalışıyorsa görevini\n"
                                 L"sonlandırın, ardından tarayıcıdan başlatın.\n"
                                 L"Bu pencereyi kapatmak tüm Roblox istemcilerini kapatır.";
    const RectF bodyRect(12, 194, static_cast<REAL>(width - 24), 88);
    graphics.DrawString(description, -1, &body, bodyRect, &centered, &white);
    const RectF footerRect(12, 278, static_cast<REAL>(width - 24), 26);
    graphics.DrawString(L"Youd (Darkbit) iyi oyunlar diler!", -1, &footer, footerRect, &centered, &white);

    BitBlt(target, 0, 0, width, height, buffer, 0, 0, SRCCOPY);
    SelectObject(buffer, previous);
    DeleteObject(bitmap);
    DeleteDC(buffer);
    EndPaint(window, &paint);
}

void AdvanceAnimation(HWND window) {
    if (g_app.frames.size() < 2) return;
    g_app.currentFrame = (g_app.currentFrame + 1) % g_app.frames.size();
    InvalidateRect(window, nullptr, FALSE);
    const UINT delay = g_app.frameDelaysMs[g_app.currentFrame];
    SetTimer(window, kAnimationTimer, delay, nullptr);
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_PAINT:
        PaintWindow(window);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_TIMER:
        if (wParam == kAnimationTimer) AdvanceAnimation(window);
        return 0;
    case WM_DESTROY:
        KillTimer(window, kAnimationTimer);
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

bool RegisterWindowClass(HINSTANCE instance) {
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP));
    windowClass.hIconSm = windowClass.hIcon;
    windowClass.hbrBackground = nullptr;
    windowClass.lpszClassName = kWindowClass;
    return RegisterClassExW(&windowClass) != 0;
}

HWND CreateMainWindow(HINSTANCE instance) {
    RECT bounds{0, 0, kClientWidth, kClientHeight};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    if (!AdjustWindowRectEx(&bounds, style, FALSE, WS_EX_APPWINDOW)) return nullptr;
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;
    return CreateWindowExW(WS_EX_APPWINDOW, kWindowClass, kWindowTitle, style,
                           CW_USEDEFAULT, CW_USEDEFAULT, width, height,
                           nullptr, nullptr, instance, nullptr);
}

void ReleaseAppResources() {
    g_app.frames.clear();
    g_app.frameDelaysMs.clear();
    CloseHandleIfValid(g_app.singletonMutex);
    CloseHandleIfValid(g_app.singletonEvent);
    if (g_app.gdiplusToken) {
        GdiplusShutdown(g_app.gdiplusToken);
        g_app.gdiplusToken = 0;
    }
}

int RunMessageLoop() {
    MSG message{};
    BOOL result = 0;
    while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return result == -1 ? 1 : static_cast<int>(message.wParam);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    GdiplusStartupInput startupInput{};
    if (GdiplusStartup(&g_app.gdiplusToken, &startupInput, nullptr) != Ok) return 1;

    // Use the kernel object types Roblox expects. Holding these does not guarantee
    // multi-client support; Roblox may reject or change this behavior between releases.
    g_app.singletonMutex = CreateMutexW(nullptr, TRUE, L"ROBLOX_singletonMutex");
    const DWORD mutexError = g_app.singletonMutex ? ERROR_SUCCESS : GetLastError();
    g_app.singletonEvent = CreateEventW(nullptr, FALSE, FALSE, L"ROBLOX_singletonEvent");
    const DWORD eventError = g_app.singletonEvent ? ERROR_SUCCESS : GetLastError();
    if (!g_app.singletonMutex || !g_app.singletonEvent) {
        const bool mutexFailed = g_app.singletonMutex == nullptr;
        const DWORD error = mutexFailed ? mutexError : eventError;
        wchar_t message[384]{};
        swprintf_s(message, L"%ls oluşturulamadı.\nWindows hata kodu: %lu",
                   mutexFailed ? L"ROBLOX_singletonMutex mutex'i" : L"ROBLOX_singletonEvent olayı", error);
        MessageBoxW(nullptr, message, kWindowTitle, MB_OK | MB_ICONERROR);
        ReleaseAppResources();
        return 2;
    }

    LoadIconFrames();
    if (!RegisterWindowClass(instance)) {
        MessageBoxW(nullptr, L"Uygulama penceresi kaydedilemedi.", kWindowTitle, MB_OK | MB_ICONERROR);
        ReleaseAppResources();
        return 3;
    }

    HWND window = CreateMainWindow(instance);
    if (!window) {
        MessageBoxW(nullptr, L"Uygulama penceresi oluşturulamadı.", kWindowTitle, MB_OK | MB_ICONERROR);
        ReleaseAppResources();
        return 4;
    }

    ShowWindow(window, showCommand);
    UpdateWindow(window);
    if (g_app.frames.size() > 1) SetTimer(window, kAnimationTimer, g_app.frameDelaysMs.front(), nullptr);

    const int exitCode = RunMessageLoop();
    ReleaseAppResources();
    return exitCode;
}
