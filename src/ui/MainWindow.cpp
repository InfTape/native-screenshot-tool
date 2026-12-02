#include "ui/MainWindow.h"

#include <Windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "common/Win32Error.h"
#include "capture/FileClipboardWriter.h"
#include "hotkey/HotkeyDefinition.h"
#include "ui/UiTypography.h"
#include "ui/AppIcon.h"

namespace {

constexpr int kFullCaptureButtonId = 1001;
constexpr int kRegionCaptureButtonId = 1002;
constexpr int kWindowCaptureButtonId = 1003;
constexpr int kSaveDirectoryButtonId = 1004;
constexpr int kSaveFormatComboId = 1005;
constexpr int kSaveButtonId = 1006;
constexpr int kClearButtonId = 1007;
constexpr int kLaunchAtStartupCheckboxId = 1008;
constexpr int kFullHotkeyButtonId = 1011;
constexpr int kRegionHotkeyButtonId = 1012;
constexpr int kWindowHotkeyButtonId = 1013;
constexpr int kRecordingHotkeyButtonId = 1014;
constexpr int kRegionRecordingHotkeyButtonId = 1015;
constexpr int kWindowRecordingHotkeyButtonId = 1016;
constexpr int kFullRecordButtonId = 1020;
constexpr int kRegionRecordButtonId = 1021;
constexpr int kStopRecordButtonId = 1022;
constexpr int kWindowRecordButtonId = 1023;
constexpr int kRecordingFormatComboId = 1024;
constexpr int kFullHotkeyId = 2001;
constexpr int kRegionHotkeyId = 2002;
constexpr int kWindowHotkeyId = 2003;
constexpr int kRecordingHotkeyId = 2004;
constexpr int kRegionRecordingHotkeyId = 2005;
constexpr int kWindowRecordingHotkeyId = 2006;
constexpr UINT_PTR kRecordingTimerId = 4001;
constexpr UINT kTrayIconMessage = WM_APP + 1;
constexpr UINT kRecordingStopMessage = WM_APP + 2;

constexpr int kMinWindowWidth = 777;
constexpr int kMinWindowHeight = 480;
constexpr int kMargin = 16;
constexpr int kButtonWidth = 110;
constexpr int kButtonHeight = 32;
constexpr int kComboBoxHeight = 220;
constexpr int kGap = 10;
constexpr int kStatusHeight = 24;
constexpr int kFormatComboWidth = 80;
constexpr int kStartupOptionFallbackWidth = 320;
constexpr wchar_t kStartupRegistryPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kStartupValueName[] = L"NativeScreenshot";
constexpr wchar_t kStartupLaunchArgument[] = L"--startup";

UINT WindowDpi(HWND window) {
    return ui::UiDpi(window);
}

struct ScopedBooleanReset {
    explicit ScopedBooleanReset(bool& value) : value_(value) {
        value_ = true;
    }

    ~ScopedBooleanReset() {
        value_ = false;
    }

    bool& value_;
};

struct ScopedComInitialization {
    ScopedComInitialization() : result_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}

    ~ScopedComInitialization() {
        if (result_ == S_OK || result_ == S_FALSE) {
            CoUninitialize();
        }
    }

    bool IsAvailable() const {
        return result_ == S_OK || result_ == S_FALSE || result_ == RPC_E_CHANGED_MODE;
    }

private:
    HRESULT result_ = E_FAIL;
};

constexpr std::array<ui::HotkeySlot, 6> kConfigurableHotkeySlots = {
    ui::HotkeySlot::FullCapture,
    ui::HotkeySlot::RegionCapture,
    ui::HotkeySlot::WindowCapture,
    ui::HotkeySlot::ScreenRecording,
    ui::HotkeySlot::RegionRecording,
    ui::HotkeySlot::WindowRecording,
};

constexpr std::size_t HotkeySlotIndex(ui::HotkeySlot slot) {
    switch (slot) {
    case ui::HotkeySlot::FullCapture:
        return 0;
    case ui::HotkeySlot::RegionCapture:
        return 1;
    case ui::HotkeySlot::WindowCapture:
        return 2;
    case ui::HotkeySlot::ScreenRecording:
        return 3;
    case ui::HotkeySlot::RegionRecording:
        return 4;
    case ui::HotkeySlot::WindowRecording:
        return 5;
    case ui::HotkeySlot::None:
    default:
        return 0;
    }
}

int GetHotkeyCommandId(ui::HotkeySlot slot) {
    switch (slot) {
    case ui::HotkeySlot::FullCapture:
        return kFullHotkeyButtonId;
    case ui::HotkeySlot::RegionCapture:
        return kRegionHotkeyButtonId;
    case ui::HotkeySlot::WindowCapture:
        return kWindowHotkeyButtonId;
    case ui::HotkeySlot::ScreenRecording:
        return kRecordingHotkeyButtonId;
    case ui::HotkeySlot::RegionRecording:
        return kRegionRecordingHotkeyButtonId;
    case ui::HotkeySlot::WindowRecording:
        return kWindowRecordingHotkeyButtonId;
    case ui::HotkeySlot::None:
    default:
        return 0;
    }
}

int GetHotkeyIdentifier(ui::HotkeySlot slot) {
    switch (slot) {
    case ui::HotkeySlot::FullCapture:
        return kFullHotkeyId;
    case ui::HotkeySlot::RegionCapture:
        return kRegionHotkeyId;
    case ui::HotkeySlot::WindowCapture:
        return kWindowHotkeyId;
    case ui::HotkeySlot::ScreenRecording:
        return kRecordingHotkeyId;
    case ui::HotkeySlot::RegionRecording:
        return kRegionRecordingHotkeyId;
    case ui::HotkeySlot::WindowRecording:
        return kWindowRecordingHotkeyId;
    case ui::HotkeySlot::None:
    default:
        return 0;
    }
}

const wchar_t* GetHotkeyButtonText(ui::HotkeySlot slot) {
    switch (slot) {
    case ui::HotkeySlot::FullCapture:
        return L"设置全屏快捷键";
    case ui::HotkeySlot::RegionCapture:
        return L"设置选区快捷键";
    case ui::HotkeySlot::WindowCapture:
        return L"设置窗口快捷键";
    case ui::HotkeySlot::ScreenRecording:
        return L"设置全屏录制键";
    case ui::HotkeySlot::RegionRecording:
        return L"设置选区录制键";
    case ui::HotkeySlot::WindowRecording:
        return L"设置窗口录制键";
    case ui::HotkeySlot::None:
    default:
        return L"设置快捷键";
    }
}

const wchar_t* GetHotkeyLabelTitle(ui::HotkeySlot slot) {
    switch (slot) {
    case ui::HotkeySlot::FullCapture:
        return L"全屏截图快捷键：";
    case ui::HotkeySlot::RegionCapture:
        return L"选区截图快捷键：";
    case ui::HotkeySlot::WindowCapture:
        return L"窗口截图快捷键：";
    case ui::HotkeySlot::ScreenRecording:
        return L"全屏录制快捷键：";
    case ui::HotkeySlot::RegionRecording:
        return L"选区录制快捷键：";
    case ui::HotkeySlot::WindowRecording:
        return L"窗口录制快捷键：";
    case ui::HotkeySlot::None:
    default:
        return L"快捷键：";
    }
}

const wchar_t* GetCaptureModeName(ui::HotkeySlot slot) {
    switch (slot) {
    case ui::HotkeySlot::FullCapture:
        return L"全屏截图";
    case ui::HotkeySlot::RegionCapture:
        return L"选区截图";
    case ui::HotkeySlot::WindowCapture:
        return L"窗口截图";
    case ui::HotkeySlot::ScreenRecording:
        return L"全屏录制";
    case ui::HotkeySlot::RegionRecording:
        return L"选区录制";
    case ui::HotkeySlot::WindowRecording:
        return L"窗口录制";
    case ui::HotkeySlot::None:
    default:
        return L"截图";
    }
}

hotkey::HotkeyDefinition& AccessHotkeyDefinition(settings::AppSettings& settings,
                                                 ui::HotkeySlot slot) {
    switch (slot) {
    case ui::HotkeySlot::FullCapture:
        return settings.full_capture_hotkey;
    case ui::HotkeySlot::RegionCapture:
        return settings.region_capture_hotkey;
    case ui::HotkeySlot::WindowCapture:
        return settings.window_capture_hotkey;
    case ui::HotkeySlot::ScreenRecording:
        return settings.screen_recording_hotkey;
    case ui::HotkeySlot::RegionRecording:
        return settings.region_recording_hotkey;
    case ui::HotkeySlot::WindowRecording:
        return settings.window_recording_hotkey;
    case ui::HotkeySlot::None:
    default:
        return settings.region_capture_hotkey;
    }
}

const hotkey::HotkeyDefinition& AccessHotkeyDefinition(const settings::AppSettings& settings,
                                                       ui::HotkeySlot slot) {
    switch (slot) {
    case ui::HotkeySlot::FullCapture:
        return settings.full_capture_hotkey;
    case ui::HotkeySlot::RegionCapture:
        return settings.region_capture_hotkey;
    case ui::HotkeySlot::WindowCapture:
        return settings.window_capture_hotkey;
    case ui::HotkeySlot::ScreenRecording:
        return settings.screen_recording_hotkey;
    case ui::HotkeySlot::RegionRecording:
        return settings.region_recording_hotkey;
    case ui::HotkeySlot::WindowRecording:
        return settings.window_recording_hotkey;
    case ui::HotkeySlot::None:
    default:
        return settings.region_capture_hotkey;
    }
}

bool SameHotkey(const hotkey::HotkeyDefinition& left, const hotkey::HotkeyDefinition& right) {
    return left.modifiers == right.modifiers && left.virtual_key == right.virtual_key;
}

const wchar_t* FormatDisplayName(capture::ImageFileFormat format) {
    switch (format) {
    case capture::ImageFileFormat::Bmp:
        return L"BMP";
    case capture::ImageFileFormat::Png:
    default:
        return L"PNG";
    }
}

