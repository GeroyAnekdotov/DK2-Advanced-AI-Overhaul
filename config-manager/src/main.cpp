// Created and maintained by GeroyAnekdotov.
// Copyright (c) 2026 GeroyAnekdotov.
// Advanced AI Overhaul - Dungeon Keeper II Configuration & Launcher (the AAO Configuration Manager): the window, the
// Direct3D 9 device and the frame loop.
//
// Command line (all optional):
//   --install <folder>     the game folder whose configuration is edited (default: the manager's folder or its parent,
//                          then the folder chosen last)
//   --resources <folder>   the folder whose Data\EngineTextures.WAD gives the pictures (default: the game folder)
//   --local-art <folder>   (repeatable) a folder searched first for the local original pictures: the DK2 World
//                          Editor's icons and the neutral creatures' level marker (local_art.h)
//   --profile <name>       the keeper profile to open (default: the first one the game offers)
//   --page <name>          the page to open: launch, general, economy, rooms, expansion, creatures, training,
//                          military, defence, magic, prisoners, advanced
//   --search <text>        open with this search
//   --width <px> --height <px> --scale <factor>   the window's client size and DPI scale
//   --screenshot <file.png> draw a few frames in a hidden window, save the picture and exit (for documentation and
//                          automated checks; nothing is written to the configuration)
//   --self-check           load and check the configuration without a window; exit code 0 valid, 1 invalid, 2 none,
//                          3 a --set option names no entry
//   --set <section.key=value>  (test option, repeatable) change an entry as the controls do; the value is TOML text
//   --save                 (test option, with --self-check) save through the normal path: problems, the game's
//                          checker, the backup, the atomic replace; exit code 0 saved, 1 refused
//   --settings <file>      AAO_ConfigManager.ini elsewhere than beside the manager (the remembered game folder,
//                          Developer options, the launch options)
//   --launch-plan <file>   (test option) write what Launch game would start with the remembered options
//                          and start nothing; exit code 0 nothing missing, 2 a file missing or no game found
//   --ui-test <report>     (test option) drive the controls in a hidden window as a user does, check the results,
//                          write the report; exit code 0 every check passed, 1 not. It saves the configuration and
//                          asks the launcher what a start would do; it never starts the game. For a sandbox copy only.

#include "install.h"
#include "lang.h"
#include "launcher.h"
#include "resources.h"
#include "textures.h"
#include "theme.h"
#include "ui.h"
#include "widgets.h"

#include "imgui.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"
#include "lodepng.h"

