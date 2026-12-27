#include "data_folder.h"
#include "logger.h"
#include "main_window.h"
#include "settings_win.h"
#include "version.h"

#include <d2d1.h>
#include <dwrite.h>
#include <objbase.h>
#include <windows.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\Pilot_SingleInstance_Mutex");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindWindowW(L"PilotMainWindowClass", nullptr)) {
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        CloseHandle(mutex);
        return 0;
    }

    const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    pilot::init_data_folder();
    pilot::logger_init();
    pilot::log_line(std::string("Pilot ") + pilot::kAppVersion + " started");

    const pilot::AppSettings settings = pilot::load_settings_from_disk();

    ID2D1Factory* d2d = nullptr;
    IDWriteFactory* dwrite = nullptr;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d)) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(&dwrite)))) {
        MessageBoxW(nullptr, L"Failed to initialize Direct2D / DirectWrite.", L"Pilot", MB_OK | MB_ICONERROR);
        if (dwrite) dwrite->Release();
        if (d2d) d2d->Release();
        pilot::logger_shutdown();
        if (SUCCEEDED(com_hr)) CoUninitialize();
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    {
        pilot::MainWindow main_wnd(d2d, dwrite, settings);
        if (!main_wnd.create()) {
            MessageBoxW(nullptr, L"Failed to create Pilot window.", L"Pilot", MB_OK | MB_ICONERROR);
        } else {
            MSG msg{};
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        pilot::save_settings_to_disk(main_wnd.settings());
    }

    dwrite->Release();
    d2d->Release();

    pilot::log_line("Pilot exiting cleanly");
    pilot::logger_shutdown();
    if (SUCCEEDED(com_hr)) CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return 0;
}