int SaveFormatComboIndex(capture::ImageFileFormat format) {
    return format == capture::ImageFileFormat::Bmp ? 1 : 0;
}

capture::ImageFileFormat SaveFormatFromComboIndex(int combo_index) {
    return combo_index == 1 ? capture::ImageFileFormat::Bmp : capture::ImageFileFormat::Png;
}

struct ScopedRegistryKey {
    ~ScopedRegistryKey() {
        if (key != nullptr) {
            RegCloseKey(key);
        }
    }

    HKEY key = nullptr;
};

common::Result<std::wstring> ResolveExecutablePath() {
    std::vector<wchar_t> buffer(MAX_PATH);
    for (;;) {
        const DWORD copied =
            GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (copied == 0) {
            return common::Result<std::wstring>::Failure(
                L"获取程序路径失败。\n\n" + common::GetLastErrorMessage(GetLastError()));
        }

        if (copied < buffer.size() - 1) {
            return common::Result<std::wstring>::Success(std::wstring(buffer.data(), copied));
        }

        buffer.resize(buffer.size() * 2);
    }
}

std::wstring BuildStartupCommandLine(const std::wstring& executable_path) {
    return L"\"" + executable_path + L"\" " + kStartupLaunchArgument;
}

}  // namespace

namespace ui {

MainWindow::MainWindow(HINSTANCE instance)
    : instance_(instance),
      region_selection_overlay_(instance),
      window_selection_overlay_(instance),
      tray_icon_controller_(instance), recording_overlay_(instance) {}

bool MainWindow::Create() {
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = &MainWindow::WindowProc;
    window_class.hInstance = instance_;
    window_class.hIcon = LoadAppIcon(GetSystemMetricsForDpi(SM_CXICON,GetDpiForSystem()));
    window_class.hIconSm = LoadAppIcon(GetSystemMetricsForDpi(SM_CXSMICON,GetDpiForSystem()));
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    window_class.lpszClassName = kClassName;

    if (RegisterClassExW(&window_class) == 0) {
        const DWORD register_error = GetLastError();
        if (register_error != ERROR_CLASS_ALREADY_EXISTS) {
            SetLastError(register_error);
            return false;
        }
    }

    window_ = CreateWindowExW(0,
                              kClassName,
                              L"原生 Win32 截图工具",
                              WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                              CW_USEDEFAULT,
                              CW_USEDEFAULT,
                              kMinWindowWidth,
                              kMinWindowHeight,
                              nullptr,
                              nullptr,
                              instance_,
                              this);

    if (window_ == nullptr) return false;

    // Match WM_GETMINMAXINFO's outer-window dimensions, including the frame.
    // Adding non-client margins here would make startup larger than the minimum.
    SetWindowPos(window_, nullptr, 0, 0, MulDiv(kMinWindowWidth, dpi_, 96),
                 MulDiv(kMinWindowHeight, dpi_, 96),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    return true;
}

void MainWindow::Show(int nCmdShow, bool start_hidden_to_tray) {
    if (start_hidden_to_tray && tray_icon_controller_.IsInstalled()) {
        HideToTray(false);
        return;
    }

    ShowWindow(window_, nCmdShow);
    UpdateWindow(window_);
}

LRESULT CALLBACK MainWindow::WindowProc(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param) {
    MainWindow* self = nullptr;
    if (message == WM_NCCREATE) {
        auto* create_struct = reinterpret_cast<CREATESTRUCTW*>(l_param);
        self = static_cast<MainWindow*>(create_struct->lpCreateParams);
        self->window_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->HandleMessage(message, w_param, l_param);
    }

    return DefWindowProcW(hwnd, message, w_param, l_param);
}

bool MainWindow::CreateChildControls() {
    const auto create_recording_control = [this](const wchar_t* type, const wchar_t* text, int id) {
        return CreateWindowExW(0, type, text,
            WS_CHILD | WS_VISIBLE | (id ? WS_TABSTOP | BS_PUSHBUTTON : SS_LEFTNOWORDWRAP | SS_CENTERIMAGE),
            0, 0, 0, 0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance_, nullptr);
    };
    full_record_button_ = create_recording_control(L"BUTTON", L"全屏录制", kFullRecordButtonId);
    region_record_button_ = create_recording_control(L"BUTTON", L"选区录制", kRegionRecordButtonId);
    window_record_button_ = create_recording_control(L"BUTTON", L"窗口录制", kWindowRecordButtonId);
    stop_record_button_ = create_recording_control(L"BUTTON", L"停止录制", kStopRecordButtonId);
    recording_label_ = create_recording_control(L"STATIC", L"MP4 · 原始分辨率 · 高画质 · 30 FPS · 无音频", 0);
    recording_format_combo_ = CreateWindowExW(0, L"COMBOBOX", L"录屏保存格式",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST |
            CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL,
        0, 0, 0, 0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kRecordingFormatComboId)),
        instance_, nullptr);
    full_capture_button_ = CreateWindowExW(0,
                                           L"BUTTON",
                                           L"全屏截图",
                                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                           0,
                                           0,
                                           0,
                                           0,
                                           window_,
                                           reinterpret_cast<HMENU>(
                                               static_cast<INT_PTR>(kFullCaptureButtonId)),
                                           instance_,
                                           nullptr);

    region_capture_button_ = CreateWindowExW(0,
                                             L"BUTTON",
                                             L"选区截图",
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                             0,
                                             0,
                                             0,
                                             0,
                                             window_,
                                             reinterpret_cast<HMENU>(
                                                 static_cast<INT_PTR>(kRegionCaptureButtonId)),
                                             instance_,
                                             nullptr);

    window_capture_button_ = CreateWindowExW(0,
                                             L"BUTTON",
                                             L"窗口截图",
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                             0,
                                             0,
                                             0,
                                             0,
                                             window_,
                                             reinterpret_cast<HMENU>(
                                                 static_cast<INT_PTR>(kWindowCaptureButtonId)),
                                              instance_,
                                              nullptr);

    save_directory_button_ = CreateWindowExW(0,
                                             L"BUTTON",
                                             L"设置保存目录",
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                             0,
                                             0,
                                             0,
                                             0,
                                             window_,
                                             reinterpret_cast<HMENU>(
                                                 static_cast<INT_PTR>(kSaveDirectoryButtonId)),
                                             instance_,
                                             nullptr);

    save_directory_label_ = CreateWindowExW(0,
                                            L"STATIC",
                                            L"保存目录：",
                                            WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP | SS_CENTERIMAGE,
                                            0,
                                            0,
                                            0,
                                            0,
                                            window_,
                                            nullptr,
                                            instance_,
                                            nullptr);

    save_format_combo_ = CreateWindowExW(0,
                                         L"COMBOBOX",
                                         L"",
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST |
                                             CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL,
                                         0,
                                         0,
                                         0,
                                         0,
                                         window_,
                                         reinterpret_cast<HMENU>(
                                             static_cast<INT_PTR>(kSaveFormatComboId)),
                                         instance_,
                                         nullptr);

    launch_at_startup_checkbox_ = CreateWindowExW(
        0,
        L"BUTTON",
        L"开机启动（系统启动后默认收至托盘）",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        0,
        0,
        0,
        0,
        window_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLaunchAtStartupCheckboxId)),
        instance_,
        nullptr);

    save_button_ = CreateWindowExW(0,
                                   L"BUTTON",
                                   L"立即保存",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                    0,
                                    0,
                                   0,
                                   0,
                                   window_,
                                   reinterpret_cast<HMENU>(
                                       static_cast<INT_PTR>(kSaveButtonId)),
                                   instance_,
                                   nullptr);

    clear_button_ = CreateWindowExW(0,
                                    L"BUTTON",
                                    L"清空",
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                    0,
                                    0,
                                    0,
                                    0,
                                    window_,
                                    reinterpret_cast<HMENU>(
                                        static_cast<INT_PTR>(kClearButtonId)),
                                    instance_,
                                    nullptr);

    for (const HotkeySlot slot : kConfigurableHotkeySlots) {
        const std::size_t index = HotkeySlotIndex(slot);
        hotkey_buttons_[index] = CreateWindowExW(
            0,
            L"BUTTON",
            GetHotkeyButtonText(slot),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            0,
            0,
            0,
            0,
            window_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(GetHotkeyCommandId(slot))),
            instance_,
            nullptr);

        hotkey_labels_[index] = CreateWindowExW(0,
                                                L"STATIC",
                                                L"",
                                                WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP | SS_CENTERIMAGE,
                                                0,
                                                0,
                                                0,
                                                0,
                                                window_,
                                                nullptr,
                                                instance_,
                                                nullptr);
    }

    status_label_ = CreateWindowExW(0,
                                    L"STATIC",
                                    L"支持截图与全屏/选区/窗口录制，可设置六组全局快捷键。",
                                    WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                                    0,
                                    0,
                                    0,
                                    0,
                                    window_,
                                    nullptr,
                                    instance_,
                                    nullptr);

    if (!full_record_button_ || !region_record_button_ || !window_record_button_ || !stop_record_button_ || !recording_label_ || !recording_format_combo_ ||
        full_capture_button_ == nullptr || region_capture_button_ == nullptr ||
        window_capture_button_ == nullptr || save_directory_button_ == nullptr ||
        save_directory_label_ == nullptr || save_format_combo_ == nullptr ||
        launch_at_startup_checkbox_ == nullptr ||
        save_button_ == nullptr || clear_button_ == nullptr || status_label_ == nullptr) {
        return false;
    }

    SendMessageW(save_format_combo_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"PNG"));
    SendMessageW(save_format_combo_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"BMP"));
    SendMessageW(recording_format_combo_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"MP4"));
    SendMessageW(recording_format_combo_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"GIF"));

    for (const HWND button : hotkey_buttons_) {
        if (button == nullptr) {
            return false;
        }
    }

    for (const HWND label : hotkey_labels_) {
        if (label == nullptr) {
            return false;
        }
    }

    CreateUIFont();
    RECT client_rect{};
    GetClientRect(window_, &client_rect);
    LayoutControls(client_rect.right - client_rect.left, client_rect.bottom - client_rect.top);
    UpdateActionState();
    UpdateHotkeyLabels();

    return true;
}