#include <windows.h>
#include <d3d9.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shellapi.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
    // A UTF-8 text of the language file as the UTF-16 text Windows wants.
    std::wstring wide(const char *text) {
        const int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
        std::wstring out(length > 0 ? size_t(length - 1) : 0, L'\0');
        if (length > 1) MultiByteToWideChar(CP_UTF8, 0, text, -1, out.data(), length);
        return out;
    }

    IDirect3D9 *direct3d = nullptr;
    IDirect3DDevice9 *device = nullptr;
    D3DPRESENT_PARAMETERS presentation{};
    bool deviceLost = false;
    UINT resizeWidth = 0, resizeHeight = 0;
    float pendingScale = 0;
    aaocm::App *app = nullptr;
    bool offscreen = false; // --screenshot, --ui-test: a hidden window of any size

    bool createDevice(HWND window) {
        direct3d = Direct3DCreate9(D3D_SDK_VERSION);
        if (!direct3d) return false;
        presentation = {};
        presentation.Windowed = TRUE;
        presentation.SwapEffect = D3DSWAPEFFECT_DISCARD;
        presentation.BackBufferFormat = D3DFMT_UNKNOWN;
        presentation.EnableAutoDepthStencil = TRUE;
        presentation.AutoDepthStencilFormat = D3DFMT_D16;
        presentation.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
        for (DWORD processing : {DWORD(D3DCREATE_HARDWARE_VERTEXPROCESSING), DWORD(D3DCREATE_SOFTWARE_VERTEXPROCESSING)})
            if (SUCCEEDED(direct3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, processing, &presentation,
                                                 &device)))
                return true;
        return false;
    }

    void releaseDevice() {
        if (device) device->Release();
        if (direct3d) direct3d->Release();
        device = nullptr;
        direct3d = nullptr;
    }

    void resetDevice() {
        ImGui_ImplDX9_InvalidateDeviceObjects();
        if (device->Reset(&presentation) == D3DERR_INVALIDCALL) IM_ASSERT(0);
        ImGui_ImplDX9_CreateDeviceObjects();
    }

    // The back buffer as a PNG file (screenshot mode).
    bool saveBackBuffer(const std::filesystem::path &path) {
        IDirect3DSurface9 *back = nullptr, *copy = nullptr;
        if (FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) return false;
        D3DSURFACE_DESC desc{};
        back->GetDesc(&desc);
        bool ok = false;
        if (SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy,
                                                          nullptr)) &&
            SUCCEEDED(device->GetRenderTargetData(back, copy))) {
            D3DLOCKED_RECT locked{};
            if (SUCCEEDED(copy->LockRect(&locked, nullptr, D3DLOCK_READONLY))) {
                std::vector<unsigned char> rgba(size_t(desc.Width) * desc.Height * 4);
                for (UINT y = 0; y < desc.Height; ++y) {
                    const auto *row = static_cast<const unsigned char *>(locked.pBits) + size_t(y) * locked.Pitch;
                    for (UINT x = 0; x < desc.Width; ++x) {
                        unsigned char *out = &rgba[(size_t(y) * desc.Width + x) * 4];
                        out[0] = row[x * 4 + 2];
                        out[1] = row[x * 4 + 1];
                        out[2] = row[x * 4 + 0];
                        out[3] = 255;
                    }
                }
                copy->UnlockRect();
                ok = lodepng::encode(path.string(), rgba, desc.Width, desc.Height) == 0;
            }
        }
        if (copy) copy->Release();
        back->Release();
        return ok;
    }

    LRESULT WINAPI windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam)) return true;
        switch (message) {
        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED) return 0;
            resizeWidth = LOWORD(lParam);
            resizeHeight = HIWORD(lParam);
            return 0;
        case WM_SYSCOMMAND:
            if ((wParam & 0xfff0) == SC_KEYMENU) return 0; // no Alt menu
            break;
        case WM_CLOSE:
            if (app) app->requestClose();
            return 0;
        case WM_DPICHANGED: {
            pendingScale = float(HIWORD(wParam)) / 96.0f;
            const RECT *suggested = reinterpret_cast<const RECT *>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
            const float scale = aaocm::ui::scale();
            limits->ptMinTrackSize.x = LONG(980 * scale);
            limits->ptMinTrackSize.y = LONG(620 * scale);
            if (offscreen) limits->ptMaxTrackSize = POINT{16384, 16384};
            return 0;
        }
        case WM_DESTROY: PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const aaocm::CommandLine command = aaocm::parseCommandLine(argc, argv);
    LocalFree(argv);
    // The texts, before anything shows one: the language file named in the launcher's settings (language=), else
    // en.json, of the resource folder; the built-in English for anything they lack (lang.h).
    {
        const auto settings = aaocm::readSettings();
        const auto chosen = settings.find("language");
        aaocm::lang::load(aaocm::languageFolder(), chosen == settings.end() ? std::string() : chosen->second);
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    aaocm::App manager(command);
    if (!command.launchPlan.empty()) {
        const int result = manager.writeLaunchPlan();
        CoUninitialize();
        return result;
    }
    if (command.selfCheck) {
        const int result = manager.selfCheck();
        CoUninitialize();
        return result;
    }
    const bool screenshot = !command.screenshot.empty();
    const bool uiTest = !command.uiTest.empty();
    offscreen = screenshot || uiTest;

    ImGui_ImplWin32_EnableDpiAwareness();
    float scale = command.scale > 0 ? command.scale
                                    : ImGui_ImplWin32_GetDpiScaleForMonitor(
                                          MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));
    aaocm::ui::setScale(scale);

    WNDCLASSEXW windowClass{sizeof(windowClass), CS_CLASSDC, windowProc, 0, 0, instance, nullptr, LoadCursor(nullptr, IDC_ARROW),
                            nullptr, nullptr, L"AAOConfigManager", nullptr};
    // The application icon (app.rc, icon 1): the program's, the window's and the taskbar's.
    windowClass.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                      GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
    windowClass.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    RegisterClassExW(&windowClass);
    RECT area{0, 0, LONG(command.width > 0 ? command.width : 1400 * scale),
              LONG(command.height > 0 ? command.height : 920 * scale)};
    if (!offscreen) {
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        area.right = std::min<LONG>(area.right, LONG((work.right - work.left) * 0.94));
        area.bottom = std::min<LONG>(area.bottom, LONG((work.bottom - work.top) * 0.92));
    }
    AdjustWindowRect(&area, WS_OVERLAPPEDWINDOW, FALSE);
    const std::wstring title = wide(aaocm::lang::text("ui.window.title"));
    HWND window = CreateWindowW(windowClass.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, area.right - area.left, area.bottom - area.top, nullptr,
                                nullptr, instance, nullptr);
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));

    if (!createDevice(window)) {
        releaseDevice();
        MessageBoxW(window, wide(aaocm::lang::text("ui.window.no_direct3d")).c_str(),
                    wide(aaocm::lang::text("ui.window.caption")).c_str(), MB_ICONERROR);
        DestroyWindow(window);
        return 1;
    }
    if (!offscreen) {
        ShowWindow(window, SW_SHOWDEFAULT);
        UpdateWindow(window);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr; // nothing is written beside the manager
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    aaocm::theme::loadFonts();
    aaocm::theme::apply(scale);
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX9_Init(device);
    manager.attach(window, device);
    app = &manager;

    int frames = 0, exitCode = 0;
    bool done = false;
    while (!done) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (message.message == WM_QUIT) done = true;
        }
        if (done) break;
        if (manager.quit()) {
            DestroyWindow(window);
            continue;
        }
        if (deviceLost) {
            const HRESULT state = device->TestCooperativeLevel();
            if (state == D3DERR_DEVICELOST) {
                Sleep(20);
                continue;
            }
            if (state == D3DERR_DEVICENOTRESET) resetDevice();
            deviceLost = false;
        }
        if (resizeWidth && resizeHeight) {
            presentation.BackBufferWidth = resizeWidth;
            presentation.BackBufferHeight = resizeHeight;
            resizeWidth = resizeHeight = 0;
            resetDevice();
        }
        if (pendingScale > 0 && command.scale <= 0) {
            scale = pendingScale;
            pendingScale = 0;
            aaocm::ui::setScale(scale);
            aaocm::theme::apply(scale);
        }
        // A window in the background redraws less often.
        if (!offscreen && GetForegroundWindow() != window)
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);

        if (uiTest) manager.beforeFrame();
        ImGui_ImplDX9_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        manager.frame();
        ImGui::EndFrame();
        device->SetRenderState(D3DRS_ZENABLE, FALSE);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        const ImVec4 background = aaocm::theme::rgb(aaocm::theme::background);
        device->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,
                      D3DCOLOR_RGBA(int(background.x * 255), int(background.y * 255), int(background.z * 255), 255), 1.0f, 0);
        if (device->BeginScene() >= 0) {
            ImGui::Render();
            ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
            device->EndScene();
        }
        if (screenshot && ++frames >= 6) {
            exitCode = saveBackBuffer(command.screenshot) ? 0 : 1;
            break;
        }
        if (uiTest && (manager.testFinished() || ++frames > 20000)) {
            exitCode = manager.writeTestReport();
            break;
        }
        if (device->Present(nullptr, nullptr, nullptr, nullptr) == D3DERR_DEVICELOST) deviceLost = true;
    }

    app = nullptr;
    aaocm::textures().release();
    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    releaseDevice();
    if (IsWindow(window)) DestroyWindow(window);
    UnregisterClassW(windowClass.lpszClassName, instance);
    CoUninitialize();
    return exitCode;
}
