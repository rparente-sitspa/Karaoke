// Karaoke Mic per PC: finestra Win32 + DirectX 11 + Dear ImGui (design D3).

#include <windows.h>
// clang-format off
#include <d3d11.h>
#include <objbase.h>
#include <shlobj.h>
// clang-format on

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <chrono>
#include <filesystem>
#include <karaoke/protocol.hpp>
#include <memory>

#include "ui/app.hpp"
#include "util/log.hpp"

static_assert(karaoke::protocol::kAudioSize == 968, "pacchetto AUDIO di 968 byte (PROTOCOL.md)");

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swapChain = nullptr;
ID3D11RenderTargetView* g_target = nullptr;
UINT g_resizeWidth = 0;
UINT g_resizeHeight = 0;

void createTarget() {
    ID3D11Texture2D* back = nullptr;
    g_swapChain->GetBuffer(0, IID_PPV_ARGS(&back));
    g_device->CreateRenderTargetView(back, nullptr, &g_target);
    back->Release();
}

void releaseTarget() {
    if (g_target) {
        g_target->Release();
        g_target = nullptr;
    }
}

bool createDevice(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL level;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                               levels, 2, D3D11_SDK_VERSION, &sd, &g_swapChain,
                                               &g_device, &level, &g_context);
    if (hr == DXGI_ERROR_UNSUPPORTED)  // niente GPU: rasterizzatore software
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2,
                                           D3D11_SDK_VERSION, &sd, &g_swapChain, &g_device, &level,
                                           &g_context);
    if (FAILED(hr))
        return false;
    createTarget();
    return true;
}

void destroyDevice() {
    releaseTarget();
    if (g_swapChain)
        g_swapChain->Release();
    if (g_context)
        g_context->Release();
    if (g_device)
        g_device->Release();
}

LRESULT WINAPI wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam))
        return TRUE;
    switch (msg) {
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                g_resizeWidth = LOWORD(lParam);
                g_resizeHeight = HIWORD(lParam);
            }
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mm = reinterpret_cast<MINMAXINFO*>(lParam);
            const UINT dpi = GetDpiForWindow(hwnd);
            mm->ptMinTrackSize.x = MulDiv(640, dpi ? dpi : 96, 96);
            mm->ptMinTrackSize.y = MulDiv(420, dpi ? dpi : 96, 96);
            return 0;
        }
        case WM_SYSCOMMAND:
            if ((wParam & 0xfff0) == SC_KEYMENU)
                return 0;  // niente menu con Alt
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

std::filesystem::path logPath() {
    PWSTR local = nullptr;
    std::filesystem::path dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)))
        dir = local;
    CoTaskMemFree(local);
    dir /= L"KaraokeMic";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto path = dir / L"karaoke.log";
    // Un solo file precedente: oltre 2 MB il log riparte.
    if (std::filesystem::file_size(path, ec) > 2u * 1024 * 1024)
        std::filesystem::rename(path, dir / L"karaoke.old.log", ec);
    return path;
}

void loadFonts(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    // Segoe UI con lettere accentate e punteggiatura (… –); se manca, il font di ImGui.
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0};
    wchar_t windir[MAX_PATH] = {};
    GetWindowsDirectoryW(windir, MAX_PATH);
    const auto font = std::filesystem::path(windir) / L"Fonts" / L"segoeui.ttf";
    if (std::filesystem::exists(font) &&
        io.Fonts->AddFontFromFileTTF(font.string().c_str(), 18.0f * scale, nullptr, ranges))
        return;
    ImFontConfig cfg;
    cfg.SizePixels = 13.0f * scale;
    io.Fonts->AddFontDefault(&cfg);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    // Una sola istanza: una seconda finestra troverebbe comunque la porta occupata.
    HANDLE single = CreateMutexW(nullptr, TRUE, L"KaraokeMic.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND other = FindWindowW(L"KaraokeMicWindow", nullptr)) {
            ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
        }
        return 0;
    }

    karaoke::util::setLogFile(logPath().wstring());
    karaoke::util::log("Avvio di Karaoke Mic");
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ImGui_ImplWin32_EnableDpiAwareness();

    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"KaraokeMicWindow";
    RegisterClassExW(&wc);

    const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(
        MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"Karaoke Mic", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                              CW_USEDEFAULT, static_cast<int>(980 * scale),
                              static_cast<int>(640 * scale), nullptr, nullptr, instance, nullptr);
    if (!createDevice(hwnd)) {
        destroyDevice();
        MessageBoxW(nullptr, L"Impossibile inizializzare la grafica (DirectX 11).", L"Karaoke Mic",
                    MB_ICONERROR);
        return 1;
    }
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // le impostazioni dell'app sono in settings.json
    ImGui::StyleColorsDark();
    ImGui::GetStyle().ScaleAllSizes(scale);
    ImGui::GetStyle().FrameRounding = 4.0f * scale;
    loadFonts(scale);
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);

    {
        auto app = std::make_unique<karaoke::ui::App>();
        auto last = std::chrono::steady_clock::now();
        bool running = true;
        bool occluded = false;
        while (running) {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
                if (msg.message == WM_QUIT)
                    running = false;
            }
            if (!running)
                break;

            app->tick();

            // Finestra coperta o ridotta a icona: niente disegno, si continua a gestire tutto.
            if (occluded && g_swapChain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) {
                Sleep(50);
                continue;
            }
            occluded = false;
            if (g_resizeWidth != 0 && g_resizeHeight != 0) {
                releaseTarget();
                g_swapChain->ResizeBuffers(0, g_resizeWidth, g_resizeHeight, DXGI_FORMAT_UNKNOWN,
                                           0);
                g_resizeWidth = g_resizeHeight = 0;
                createTarget();
            }

            const auto now = std::chrono::steady_clock::now();
            const float dt = std::chrono::duration<float>(now - last).count();
            last = now;

            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();
            app->draw(dt);
            ImGui::Render();
            const float clear[4] = {0.10f, 0.10f, 0.11f, 1.0f};
            g_context->OMSetRenderTargets(1, &g_target, nullptr);
            g_context->ClearRenderTargetView(g_target, clear);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            occluded = g_swapChain->Present(1, 0) == DXGI_STATUS_OCCLUDED;  // vsync
        }
        // X della finestra: telefoni disconnessi, porta liberata, impostazioni salvate.
        app->shutdown();
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    destroyDevice();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    ReleaseMutex(single);
    CloseHandle(single);
    return 0;
}