void MainWindow::CreateUIFont() {
    HFONT replacement = CreateUiFont(dpi_);
    if (!replacement && ui_font_) return;

    const HFONT previous = ui_font_;
    const bool owned_previous = owns_ui_font_;
    owns_ui_font_ = replacement != nullptr;
    ui_font_ = replacement ? replacement : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    ApplyFontToAllControls();
    title_bar_.SetFont(ui_font_);
    if (previous && owned_previous) DeleteObject(previous);
}

void MainWindow::ApplyFontToAllControls() {
    if (ui_font_ == nullptr) {
        return;
    }

    auto apply = [this](HWND hwnd) {
        if (hwnd != nullptr) {
            SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(ui_font_), TRUE);
        }
    };

    apply(full_capture_button_);
    apply(region_capture_button_);
    apply(window_capture_button_);
    apply(full_record_button_);
    apply(region_record_button_);
    apply(window_record_button_);
    apply(stop_record_button_);
    apply(recording_label_);
    apply(recording_format_combo_);
    apply(save_directory_button_);
    apply(save_directory_label_);
    apply(save_format_combo_);
    apply(launch_at_startup_checkbox_);
    apply(save_button_);
    apply(clear_button_);
    apply(status_label_);

    for (HWND button : hotkey_buttons_) {
        apply(button);
    }
    for (HWND label : hotkey_labels_) {
        apply(label);
    }
}

bool MainWindow::InitializeHotkeySettings() {
    auto load_result = settings_repository_.Load();
    if (load_result) {
        settings_ = load_result.Value();
    } else {
        MessageBoxW(window_,
                    load_result.Error().c_str(),
                    L"读取设置失败",
                    MB_OK | MB_ICONWARNING);
    }

    EnsureSaveDirectoryConfigured();
    UpdateSaveSettingsDisplay();
    UpdateRecordingSettingsDisplay();
    UpdateStartupOptionDisplay();
    UpdateSaveButtonLabel();

    auto startup_result = SyncLaunchAtStartupSetting(settings_.launch_at_startup);
    if (!startup_result) {
        MessageBoxW(window_,
                    startup_result.Error().c_str(),
                    L"同步开机启动失败",
                    MB_OK | MB_ICONWARNING);
    }

    auto hotkey_result = RegisterConfiguredHotkeys();
    if (!hotkey_result) {
        UpdateStatus(L"部分快捷键注册失败，请重新设置未被占用的组合键。");
        MessageBoxW(window_,
                    (std::wstring(L"以下快捷键未能注册：\n\n") + hotkey_result.Error()).c_str(),
                    L"快捷键注册失败",
                    MB_OK | MB_ICONWARNING);
        return false;
    }

    return true;
}

bool MainWindow::InitializeTrayIcon() {
    auto add_icon_result = tray_icon_controller_.AddIcon(window_, kTrayIconMessage);
    if (!add_icon_result) {
        MessageBoxW(window_,
                    add_icon_result.Error().c_str(),
                    L"托盘初始化失败",
                    MB_OK | MB_ICONWARNING);
        return false;
    }

    taskbar_created_message_ = RegisterWindowMessageW(L"TaskbarCreated");
    return true;
}

common::Result<MainWindow::SaveImageOutcome> MainWindow::SaveImageToConfiguredDirectory(
    const capture::CapturedImage& image) const {
    if (image.IsEmpty()) {
        return common::Result<SaveImageOutcome>::Failure(L"当前没有可保存的截图。");
    }

    capture::AutoSaveOptions options;
    options.directory = settings_.save_directory;
    options.format = settings_.save_format;

    const auto result = auto_save_service_.SaveImage(window_, image, options);
    if (!result) {
        return common::Result<SaveImageOutcome>::Failure(result.Error());
    }

    SaveImageOutcome outcome{};
    outcome.saved_path = result.Value().saved_path;
    if (result.Value().status == capture::AutoSaveStatus::SavedAndCopied) {
        return common::Result<SaveImageOutcome>::Success(std::move(outcome));
    }

    if (result.Value().status == capture::AutoSaveStatus::ClipboardFailed) {
        outcome.clipboard_failed = true;
        outcome.clipboard_error_message = result.Value().clipboard_error_message;
        return common::Result<SaveImageOutcome>::Success(std::move(outcome));
    }

    return common::Result<SaveImageOutcome>::Failure(L"保存截图失败。");
}

void MainWindow::UpdateSaveSettingsDisplay() const {
    if (save_directory_label_ != nullptr) {
        const std::wstring text = settings_.save_directory.empty()
                                      ? L"保存目录：未设置"
                                      : L"保存目录：" + settings_.save_directory;
        SetWindowTextW(save_directory_label_, text.c_str());
    }

    if (save_format_combo_ != nullptr) {
        SendMessageW(
            save_format_combo_, CB_SETCURSEL, SaveFormatComboIndex(settings_.save_format), 0);
    }
}

void MainWindow::UpdateStartupOptionDisplay() const {
    if (launch_at_startup_checkbox_ != nullptr) {
        SendMessageW(launch_at_startup_checkbox_,
                     BM_SETCHECK,
                     settings_.launch_at_startup ? BST_CHECKED : BST_UNCHECKED,
                     0);
    }
}

void MainWindow::UpdateSaveButtonLabel() const {
    if (save_button_ != nullptr) {
        const std::wstring text = std::wstring(L"立即保存 ") + FormatDisplayName(settings_.save_format);
        SetWindowTextW(save_button_, text.c_str());
    }
}

common::Result<std::wstring> MainWindow::ResolveDefaultSaveDirectory() const {
    PWSTR known_folder_path = nullptr;
    HRESULT hr = SHGetKnownFolderPath(FOLDERID_Pictures, KF_FLAG_DEFAULT, nullptr, &known_folder_path);
    if (SUCCEEDED(hr) && known_folder_path != nullptr) {
        std::filesystem::path pictures_path(known_folder_path);
        CoTaskMemFree(known_folder_path);
        return common::Result<std::wstring>::Success(
            (pictures_path / L"NativeScreenshot").wstring());
    }

    if (known_folder_path != nullptr) {
        CoTaskMemFree(known_folder_path);
    }

    DWORD required_size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (required_size > 0) {
        std::vector<wchar_t> buffer(required_size);
        if (GetEnvironmentVariableW(L"LOCALAPPDATA", buffer.data(), required_size) > 0) {
            return common::Result<std::wstring>::Success(
                (std::filesystem::path(buffer.data()) / L"NativeScreenshot" / L"Captures").wstring());
        }
    }

    return common::Result<std::wstring>::Failure(L"无法解析默认保存目录。");
}

common::Result<std::wstring> MainWindow::ResolveRecordingSaveDirectory() const {
    PWSTR known_folder_path = nullptr;
    const HRESULT result = SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_CREATE, nullptr, &known_folder_path);
    if (FAILED(result) || known_folder_path == nullptr) {
        CoTaskMemFree(known_folder_path);
        return common::Result<std::wstring>::Failure(L"无法解析系统视频文件夹。请检查视频文件夹是否可访问。");
    }
    const std::filesystem::path videos_path(known_folder_path);
    CoTaskMemFree(known_folder_path);
    return common::Result<std::wstring>::Success((videos_path / L"NativeScreenshot").wstring());
}

bool MainWindow::EnsureSaveDirectoryConfigured() {
    if (!settings_.save_directory.empty()) {
        return true;
    }

    auto default_directory_result = ResolveDefaultSaveDirectory();
    if (!default_directory_result) {
        MessageBoxW(window_,
                    default_directory_result.Error().c_str(),
                    L"设置保存目录失败",
                    MB_OK | MB_ICONWARNING);
        return false;
    }

    settings_.save_directory = default_directory_result.Value();
    auto save_result = settings_repository_.Save(settings_);
    if (!save_result) {
        MessageBoxW(window_,
                    save_result.Error().c_str(),
                    L"保存设置失败",
                    MB_OK | MB_ICONWARNING);
    }
    return true;
}

bool MainWindow::ChooseSaveDirectory(std::wstring& selected_directory) const {
    selected_directory.clear();

    ScopedComInitialization com_initialization;
    if (!com_initialization.IsAvailable()) {
        MessageBoxW(window_, L"初始化目录选择器失败。", L"选择目录失败", MB_OK | MB_ICONERROR);
        return false;
    }

    IFileDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (FAILED(hr) || dialog == nullptr) {
        MessageBoxW(window_, L"创建目录选择器失败。", L"选择目录失败", MB_OK | MB_ICONERROR);
        return false;
    }

    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(L"选择截图保存目录");

    if (!settings_.save_directory.empty()) {
        IShellItem* default_folder = nullptr;
        hr = SHCreateItemFromParsingName(
            settings_.save_directory.c_str(), nullptr, IID_PPV_ARGS(&default_folder));
        if (SUCCEEDED(hr) && default_folder != nullptr) {
            dialog->SetDefaultFolder(default_folder);
            dialog->SetFolder(default_folder);
            default_folder->Release();
        }
    }

    hr = dialog->Show(window_);
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
        dialog->Release();
        return false;
    }

    if (FAILED(hr)) {
        dialog->Release();
        MessageBoxW(window_, L"打开目录选择器失败。", L"选择目录失败", MB_OK | MB_ICONERROR);
        return false;
    }

    IShellItem* folder = nullptr;
    hr = dialog->GetResult(&folder);
    dialog->Release();
    if (FAILED(hr) || folder == nullptr) {
        MessageBoxW(window_, L"读取目录选择结果失败。", L"选择目录失败", MB_OK | MB_ICONERROR);
        return false;
    }

    PWSTR folder_path = nullptr;
    hr = folder->GetDisplayName(SIGDN_FILESYSPATH, &folder_path);
    folder->Release();
    if (FAILED(hr) || folder_path == nullptr) {
        MessageBoxW(window_, L"解析目录路径失败。", L"选择目录失败", MB_OK | MB_ICONERROR);
        return false;
    }

    selected_directory = folder_path;
    CoTaskMemFree(folder_path);
    return true;
}

void MainWindow::ApplySaveFormatSelection() {
    const int selected_index = static_cast<int>(SendMessageW(save_format_combo_, CB_GETCURSEL, 0, 0));
    if (selected_index == CB_ERR) {
        return;
    }

    const auto new_format = SaveFormatFromComboIndex(selected_index);
    if (new_format == settings_.save_format) {
        return;
    }

    const auto previous_format = settings_.save_format;
    settings_.save_format = new_format;

    auto save_result = settings_repository_.Save(settings_);
    if (!save_result) {
        settings_.save_format = previous_format;
        UpdateSaveSettingsDisplay();
        MessageBoxW(window_,
                    save_result.Error().c_str(),
                    L"保存设置失败",
                    MB_OK | MB_ICONWARNING);
        return;
    }

    UpdateSaveSettingsDisplay();
    UpdateSaveButtonLabel();
    UpdateStatus(std::wstring(L"默认保存格式已切换为 ") + FormatDisplayName(settings_.save_format) + L"。");
}

common::Result<void> MainWindow::SyncLaunchAtStartupSetting(bool enabled) const {
    if (enabled) {
        auto executable_path = ResolveExecutablePath();
        if (!executable_path) {
            return common::Result<void>::Failure(executable_path.Error());
        }

        ScopedRegistryKey registry_key;
        LONG result = RegCreateKeyExW(HKEY_CURRENT_USER,
                                      kStartupRegistryPath,
                                      0,
                                      nullptr,
                                      REG_OPTION_NON_VOLATILE,
                                      KEY_SET_VALUE,
                                      nullptr,
                                      &registry_key.key,
                                      nullptr);
        if (result != ERROR_SUCCESS) {
            return common::Result<void>::Failure(
                L"写入开机启动注册表失败。\n\n" +
                common::GetLastErrorMessage(static_cast<DWORD>(result)));
        }

        const std::wstring command_line = BuildStartupCommandLine(executable_path.Value());
        result = RegSetValueExW(
            registry_key.key,
            kStartupValueName,
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(command_line.c_str()),
            static_cast<DWORD>((command_line.size() + 1) * sizeof(wchar_t)));
        if (result != ERROR_SUCCESS) {
            return common::Result<void>::Failure(
                L"写入开机启动注册表失败。\n\n" +
                common::GetLastErrorMessage(static_cast<DWORD>(result)));
        }

        return common::Result<void>::Success();
    }

    ScopedRegistryKey registry_key;
    LONG result =
        RegOpenKeyExW(HKEY_CURRENT_USER, kStartupRegistryPath, 0, KEY_SET_VALUE, &registry_key.key);
    if (result == ERROR_FILE_NOT_FOUND) {
        return common::Result<void>::Success();
    }

    if (result != ERROR_SUCCESS) {
        return common::Result<void>::Failure(
            L"删除开机启动注册表失败。\n\n" +
            common::GetLastErrorMessage(static_cast<DWORD>(result)));
    }

    result = RegDeleteValueW(registry_key.key, kStartupValueName);
    if (result == ERROR_FILE_NOT_FOUND) {
        return common::Result<void>::Success();
    }

    if (result != ERROR_SUCCESS) {
        return common::Result<void>::Failure(
            L"删除开机启动注册表失败。\n\n" +
            common::GetLastErrorMessage(static_cast<DWORD>(result)));
    }

    return common::Result<void>::Success();
}

void MainWindow::UpdateRecordingSettingsDisplay() const {
    SendMessageW(recording_format_combo_, CB_SETCURSEL,
                 settings_.recording_format == capture::RecordingFileFormat::Gif ? 1 : 0, 0);
    if (!recording_service_.IsActive()) {
        SetWindowTextW(recording_label_, settings_.recording_format == capture::RecordingFileFormat::Gif ?
            L"原始分辨率 · 256 色 · 15 FPS · 循环播放" :
            L"原始分辨率 · 高画质 · 30 FPS · 无音频");
    }
}

void MainWindow::ApplyRecordingFormatSelection() {
    if (recording_service_.IsActive()) {
        UpdateRecordingSettingsDisplay();
        return;
    }
    const LRESULT index = SendMessageW(recording_format_combo_, CB_GETCURSEL, 0, 0);
    if (index == CB_ERR) return;
    const auto previous = settings_.recording_format;
    settings_.recording_format = index == 1 ? capture::RecordingFileFormat::Gif :
                                             capture::RecordingFileFormat::Mp4;
    if (settings_.recording_format == previous) return;
    const auto saved = settings_repository_.Save(settings_);
    if (!saved) {
        settings_.recording_format = previous;
        MessageBoxW(window_, saved.Error().c_str(), L"保存录屏格式失败", MB_OK | MB_ICONWARNING);
    } else {
        UpdateStatus(std::wstring(L"录屏保存格式已设置为 ") +
                     capture::RecordingFormatName(settings_.recording_format) + L"。");
    }
    UpdateRecordingSettingsDisplay();
}

void MainWindow::ToggleLaunchAtStartup() {
    if (launch_at_startup_checkbox_ == nullptr) {
        return;
    }

    const bool new_enabled =
        SendMessageW(launch_at_startup_checkbox_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool previous_enabled = settings_.launch_at_startup;
    if (new_enabled == previous_enabled) {
        return;
    }

    auto sync_result = SyncLaunchAtStartupSetting(new_enabled);
    if (!sync_result) {
        UpdateStartupOptionDisplay();
        MessageBoxW(window_,
                    sync_result.Error().c_str(),
                    L"更新开机启动失败",
                    MB_OK | MB_ICONWARNING);
        return;
    }

    settings_.launch_at_startup = new_enabled;
    auto save_result = settings_repository_.Save(settings_);
    if (!save_result) {
        settings_.launch_at_startup = previous_enabled;
        UpdateStartupOptionDisplay();

        std::wstring error_message = save_result.Error();
        auto rollback_result = SyncLaunchAtStartupSetting(previous_enabled);
        if (!rollback_result) {
            error_message += L"\n\n恢复注册表状态失败：\n" + rollback_result.Error();
        }

        MessageBoxW(window_, error_message.c_str(), L"保存设置失败", MB_OK | MB_ICONWARNING);
        return;
    }

    UpdateStartupOptionDisplay();
    UpdateStatus(new_enabled ? L"已开启开机启动，系统启动后会默认收至托盘。"
                             : L"已关闭开机启动。");
}

void MainWindow::LayoutControls(int client_width, int client_height) {
    static_cast<void>(client_height);
    title_bar_.Layout(client_width);
    client_width = MulDiv(client_width, 96, dpi_);
    const auto move = [this](HWND control, int x, int y, int width, int height, BOOL repaint) {
        ::MoveWindow(control, MulDiv(x, dpi_, 96), MulDiv(y, dpi_, 96),
                     MulDiv(width, dpi_, 96), MulDiv(height, dpi_, 96), repaint);
    };
    int y = kMargin + TitleBar::kHeight;
    int x = kMargin;

    move(full_capture_button_, x, y, kButtonWidth, kButtonHeight, TRUE);
    x += kButtonWidth + kGap;

    move(region_capture_button_, x, y, kButtonWidth, kButtonHeight, TRUE);
    x += kButtonWidth + kGap;

    move(window_capture_button_, x, y, kButtonWidth, kButtonHeight, TRUE);
    x += kButtonWidth + kGap;

    move(save_button_, x, y, kButtonWidth, kButtonHeight, TRUE);
    x += kButtonWidth + kGap;

    move(clear_button_, x, y, kButtonWidth, kButtonHeight, TRUE);

    y += kButtonHeight + kGap;

    x = kMargin;
    move(save_directory_button_, x, y, kButtonWidth, kButtonHeight, TRUE);
    y += kButtonHeight + kGap;

    const auto layout_combo = [&](HWND combo, int combo_x, int combo_y, int width) {
        move(combo, combo_x, combo_y, width, kComboBoxHeight, TRUE);
        SendMessageW(combo, CB_SETITEMHEIGHT, 0, MulDiv(24, dpi_, 96));
        // The combo's window height includes the drop-down list. Resize its closed
        // selection field separately, retaining the native theme's border insets.
        RECT combo_rect{};
        GetWindowRect(combo, &combo_rect);
        const int row_height = MulDiv(kButtonHeight, dpi_, 96);
        const LRESULT selection_height = SendMessageW(
            combo, CB_GETITEMHEIGHT, static_cast<WPARAM>(-1), 0);
        if (selection_height != CB_ERR) {
            const int border_height = combo_rect.bottom - combo_rect.top -
                                      static_cast<int>(selection_height);
            SendMessageW(combo, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1),
                         std::max(1, row_height - border_height));
        }
        GetWindowRect(combo, &combo_rect);
        SetWindowPos(combo, nullptr, MulDiv(combo_x, dpi_, 96),
                     MulDiv(combo_y, dpi_, 96) + (row_height - (combo_rect.bottom - combo_rect.top)) / 2,
                     0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    };
    layout_combo(save_format_combo_, x, y, kFormatComboWidth);
    x += kFormatComboWidth + kGap;

    move(save_directory_label_,
               x,
               y,
               std::max(220, client_width - (x + kMargin)),
               kButtonHeight,
               TRUE);

    y += kButtonHeight + kGap;

    // Native checkboxes toggle throughout their client area, including blank space.
    // Limit that area to the theme's measured glyph and label width.
    SIZE startup_size{};
    if (!SendMessageW(launch_at_startup_checkbox_, BCM_GETIDEALSIZE, 0,
                      reinterpret_cast<LPARAM>(&startup_size))) {
        startup_size.cx = MulDiv(kStartupOptionFallbackWidth, dpi_, 96);
    }
    ::MoveWindow(launch_at_startup_checkbox_, MulDiv(kMargin, dpi_, 96), MulDiv(y, dpi_, 96),
                 startup_size.cx, MulDiv(kButtonHeight, dpi_, 96), TRUE);

    y += kButtonHeight + kGap;

    move(full_record_button_, kMargin, y, kButtonWidth, kButtonHeight, TRUE);
    move(region_record_button_, kMargin + kButtonWidth + kGap, y, kButtonWidth, kButtonHeight, TRUE);
    move(window_record_button_, kMargin + 2 * (kButtonWidth + kGap), y, kButtonWidth, kButtonHeight, TRUE);
    const int recording_column_x = kMargin + 3 * (kButtonWidth + kGap);
    move(stop_record_button_, recording_column_x, y, kButtonWidth, kButtonHeight, TRUE);
    y += kButtonHeight + kGap;
    x = kMargin;
    layout_combo(recording_format_combo_, x, y, kFormatComboWidth);
    x += kFormatComboWidth + kGap;
    move(recording_label_, x, y, std::max(1, client_width - x - kMargin), kButtonHeight, TRUE);
    y += kButtonHeight + kGap;

    constexpr int kHotkeyColumnGap = 24;
    constexpr int kHotkeyRows = 3;
    for (const HotkeySlot slot : kConfigurableHotkeySlots) {
        const std::size_t index = HotkeySlotIndex(slot);
        const int column = static_cast<int>(index) / kHotkeyRows;
        const int row = static_cast<int>(index) % kHotkeyRows;
        // Keep recording hotkey buttons aligned with the Stop recording button
        // as the window grows; only the right-hand label width is flexible.
        const int column_x = column == 0 ? kMargin : recording_column_x;
        const int column_right = column == 0 ? recording_column_x - kHotkeyColumnGap : client_width - kMargin;
        const int label_x = column_x + kButtonWidth + kGap;
        const int row_y = y + row * (kButtonHeight + kGap);
        move(hotkey_buttons_[index], column_x, row_y, kButtonWidth, kButtonHeight, TRUE);
        move(hotkey_labels_[index], label_x, row_y,
             std::max(1, column_right - label_x), kButtonHeight, TRUE);
    }
    y += kHotkeyRows * (kButtonHeight + kGap);

    move(status_label_,
               kMargin,
               y,
               std::max(240, client_width - (kMargin * 2)),
               kStatusHeight,
               TRUE);
}

void MainWindow::UpdateStatus(const std::wstring& text) const {
    if (status_label_ != nullptr) {
        SetWindowTextW(status_label_, text.c_str());
    }
}

void MainWindow::UpdateHotkeyLabels() const {
    for (const HotkeySlot slot : kConfigurableHotkeySlots) {
        const std::size_t index = HotkeySlotIndex(slot);
        if (hotkey_labels_[index] == nullptr) {
            continue;
        }

        std::wstring text;
        if (recording_hotkey_slot_ == slot) {
            text = std::wstring(GetHotkeyLabelTitle(slot)) + L"录制中，按下组合键，Esc 取消";
        } else {
            text = std::wstring(GetHotkeyLabelTitle(slot)) +
                   hotkey::FormatHotkey(AccessHotkeyDefinition(settings_, slot));
            if (hotkey::IsValid(AccessHotkeyDefinition(settings_, slot))) {
                if (recording_hotkey_slot_ != HotkeySlot::None) {
                    text += L"（录制期间临时暂停）";
                } else {
                    text += hotkey_registered_[index] ? L"（全局已注册）" : L"（注册失败）";
                }
            }
        }

        SetWindowTextW(hotkey_labels_[index], text.c_str());
    }
}

void MainWindow::UpdateActionState() const {
    const BOOL has_image = image_.IsEmpty() ? FALSE : TRUE;
    EnableWindow(save_button_, has_image);
    EnableWindow(clear_button_, has_image);
    const bool active = recording_service_.IsActive();
    EnableWindow(full_record_button_, !active);
    EnableWindow(region_record_button_, !active);
    EnableWindow(window_record_button_, !active);
    EnableWindow(stop_record_button_, active && !recording_stopping_);
    EnableWindow(recording_format_combo_, !active);
    EnableWindow(full_capture_button_, !active);
    EnableWindow(region_capture_button_, !active);
    EnableWindow(window_capture_button_, !active);
    for (HWND button : hotkey_buttons_) EnableWindow(button, !active);
}

common::Result<capture::DesktopSnapshot> MainWindow::CaptureSnapshot() const {
    return capture_service_.CaptureDesktopSnapshot();
}

bool MainWindow::FinalizeCapturedImage(const std::wstring& capture_name) {
    UpdateHotkeyLabels();
    UpdateActionState();

    auto save_result = SaveImageToConfiguredDirectory(image_);
    if (!save_result) {
        UpdateStatus(capture_name + L"完成，但自动保存失败。");
        MessageBoxW(window_, save_result.Error().c_str(), L"保存失败", MB_OK | MB_ICONERROR);
        return true;
    }

    const SaveImageOutcome& outcome = save_result.Value();
    if (outcome.clipboard_failed) {
        UpdateStatus(capture_name + L"已自动保存到：" + outcome.saved_path + L"，但复制到剪贴板失败。");
        image_ = capture::CapturedImage{};
        UpdateActionState();
        MessageBoxW(window_,
                    outcome.clipboard_error_message.c_str(),
                    L"复制到剪贴板失败",
                    MB_OK | MB_ICONWARNING);
        return true;
    }

    UpdateStatus(capture_name + L"已自动保存为 " + FormatDisplayName(settings_.save_format) +
                 L"，并复制到剪贴板：" + outcome.saved_path);
    tray_icon_controller_.ShowSavedFile(capture_name + L"已保存并复制", outcome.saved_path);
    image_ = capture::CapturedImage{};
    UpdateActionState();
    return true;
}

bool MainWindow::CaptureDesktop() {
    if (capture_in_progress_ || recording_service_.IsActive()) {
        return false;
    }

    if (recording_hotkey_slot_ != HotkeySlot::None) {
        recording_hotkey_slot_ = HotkeySlot::None;
        RegisterConfiguredHotkeys();
    }

    ScopedBooleanReset capturing(capture_in_progress_);
    auto snapshot = CaptureSnapshot();
    if (!snapshot) {
        UpdateStatus(L"全屏截图失败。");
        MessageBoxW(window_, snapshot.Error().c_str(), L"截图失败", MB_OK | MB_ICONERROR);
        return false;
    }

    image_ = std::move(snapshot.Value().image);
    return FinalizeCapturedImage(L"全屏截图");
}

bool MainWindow::CaptureRegion() {
    if (capture_in_progress_ || recording_service_.IsActive()) {
        return false;
    }

    if (recording_hotkey_slot_ != HotkeySlot::None) {
        recording_hotkey_slot_ = HotkeySlot::None;
        RegisterConfiguredHotkeys();
    }

    ScopedBooleanReset capturing(capture_in_progress_);
    auto snapshot = CaptureSnapshot();
    if (!snapshot) {
        UpdateStatus(L"选区截图失败。");
        MessageBoxW(window_, snapshot.Error().c_str(), L"截图失败", MB_OK | MB_ICONERROR);
        return false;
    }

    auto selected_result = region_selection_overlay_.SelectRegion(snapshot.Value());
    if (!selected_result) {
        UpdateStatus(L"选区截图失败。");
        MessageBoxW(window_, selected_result.Error().c_str(), L"选区失败", MB_OK | MB_ICONERROR);
        return false;
    }

    if (!selected_result.Value().has_value()) {
        UpdateStatus(L"已取消选区截图。");
        return false;
    }

    if (selected_result.Value()->text_only) {
        UpdateStatus(L"已退出截图文字选择。");
        return true;
    }
    image_ = std::move(selected_result.Value()->image);
    return FinalizeCapturedImage(L"选区截图");
}

bool MainWindow::CaptureWindow() {
    if (capture_in_progress_ || recording_service_.IsActive()) {
        return false;
    }

    if (recording_hotkey_slot_ != HotkeySlot::None) {
        recording_hotkey_slot_ = HotkeySlot::None;
        RegisterConfiguredHotkeys();
    }

    ScopedBooleanReset capturing(capture_in_progress_);
    auto snapshot = CaptureSnapshot();
    if (!snapshot) {
        UpdateStatus(L"窗口截图失败。");
        MessageBoxW(window_, snapshot.Error().c_str(), L"截图失败", MB_OK | MB_ICONERROR);
        return false;
    }

    auto selected_window = window_selection_overlay_.SelectWindow(snapshot.Value(), {});
    if (!selected_window) {
        UpdateStatus(L"窗口截图失败。");
        MessageBoxW(window_,
                    selected_window.Error().c_str(),
                    L"窗口选择失败",
                    MB_OK | MB_ICONERROR);
        return false;
    }

    if (!selected_window.Value().has_value()) {
        UpdateStatus(L"已取消窗口截图。");
        return false;
    }

    auto captured_window =
        window_capture_service_.CaptureWindow(*selected_window.Value());
    if (!captured_window) {
        UpdateStatus(L"窗口截图失败。");
        MessageBoxW(window_, captured_window.Error().c_str(), L"窗口采集失败", MB_OK | MB_ICONERROR);
        return false;
    }

    const POINT window_origin{selected_window.Value()->bounds.left, selected_window.Value()->bounds.top};
    auto edited_result = region_selection_overlay_.EditWindow(
        snapshot.Value(), captured_window.Value(), window_origin);
    if (!edited_result) {
        UpdateStatus(L"窗口截图失败。");
        MessageBoxW(window_, edited_result.Error().c_str(), L"编辑失败", MB_OK | MB_ICONERROR);
        return false;
    }

    if (!edited_result.Value().has_value()) {
        UpdateStatus(L"已取消窗口截图。");
        return false;
    }

    if (edited_result.Value()->text_only) {
        UpdateStatus(L"已退出截图文字选择。");
        return true;
    }
    image_ = std::move(edited_result.Value()->image);
    return FinalizeCapturedImage(L"窗口截图");
}

void MainWindow::StartScreenRecording(RecordingMode mode) {
    if (capture_in_progress_ || recording_service_.IsActive()) return;
    if (recording_hotkey_slot_ != HotkeySlot::None) CancelHotkeyRecording();
    ScopedBooleanReset capturing(capture_in_progress_);
    const auto recording_directory = ResolveRecordingSaveDirectory();
    if (!recording_directory) {
        MessageBoxW(window_, recording_directory.Error().c_str(), L"录屏失败", MB_OK | MB_ICONERROR);
        return;
    }
    const std::filesystem::path directory(recording_directory.Value());
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) {
        const std::wstring message = L"无法创建录屏保存目录：\n" + directory.wstring();
        MessageBoxW(window_, message.c_str(), L"录屏失败", MB_OK | MB_ICONERROR);
        return;
    }

    const bool was_visible = IsWindowVisible(window_) != FALSE;
    if (tray_icon_controller_.IsInstalled()) {
        // Hide without the DWM fade-out so no frame of this window reaches the capture.
        // Don't toggle display affinity for a window that is about to be hidden:
        // changing it while hidden can leave the DWM surface blank (white) when the
        // window is shown again after recording.
        const BOOL disable_transitions = TRUE;
        DwmSetWindowAttribute(window_, DWMWA_TRANSITIONS_FORCEDISABLED,
                              &disable_transitions, sizeof(disable_transitions));
        HideToTray(false);
        // Wait for the hidden window to disappear from the compositor before capture.
        DwmFlush();
        const BOOL enable_transitions = FALSE;
        DwmSetWindowAttribute(window_, DWMWA_TRANSITIONS_FORCEDISABLED,
                              &enable_transitions, sizeof(enable_transitions));
    } else {
        // Without a tray icon the window stays on screen; keep it out of the recording.
        recording_capture_excluded_ =
            SetWindowDisplayAffinity(window_, WDA_EXCLUDEFROMCAPTURE) != FALSE;
    }
    const auto restore = [this, was_visible]() {
        ReleaseRecordingCaptureExclusion();
        if (was_visible) ShowFromTray();
    };
    RECT region{GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), 0, 0};
    region.right = region.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    region.bottom = region.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    HWND target_window = nullptr;
    if (mode == RecordingMode::Window) {
        auto snapshot = CaptureSnapshot();
        if (!snapshot) { restore(); UpdateStatus(L"无法创建窗口选择画面。"); return; }
        auto selection = window_selection_overlay_.SelectWindow(snapshot.Value(), {window_}, true);
        if (!selection || !selection.Value()) {
            restore();
            UpdateStatus(L"已取消窗口录制。");
            if (!selection) MessageBoxW(window_, selection.Error().c_str(), L"窗口选择失败", MB_OK | MB_ICONERROR);
            return;
        }
        target_window = selection.Value()->handle;
        region = selection.Value()->bounds;
    } else if (mode == RecordingMode::Region) {
        auto snapshot = CaptureSnapshot();
        if (!snapshot) {
            restore();
            MessageBoxW(window_, snapshot.Error().c_str(), L"录屏选区失败", MB_OK | MB_ICONERROR);
            return;
        }
        UpdateStatus(L"请选择录屏区域并确认，Esc 取消。");
        auto selection = region_selection_overlay_.SelectRegion(snapshot.Value(), true);
        if (!selection || !selection.Value().has_value()) {
            restore();
            UpdateStatus(L"已取消选区录屏。");
            if (!selection) MessageBoxW(window_, selection.Error().c_str(), L"录屏选区失败", MB_OK | MB_ICONERROR);
            return;
        }
        region = selection.Value()->region;
        OffsetRect(&region, snapshot.Value().origin_x, snapshot.Value().origin_y);
    }

    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t base_name[32]{};
    swprintf_s(base_name, L"%02u-%02u-%02u-%02u-%02u-%02u",
               time.wYear % 100, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
    const std::wstring extension = std::wstring(L".") + capture::RecordingExtension(settings_.recording_format);
    std::filesystem::path output_path = directory / (base_name + extension);
    for (unsigned suffix = 1; std::filesystem::exists(output_path, error); ++suffix) {
        wchar_t name[64]{};
        swprintf_s(name, L"%s_%02u%s", base_name, suffix, extension.c_str());
        output_path = directory / name;
    }
    if (error) {
        restore();
        MessageBoxW(window_, L"无法检查录屏文件名，请检查保存目录是否可访问。", L"录屏失败", MB_OK | MB_ICONERROR);
        return;
    }
    auto result = target_window ? recording_service_.StartWindow(target_window, output_path.wstring()) :
        recording_service_.Start(region, output_path.wstring());
    if (!result) {
        restore();
        UpdateStatus(L"录屏启动失败。");
        MessageBoxW(window_, result.Error().c_str(), L"录屏失败", MB_OK | MB_ICONERROR);
        return;
    }
    recording_started_ = GetTickCount64();
    recording_stopping_ = false;
    const wchar_t* mode_label = mode == RecordingMode::Window ? L"窗口录制" :
        mode == RecordingMode::Region ? L"选区录制" : L"全屏录制";
    auto overlay_result = recording_overlay_.Show(window_, kRecordingStopMessage,
        recording_service_.CurrentRegion(), mode_label);
    if (!overlay_result) {
        recording_service_.Stop();
        restore();
        UpdateStatus(L"录屏提示层创建失败，录屏已停止。");
        MessageBoxW(window_, overlay_result.Error().c_str(), L"录屏失败", MB_OK | MB_ICONERROR);
        return;
    }
    if (SetTimer(window_, kRecordingTimerId, 250, nullptr) == 0) {
        recording_service_.Stop();
        recording_overlay_.Close();
        restore();
        UpdateStatus(L"无法创建录屏状态计时器，录屏已停止。");
        return;
    }
    SetWindowTextW(window_, L"录制中 - 原生 Win32 截图工具");
    UpdateActionState();
    UpdateStatus(L"正在录屏，按 " + hotkey::FormatHotkey(settings_.screen_recording_hotkey) +
                 L" 或使用托盘菜单停止并保存。");
    PollScreenRecording();
}

void MainWindow::StopScreenRecording() {
    if (!recording_service_.IsActive() || recording_stopping_) return;
    recording_stopping_ = true;
    recording_service_.RequestStop();
    recording_overlay_.Update(recording_service_.CurrentRegion(), (GetTickCount64() - recording_started_) / 1000, true);
    SetWindowTextW(recording_label_, L"正在结束录屏并保存视频…");
    UpdateActionState();
}

void MainWindow::PollScreenRecording() {
    if (!recording_service_.IsActive()) return;
    if (recording_service_.IsFinished()) {
        KillTimer(window_, kRecordingTimerId);
        recording_overlay_.Close();
        auto result = recording_service_.Stop();
        recording_stopping_ = false;
        ReleaseRecordingCaptureExclusion();
        SetWindowTextW(window_, L"原生 Win32 截图工具");
        UpdateRecordingSettingsDisplay();
        UpdateActionState();
        if (result) {
            CopySavedRecording(result.Value(), true);
        } else {
            UpdateStatus(L"录屏保存失败，请检查磁盘空间及保存目录。");
            ShowFromTray();
            MessageBoxW(window_, result.Error().c_str(), L"录屏失败", MB_OK | MB_ICONERROR);
        }
        return;
    }
    if (!recording_stopping_) {
        const ULONGLONG seconds = (GetTickCount64() - recording_started_) / 1000;
        recording_overlay_.Update(recording_service_.CurrentRegion(), seconds, false);
        wchar_t text[96]{};
        swprintf_s(text, L"正在录制 %02llu:%02llu:%02llu · %s",
                   seconds / 3600, (seconds / 60) % 60, seconds % 60,
                   capture::RecordingFormatName(settings_.recording_format));
        SetWindowTextW(recording_label_, text);
    }
}

common::Result<void> MainWindow::CopySavedRecording(const std::wstring& path, bool show_notification) {
    const auto result = capture::FileClipboardWriter{}.CopyToClipboard(window_, path);
    if (result) {
        UpdateStatus(L"录屏已保存并复制到剪贴板：" + path);
        if (show_notification) {
            tray_icon_controller_.ShowSavedFile(L"录屏已保存并复制", path);
        }
    } else {
        UpdateStatus(L"录屏已保存到：" + path + L"，但复制到剪贴板失败。");
        if (show_notification) {
            tray_icon_controller_.ShowSavedFile(L"录屏已保存，复制失败", path);
        }
    }
    return result;
}

void MainWindow::SaveCapture() {
    if (image_.IsEmpty()) {
        return;
    }

    auto save_result = SaveImageToConfiguredDirectory(image_);
    if (!save_result) {
        MessageBoxW(window_, save_result.Error().c_str(), L"保存失败", MB_OK | MB_ICONERROR);
        return;
    }

    const SaveImageOutcome& outcome = save_result.Value();
    if (outcome.clipboard_failed) {
        UpdateStatus(L"已保存到：" + outcome.saved_path + L"，但复制到剪贴板失败。");
        MessageBoxW(window_,
                    outcome.clipboard_error_message.c_str(),
                    L"复制到剪贴板失败",
                    MB_OK | MB_ICONWARNING);
        return;
    }

    UpdateStatus(std::wstring(L"已保存为 ") + FormatDisplayName(settings_.save_format) +
                 L"，并复制到剪贴板：" + outcome.saved_path);
    tray_icon_controller_.ShowSavedFile(L"截图已保存并复制", outcome.saved_path);
}

void MainWindow::ClearCapture() {
    image_ = capture::CapturedImage{};
    UpdateActionState();
    UpdateStatus(L"截图已清空。");
}

void MainWindow::BeginHotkeyRecording(HotkeySlot slot) {
    if (recording_service_.IsActive()) return;
    recording_hotkey_slot_ = slot;
    UnregisterAllHotkeys();
    UpdateHotkeyLabels();
    UpdateStatus(std::wstring(L"请按下新的") + GetCaptureModeName(slot) +
                 L"快捷键组合，至少包含 Ctrl / Shift / Alt / Win 中的一种。");
    SetFocus(window_);
}

void MainWindow::CancelHotkeyRecording() {
    if (recording_hotkey_slot_ == HotkeySlot::None) {
        return;
    }

    recording_hotkey_slot_ = HotkeySlot::None;
    auto register_result = RegisterConfiguredHotkeys();
    if (!register_result) {
        MessageBoxW(window_,
                    (std::wstring(L"以下快捷键未能注册：\n\n") + register_result.Error()).c_str(),
                    L"快捷键注册失败",
                    MB_OK | MB_ICONWARNING);
    }
    UpdateStatus(L"已取消快捷键修改。");
}

void MainWindow::CommitRecordedHotkey(UINT virtual_key) {
    const HotkeySlot slot = recording_hotkey_slot_;
    if (slot == HotkeySlot::None) {
        return;
    }

    if (virtual_key == VK_ESCAPE) {
        CancelHotkeyRecording();
        return;
    }

    if (hotkey::IsModifierKey(virtual_key)) {
        return;
    }

    const hotkey::HotkeyDefinition definition = hotkey::BuildFromKeyboardState(virtual_key);
    if (!hotkey::IsValid(definition)) {
        MessageBoxW(window_,
                    L"快捷键必须至少包含一个修饰键，且最后一个按键不能只是 Ctrl / Shift / Alt / Win。",
                    L"快捷键无效",
                    MB_OK | MB_ICONWARNING);
        return;
    }

    if (!ApplyRecordedHotkey(slot, definition)) {
        UpdateHotkeyLabels();
        return;
    }

    UpdateStatus(std::wstring(L"新的") + GetCaptureModeName(slot) +
                 L"快捷键已生效：" + hotkey::FormatHotkey(definition));
}

bool MainWindow::ApplyRecordedHotkey(HotkeySlot slot,
                                     const hotkey::HotkeyDefinition& definition) {
    for (const HotkeySlot other_slot : kConfigurableHotkeySlots) {
        if (other_slot == slot) {
            continue;
        }

        if (SameHotkey(definition, AccessHotkeyDefinition(settings_, other_slot))) {
            MessageBoxW(window_,
                        (std::wstring(L"该组合键已经分配给") + GetCaptureModeName(other_slot) +
                         L"，请使用其他组合键。")
                            .c_str(),
                        L"快捷键冲突",
                        MB_OK | MB_ICONWARNING);
            return false;
        }
    }

    const settings::AppSettings previous_settings = settings_;
    AccessHotkeyDefinition(settings_, slot) = definition;
    recording_hotkey_slot_ = HotkeySlot::None;

    auto register_result = RegisterConfiguredHotkeys();
    if (!register_result) {
        settings_ = previous_settings;
        auto rollback_result = RegisterConfiguredHotkeys();
        UpdateStatus(std::wstring(L"新的") + GetCaptureModeName(slot) +
                     L"快捷键注册失败，已恢复原设置。");
        std::wstring message = std::wstring(L"无法注册新的") + GetCaptureModeName(slot) +
                               L"快捷键，可能已被其他程序占用。\n\n" + register_result.Error();
        if (!rollback_result) {
            message += L"\n\n恢复原设置后仍有以下快捷键未能注册：\n\n" + rollback_result.Error();
        }
        MessageBoxW(window_,
                    message.c_str(),
                    L"快捷键注册失败",
                    MB_OK | MB_ICONWARNING);
        return false;
    }

    auto save_result = settings_repository_.Save(settings_);
    if (!save_result) {
        MessageBoxW(window_,
                    save_result.Error().c_str(),
                    L"保存设置失败",
                    MB_OK | MB_ICONWARNING);
    }

    return true;
}

common::Result<void> MainWindow::RegisterConfiguredHotkeys() {
    UnregisterAllHotkeys();

    std::vector<std::wstring> failed_messages;
    for (const HotkeySlot slot : kConfigurableHotkeySlots) {
        if (!hotkey::IsValid(AccessHotkeyDefinition(settings_, slot))) {
            continue;
        }
        auto register_result = hotkey_manager_.RegisterHotkey(
            window_, GetHotkeyIdentifier(slot), AccessHotkeyDefinition(settings_, slot));
        if (register_result) {
            hotkey_registered_[HotkeySlotIndex(slot)] = true;
            continue;
        }

        hotkey_registered_[HotkeySlotIndex(slot)] = false;
        failed_messages.push_back(std::wstring(GetCaptureModeName(slot)) + L"：" +
                                  register_result.Error());
    }

    UpdateHotkeyLabels();

    if (failed_messages.empty()) {
        return common::Result<void>::Success();
    }

    std::wstring error_summary;
    for (std::size_t index = 0; index < failed_messages.size(); ++index) {
        if (index > 0) {
            error_summary += L"\n";
        }
        error_summary += failed_messages[index];
    }

    return common::Result<void>::Failure(std::move(error_summary));
}

void MainWindow::UnregisterAllHotkeys() {
    for (const HotkeySlot slot : kConfigurableHotkeySlots) {
        hotkey_manager_.UnregisterHotkey(window_, GetHotkeyIdentifier(slot));
        hotkey_registered_[HotkeySlotIndex(slot)] = false;
    }
}

bool MainWindow::TriggerCaptureByHotkey(int hotkey_identifier) {
    if (recording_hotkey_slot_ != HotkeySlot::None) {
        return false;
    }

    switch (hotkey_identifier) {
    case kFullHotkeyId:
        return CaptureDesktop();
    case kRegionHotkeyId:
        return CaptureRegion();
    case kWindowHotkeyId:
        return CaptureWindow();
    case kRecordingHotkeyId:
        if (recording_service_.IsActive()) StopScreenRecording();
        else StartScreenRecording();
        return true;
    case kRegionRecordingHotkeyId:
        if (recording_service_.IsActive()) StopScreenRecording();
        else StartScreenRecording(RecordingMode::Region);
        return true;
    case kWindowRecordingHotkeyId:
        if (recording_service_.IsActive()) StopScreenRecording();
        else StartScreenRecording(RecordingMode::Window);
        return true;
    default:
        return false;
    }
}

void MainWindow::HideToTray(bool show_hint) {
    if (hidden_to_tray_ || window_ == nullptr) {
        return;
    }

    hidden_to_tray_ = true;
    ShowWindow(window_, SW_HIDE);
    if (show_hint && !tray_hint_shown_) {
        tray_icon_controller_.ShowBalloon(L"原生 Win32 截图工具",
                                          L"程序已隐藏到托盘，双击托盘图标可恢复主窗口。");
        tray_hint_shown_ = true;
    }
}

void MainWindow::ShowFromTray() {
    hidden_to_tray_ = false;
    ShowWindow(window_, IsIconic(window_) ? SW_RESTORE : SW_SHOW);
    UpdateWindow(window_);
    SetForegroundWindow(window_);
}

void MainWindow::ReleaseRecordingCaptureExclusion() {
    if (!recording_capture_excluded_) return;
    recording_capture_excluded_ = false;
    SetWindowDisplayAffinity(window_, WDA_NONE);
}

void MainWindow::ExitApplication() {
    if (capture_in_progress_) return;
    if (recording_service_.IsActive()) {
        recording_overlay_.Close();
        UpdateStatus(L"正在结束录屏并保存视频…");
        auto result = recording_service_.Stop();
        if (result) {
            const auto clipboard_result = CopySavedRecording(result.Value(), false);
            if (!clipboard_result) {
                const std::wstring message = L"录屏已保存到：" + result.Value() +
                    L"\n但复制到剪贴板失败。\n" + clipboard_result.Error();
                MessageBoxW(window_, message.c_str(), L"录屏已保存", MB_OK | MB_ICONWARNING);
            }
        } else {
            MessageBoxW(window_, result.Error().c_str(), L"录屏保存失败", MB_OK | MB_ICONERROR);
        }
    }
    exiting_ = true;
    hidden_to_tray_ = false;
    DestroyWindow(window_);
}

void MainWindow::HandleTrayCommand(TrayMenuCommand command) {
    switch (command) {
    case TrayMenuCommand::ShowWindow:
        ShowFromTray();
        break;
    case TrayMenuCommand::CaptureRegion:
        CaptureRegion();
        break;
    case TrayMenuCommand::CaptureFull:
        CaptureDesktop();
        break;
    case TrayMenuCommand::CaptureWindow:
        CaptureWindow();
        break;
    case TrayMenuCommand::RecordFull:
        StartScreenRecording();
        break;
    case TrayMenuCommand::RecordRegion:
        StartScreenRecording(RecordingMode::Region);
        break;
    case TrayMenuCommand::RecordWindow:
        StartScreenRecording(RecordingMode::Window);
        break;
    case TrayMenuCommand::StopRecording:
        StopScreenRecording();
        break;
    case TrayMenuCommand::ExitApplication:
        ExitApplication();
        break;
    case TrayMenuCommand::None:
    default:
        break;
    }
}

LRESULT MainWindow::HandleMessage(UINT message, WPARAM w_param, LPARAM l_param) {
    switch (message) {
    case WM_NCCALCSIZE:
        return TitleBar::CalculateClient(window_, w_param, l_param);
    case WM_NCHITTEST:
        return TitleBar::HitTest(window_, l_param);
    case WM_SETTEXT: {
        const LRESULT result = DefWindowProcW(window_, message, w_param, l_param);
        InvalidateRect(window_, nullptr, FALSE);
        return result;
    }
    case WM_ACTIVATE:
        InvalidateRect(window_, nullptr, FALSE);
        break;
    case WM_MEASUREITEM:
        if (auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(l_param);
            item->CtlType == ODT_COMBOBOX &&
                (item->CtlID == kSaveFormatComboId || item->CtlID == kRecordingFormatComboId)) {
            item->itemHeight = MulDiv(24, dpi_, 96);
            return TRUE;
        }
        if (tray_icon_controller_.MeasureMenuItem(*reinterpret_cast<MEASUREITEMSTRUCT*>(l_param))) return TRUE;
        break;
    case WM_DRAWITEM: {
        const auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(l_param);
        if (item.CtlType == ODT_COMBOBOX &&
            (item.CtlID == kSaveFormatComboId || item.CtlID == kRecordingFormatComboId)) {
            const int saved_dc = SaveDC(item.hDC);
            const bool selected = (item.itemState & ODS_SELECTED) != 0;
            FillRect(item.hDC, &item.rcItem,
                     GetSysColorBrush(selected ? COLOR_HIGHLIGHT : COLOR_WINDOW));
            SetBkMode(item.hDC, TRANSPARENT);
            SetTextColor(item.hDC, GetSysColor((item.itemState & ODS_DISABLED) ? COLOR_GRAYTEXT :
                         selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
            if (ui_font_) SelectObject(item.hDC, ui_font_);
            if (item.itemID != static_cast<UINT>(-1)) {
                RECT text_rect = item.rcItem;
                text_rect.left += MulDiv(4, dpi_, 96);
                const wchar_t* text = item.CtlID == kRecordingFormatComboId ?
                    (item.itemID == 1 ? L"GIF" : L"MP4") : (item.itemID == 1 ? L"BMP" : L"PNG");
                DrawTextW(item.hDC, text, -1, &text_rect,
                          DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            }
            if ((item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT)) {
                DrawFocusRect(item.hDC, &item.rcItem);
            }
            RestoreDC(item.hDC, saved_dc);
            return TRUE;
        }
        if (title_bar_.DrawButton(item) || tray_icon_controller_.DrawMenuItem(item)) return TRUE;
        break;
    }
    case WM_CREATE:
        dpi_ = WindowDpi(window_);
        if (!title_bar_.Create(window_, instance_)) return -1;
        if (!CreateChildControls()) {
            return -1;
        }
        InitializeHotkeySettings();
        InitializeTrayIcon();
        return 0;

    case kRecordingStopMessage:
        StopScreenRecording();
        return 0;

    case WM_GETMINMAXINFO: {
        auto* min_max_info = reinterpret_cast<MINMAXINFO*>(l_param);
        const UINT dpi = WindowDpi(window_);
        min_max_info->ptMinTrackSize.x = MulDiv(kMinWindowWidth, dpi, 96);
        min_max_info->ptMinTrackSize.y = MulDiv(kMinWindowHeight, dpi, 96);
        return 0;
    }

    case WM_DPICHANGED: {
        dpi_ = LOWORD(w_param);
        CreateUIFont();
        const auto* bounds = reinterpret_cast<const RECT*>(l_param);
        SetWindowPos(window_, nullptr, bounds->left, bounds->top,
                     bounds->right - bounds->left, bounds->bottom - bounds->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        RECT client_rect{};
        GetClientRect(window_, &client_rect);
        LayoutControls(client_rect.right, client_rect.bottom);
        InvalidateRect(window_, nullptr, TRUE);
        return 0;
    }

    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    }

    case WM_SIZE:
        if (w_param == SIZE_MINIMIZED) {
            HideToTray();
            return 0;
        }
        LayoutControls(LOWORD(l_param), HIWORD(l_param));
        return 0;

    case WM_HOTKEY:
        if (TriggerCaptureByHotkey(static_cast<int>(w_param))) {
            return 0;
        }
        break;

    case WM_TIMER:
        if (w_param == kRecordingTimerId) {
            PollScreenRecording();
            return 0;
        }
        break;

    case TrayIconController::kSavedFileMessage: {
        const auto path = tray_icon_controller_.HandleSavedFileEvent(static_cast<UINT>(w_param),
                                                                    static_cast<UINT>(l_param));
        if (path.empty()) return 0;
        ScopedComInitialization com;
        PIDLIST_ABSOLUTE item = nullptr;
        if (com.IsAvailable() && SUCCEEDED(SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr))) {
            const HRESULT opened = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
            CoTaskMemFree(item);
            if (SUCCEEDED(opened)) return 0;
        }
        const auto folder = std::filesystem::path(path).parent_path();
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(window_, L"open", folder.c_str(), nullptr,
                                                    nullptr, SW_SHOWNORMAL)) <= 32) {
            MessageBoxW(window_, folder.c_str(), L"无法打开所在文件夹", MB_OK | MB_ICONWARNING);
        }
        return 0;
    }
    case kTrayIconMessage:
        switch (tray_icon_controller_.UsesVersion4() ? LOWORD(l_param) : l_param) {
        case NIN_POPUPOPEN:
            tray_icon_controller_.ShowTooltip(POINT{GET_X_LPARAM(w_param), GET_Y_LPARAM(w_param)});
            return 0;
        case NIN_POPUPCLOSE:
            tray_icon_controller_.HideTooltip();
            return 0;
        case NIN_SELECT:
        case NIN_KEYSELECT:
        case WM_LBUTTONDBLCLK:
            ShowFromTray();
            return 0;
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU: {
            POINT point{GET_X_LPARAM(w_param), GET_Y_LPARAM(w_param)};
            if (!tray_icon_controller_.UsesVersion4()) GetCursorPos(&point);
            if (auto command = tray_icon_controller_.ShowContextMenu(window_, point,
                    recording_service_.IsActive(), recording_stopping_);
                command.has_value()) {
                HandleTrayCommand(*command);
            }
            return 0;
        }
        default:
            break;
        }
        break;

    case WM_CONTEXTMENU: {
        POINT point{GET_X_LPARAM(l_param), GET_Y_LPARAM(l_param)};
        if (point.x == -1 && point.y == -1) {
            point = {MulDiv(kMargin, dpi_, 96), MulDiv(TitleBar::kHeight, dpi_, 96)};
            ClientToScreen(window_, &point);
        }
        if (auto command = tray_icon_controller_.ShowContextMenu(window_, point,
                recording_service_.IsActive(), recording_stopping_)) HandleTrayCommand(*command);
        return 0;
    }

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (recording_hotkey_slot_ != HotkeySlot::None) {
            CommitRecordedHotkey(static_cast<UINT>(w_param));
            return 0;
        }
        break;

    case WM_COMMAND:
        if (title_bar_.HandleCommand(LOWORD(w_param))) return 0;
        if (LOWORD(w_param) == kSaveFormatComboId && HIWORD(w_param) == CBN_SELCHANGE) {
            ApplySaveFormatSelection();
            return 0;
        }
        if (LOWORD(w_param) == kRecordingFormatComboId && HIWORD(w_param) == CBN_SELCHANGE) {
            ApplyRecordingFormatSelection();
            return 0;
        }

        switch (LOWORD(w_param)) {
        case kFullRecordButtonId:
            StartScreenRecording();
            return 0;
        case kRegionRecordButtonId:
            StartScreenRecording(RecordingMode::Region);
            return 0;
        case kWindowRecordButtonId:
            StartScreenRecording(RecordingMode::Window);
            return 0;
        case kStopRecordButtonId:
            StopScreenRecording();
            return 0;
        case kRecordingHotkeyButtonId:
            BeginHotkeyRecording(HotkeySlot::ScreenRecording);
            return 0;
        case kRegionRecordingHotkeyButtonId:
            BeginHotkeyRecording(HotkeySlot::RegionRecording);
            return 0;
        case kWindowRecordingHotkeyButtonId:
            BeginHotkeyRecording(HotkeySlot::WindowRecording);
            return 0;
        case kFullCaptureButtonId:
            CaptureDesktop();
            return 0;
        case kRegionCaptureButtonId:
            CaptureRegion();
            return 0;
        case kWindowCaptureButtonId:
            CaptureWindow();
            return 0;
        case kSaveDirectoryButtonId: {
            std::wstring selected_directory;
            if (!ChooseSaveDirectory(selected_directory)) {
                return 0;
            }

            const std::wstring previous_directory = settings_.save_directory;
            settings_.save_directory = selected_directory;

            auto save_result = settings_repository_.Save(settings_);
            if (!save_result) {
                settings_.save_directory = previous_directory;
                MessageBoxW(window_,
                            save_result.Error().c_str(),
                            L"保存设置失败",
                            MB_OK | MB_ICONWARNING);
                return 0;
            }

            UpdateSaveSettingsDisplay();
            UpdateStatus(L"保存目录已更新为：" + settings_.save_directory);
            return 0;
        }
        case kSaveButtonId:
            SaveCapture();
            return 0;
        case kClearButtonId:
            ClearCapture();
            return 0;
        case kLaunchAtStartupCheckboxId:
            if (HIWORD(w_param) == BN_CLICKED) {
                ToggleLaunchAtStartup();
                return 0;
            }
            break;
        case kFullHotkeyButtonId:
            BeginHotkeyRecording(HotkeySlot::FullCapture);
            return 0;
        case kRegionHotkeyButtonId:
            BeginHotkeyRecording(HotkeySlot::RegionCapture);
            return 0;
        case kWindowHotkeyButtonId:
            BeginHotkeyRecording(HotkeySlot::WindowCapture);
            return 0;
        default:
            break;
        }
        break;

    case WM_CLOSE:
        if (!exiting_) {
            HideToTray();
            return 0;
        }
        break;

    case WM_PAINT: {
        PAINTSTRUCT paint_struct{};
        HDC hdc = BeginPaint(window_, &paint_struct);

        RECT client_rect{};
        GetClientRect(window_, &client_rect);
        FillRect(hdc, &client_rect, GetSysColorBrush(COLOR_WINDOW));
        title_bar_.Paint(hdc);

        EndPaint(window_, &paint_struct);
        return 0;
    }

    case WM_DESTROY:
        KillTimer(window_, kRecordingTimerId);
        recording_overlay_.Close();
        recording_service_.Stop();
        if (ui_font_ != nullptr && owns_ui_font_) {
            DeleteObject(ui_font_);
        }
        ui_font_ = nullptr;
        owns_ui_font_ = false;
        tray_icon_controller_.RemoveIcon();
        UnregisterAllHotkeys();
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }

    if (taskbar_created_message_ != 0 && message == taskbar_created_message_) {
        auto readd_result = tray_icon_controller_.ReAddIcon(window_, kTrayIconMessage);
        if (!readd_result) {
            UpdateStatus(L"托盘图标恢复失败。");
        }
        return 0;
    }

    return DefWindowProcW(window_, message, w_param, l_param);
}

}  // namespace ui
