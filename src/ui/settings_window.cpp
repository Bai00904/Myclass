#include "ui/settings_window.h"

#include <commdlg.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include <commctrl.h>

#include "core/version.h"
#include "cw_assets.h"
#include "platform/app_messages.h"
#include "platform/autostart.h"
#include "platform/logging.h"
#include "platform/update_client.h"
#include "platform/update_source.h"
#include "platform/win32/win_util.h"
#include "ui/draw_util.h"
#include "ui/layered_canvas.h"
#include "ui/theme.h"

#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif

namespace cw::ui {
namespace {

constexpr int kLogicalWidth = 760;
constexpr int kLogicalHeight = 740;
constexpr DWORD kWindowStyle =
    WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;

constexpr UINT kUpdateMessage = WM_APP + 0x71;

enum ControlId : int {
  kListId = 100,
  kEditId,
  kEditName,
  kEditWeight,
  kBtnAdd,
  kBtnUpdate,
  kBtnDelete,
  kBtnOpenFolder,
  kBtnResetColors,
  kBtnCheckUpdate,
  kChkAutoStart,
  kChkConfirm,
  kLblUpdateSource,
  kStatus,
  kLblTips,
  kLblWidths,
  kLblVersion,
  kSliderScale,
  kLblScaleTitle,
  kLblScaleValue,
  kColorBase = 200,
};

[[nodiscard]] std::wstring format_weight(double weight) {
  char buffer[48]{};
  const auto result = std::to_chars(buffer, buffer + sizeof(buffer), weight,
                                    std::chars_format::general);
  if (result.ec == std::errc{}) {
    return platform::widen(std::string_view(buffer, static_cast<std::size_t>(result.ptr - buffer)));
  }
  return L"1";
}

[[nodiscard]] HFONT make_ui_font(float pixel_height, bool semibold) {
  LOGFONTW logfont{};
  logfont.lfHeight = -static_cast<LONG>(std::max(8.0f, std::round(pixel_height)));
  logfont.lfWeight = semibold ? FW_SEMIBOLD : FW_NORMAL;
  logfont.lfCharSet = DEFAULT_CHARSET;
  logfont.lfQuality = CLEARTYPE_QUALITY;
  wcscpy_s(logfont.lfFaceName, L"Microsoft YaHei UI");
  return CreateFontIndirectW(&logfont);
}

[[nodiscard]] std::wstring read_control_text(HWND control) {
  if (control == nullptr) {
    return {};
  }
  const int length = GetWindowTextLengthW(control);
  if (length <= 0) {
    return {};
  }
  std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
  const int copied = GetWindowTextW(control, text.data(), length + 1);
  text.resize(copied > 0 ? static_cast<std::size_t>(copied) : 0);
  return text;
}

[[nodiscard]] std::wstring describe_problems(const std::vector<core::RosterProblem>& problems) {
  std::wstring message;
  const std::size_t shown = std::min<std::size_t>(problems.size(), 5);
  for (std::size_t i = 0; i < shown; ++i) {
    if (i > 0) message += L"\n";
    message += L"第 " + std::to_wstring(problems[i].line) + L" 条：" +
               platform::widen(problems[i].message);
  }
  if (problems.size() > shown) {
    message += L"\n… 另有 " + std::to_wstring(problems.size() - shown) + L" 处问题";
  }
  return message;
}

}  // namespace

struct SettingsWindow::Impl {
  Impl(HINSTANCE instance_handle, core::Roster roster_value, core::AppConfig config_value,
       Callbacks callback_set, HICON icon_handle, std::wstring dir)
      : instance(instance_handle),
        roster(std::move(roster_value)),
        config(std::move(config_value)),
        callbacks(std::move(callback_set)),
        icon(icon_handle),
        data_dir(std::move(dir)),
        update_client(std::make_unique<platform::UpdateClient>()) {}

  ~Impl() {
    if (hwnd != nullptr) {
      DestroyWindow(hwnd);
      hwnd = nullptr;
    }
    release_gdi();
  }

  // ---------------------------------------------------------------------
  // 窗口过程
  // ---------------------------------------------------------------------
  static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
      self = reinterpret_cast<Impl*>(create->lpCreateParams);
      SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
      if (self != nullptr) {
        self->hwnd = window;
      }
    }
    if (self != nullptr) {
      return self->handle_message(message, wparam, lparam);
    }
    return DefWindowProcW(window, message, wparam, lparam);
  }

  [[nodiscard]] bool create() {
    bg_brush = CreateSolidBrush(RGB(0xF4, 0xF7, 0xFB));
    white_brush = CreateSolidBrush(RGB(0xFF, 0xFF, 0xFF));
    if (bg_brush == nullptr || white_brush == nullptr) {
      return false;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &Impl::window_proc;
    wc.hInstance = instance;
    wc.hIcon = icon;
    wc.hIconSm = icon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = bg_brush;
    wc.lpszClassName = platform::kSettingsWindowClass;
    RegisterClassExW(&wc);

    hwnd = CreateWindowExW(WS_EX_APPWINDOW, platform::kSettingsWindowClass, L"ClassWheel 设置",
                           kWindowStyle, CW_USEDEFAULT, CW_USEDEFAULT, 800, 720, nullptr, nullptr,
                           instance, this);
    if (hwnd == nullptr) {
      platform::log_error("SettingsWindow: CreateWindowExW 失败");
      return false;
    }

    dpi = platform::dpi_scale_for_window(hwnd);
    ui_scale = compute_scale(dpi);
    place_window(true);
    create_controls();
    relayout_controls();
    load_initial_data();
    return true;
  }

  void destroy() {
    if (hwnd != nullptr) {
      DestroyWindow(hwnd);
      hwnd = nullptr;
    }
  }

  void release_gdi() {
    if (ui_font != nullptr) { DeleteObject(ui_font); ui_font = nullptr; }
    if (small_font != nullptr) { DeleteObject(small_font); small_font = nullptr; }
    if (bg_brush != nullptr) { DeleteObject(bg_brush); bg_brush = nullptr; }
    if (white_brush != nullptr) { DeleteObject(white_brush); white_brush = nullptr; }
  }

  [[nodiscard]] double compute_scale(double dpi_value) const {
    RECT work{0, 0, 1920, 1080};
    const HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (monitor != nullptr && GetMonitorInfoW(monitor, &info)) {
      work = info.rcWork;
    } else {
      SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    }
    const double width_fit = static_cast<double>(work.right - work.left - 60) / kLogicalWidth;
    const double height_fit = static_cast<double>(work.bottom - work.top - 60) / kLogicalHeight;
    return std::clamp(std::min({dpi_value, width_fit, height_fit}), 0.70, 3.0);
  }

  void place_window(bool center) {
    RECT current{};
    GetWindowRect(hwnd, &current);
    const int client_width = static_cast<int>(std::lround(kLogicalWidth * ui_scale));
    const int client_height = static_cast<int>(std::lround(kLogicalHeight * ui_scale));
    RECT outer{0, 0, client_width, client_height};
    AdjustWindowRectEx(&outer, kWindowStyle, FALSE, WS_EX_APPWINDOW);
    int x = current.left;
    int y = current.top;
    if (center) {
      RECT work{0, 0, 1920, 1080};
      SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
      x = work.left + ((work.right - work.left) - (outer.right - outer.left)) / 2;
      y = work.top + ((work.bottom - work.top) - (outer.bottom - outer.top)) / 2;
    }
    SetWindowPos(hwnd, nullptr, x, y, outer.right - outer.left, outer.bottom - outer.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    RECT client{};
    GetClientRect(hwnd, &client);
    width_px = client.right - client.left;
    height_px = client.bottom - client.top;
    // 以实际客户区为基准微调（边框取整可能造成 1px 误差）。
    ui_scale = static_cast<double>(width_px) / kLogicalWidth;
  }

  [[nodiscard]] HWND make_control(const wchar_t* class_name, const wchar_t* text, DWORD style,
                                  DWORD ex_style, int id, int logical_x, int logical_y,
                                  int logical_w, int logical_h) {
    HWND control = CreateWindowExW(ex_style, class_name, text, WS_CHILD | WS_VISIBLE | style,
                                   logical_x, logical_y, logical_w, logical_h, hwnd,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance,
                                   nullptr);
    if (control != nullptr) {
      controls_.push_back(control);
    }
    return control;
  }

  void create_controls() {
    list_ = make_control(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                                              LVS_NOSORTHEADER,
                         WS_EX_CLIENTEDGE, kListId, 28, 132, 704, 178);
    edit_id_ = make_control(L"EDIT", L"", ES_AUTOHSCROLL | ES_LEFT, WS_EX_CLIENTEDGE, kEditId, 28, 318,
                            150, 30);
    edit_name_ = make_control(L"EDIT", L"", ES_AUTOHSCROLL | ES_LEFT, WS_EX_CLIENTEDGE, kEditName, 186,
                              318, 196, 30);
    edit_weight_ = make_control(L"EDIT", L"", ES_AUTOHSCROLL | ES_LEFT, WS_EX_CLIENTEDGE, kEditWeight,
                                390, 318, 96, 30);
    btn_add_ = make_control(L"BUTTON", L"添加", BS_PUSHBUTTON | WS_TABSTOP, 0, kBtnAdd, 496, 318, 82, 30);
    btn_update_ = make_control(L"BUTTON", L"应用到所选", BS_PUSHBUTTON | WS_TABSTOP, 0, kBtnUpdate,
                               586, 318, 146, 30);
    btn_delete_ = make_control(L"BUTTON", L"删除所选", BS_PUSHBUTTON | WS_TABSTOP, 0, kBtnDelete, 28,
                               358, 104, 30);
    btn_open_folder_ = make_control(L"BUTTON", L"打开数据文件夹", BS_PUSHBUTTON | WS_TABSTOP, 0,
                                    kBtnOpenFolder, 140, 358, 146, 30);
    lbl_tips_ = make_control(L"STATIC", L"提示：权重越大，被抽中的概率越高。", SS_LEFT, 0, kLblTips,
                             298, 358, 400, 30);

    // 大小调节行：滑块 40%–100%（100% = 原始完整尺寸，默认 50%）。
    lbl_scale_title_ = make_control(L"STATIC", L"悬浮球与圆盘大小", SS_LEFT | SS_CENTERIMAGE, 0,
                                    kLblScaleTitle, 28, 432, 160, 32);
    slider_scale_ = make_control(L"msctls_trackbar32", L"", TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP,
                                 0, kSliderScale, 196, 432, 424, 32);
    lbl_scale_value_ = make_control(L"STATIC", L"50%", SS_RIGHT | SS_CENTERIMAGE, 0, kLblScaleValue,
                                    630, 432, 102, 32);
    for (int i = 0; i < static_cast<int>(core::AppConfig::kPaletteCount); ++i) {
      color_buttons_[static_cast<std::size_t>(i)] = make_control(
          L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 0, kColorBase + i, 28 + i * 56, 474, 46, 36);
    }
    btn_reset_colors_ = make_control(L"BUTTON", L"恢复默认颜色", BS_PUSHBUTTON | WS_TABSTOP, 0,
                                     kBtnResetColors, 366, 474, 132, 36);
    lbl_widths_ = make_control(L"STATIC", L"线条粗细：细 / 中 / 粗", SS_LEFT, 0,
                               kLblWidths, 510, 474, 240, 36);

    chk_autostart_ = make_control(L"BUTTON", L"登录 Windows 时自动启动 ClassWheel",
                                  BS_AUTOCHECKBOX | WS_TABSTOP, 0, kChkAutoStart, 28, 552, 290, 26);
    chk_confirm_ = make_control(L"BUTTON", L"执行「一键下课」前先确认（推荐）",
                                BS_AUTOCHECKBOX | WS_TABSTOP, 0, kChkConfirm, 330, 552, 402, 26);

    lbl_update_source_ = make_control(
        L"STATIC", L"更新来源：github.com/Bai00904/Myclass/releases",
        SS_LEFT | SS_CENTERIMAGE, 0, kLblUpdateSource, 28, 586, 500, 30);
    btn_check_update_ = make_control(L"BUTTON", L"检查更新", BS_PUSHBUTTON | WS_TABSTOP, 0,
                                     kBtnCheckUpdate, 536, 586, 100, 30);
    lbl_version_ = make_control(L"STATIC", L"", SS_RIGHT, 0, kLblVersion, 644, 586, 88, 30);
    status_ = make_control(L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, 0, kStatus, 28, 626, 704, 24);

    if (list_ != nullptr) {
      ListView_SetExtendedListViewStyle(list_, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER |
                                                    LVS_EX_LABELTIP);
      ListView_SetBkColor(list_, RGB(255, 255, 255));
      ListView_SetTextBkColor(list_, RGB(255, 255, 255));
      ListView_SetTextColor(list_, RGB(15, 23, 42));

      const wchar_t* headers[] = {L"编号", L"姓名", L"权重"};
      for (int i = 0; i < 3; ++i) {
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT | LVCF_SUBITEM | LVCF_FMT;
        column.fmt = LVCFMT_LEFT;
        column.iSubItem = i;
        column.pszText = const_cast<wchar_t*>(headers[i]);
        ListView_InsertColumn(list_, i, &column);
      }
    }
    if (edit_id_ != nullptr) {
      SendMessageW(edit_id_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"编号"));
      SendMessageW(edit_name_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"姓名"));
      SendMessageW(edit_weight_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"权重"));
    }
    if (slider_scale_ != nullptr) {
      SendMessageW(slider_scale_, TBM_SETRANGE, TRUE, MAKELPARAM(40, 100));
      SendMessageW(slider_scale_, TBM_SETTICFREQ, 10, 0);
      SendMessageW(slider_scale_, TBM_SETPAGESIZE, 0, 5);
      SendMessageW(slider_scale_, TBM_SETLINESIZE, 0, 5);
    }
  }

  [[nodiscard]] int px(float logical) const {
    return static_cast<int>(std::lround(logical * ui_scale));
  }

  void apply_fonts() {
    const float scale = static_cast<float>(ui_scale);
    HFONT new_ui = make_ui_font(13.4f * scale, false);
    HFONT new_small = make_ui_font(11.6f * scale, false);
    if (new_ui == nullptr || new_small == nullptr) {
      if (new_ui != nullptr) DeleteObject(new_ui);
      if (new_small != nullptr) DeleteObject(new_small);
      return;
    }
    for (HWND control : controls_) {
      const bool use_small_font = control == lbl_tips_ || control == lbl_widths_ ||
                                  control == lbl_version_ || control == lbl_update_source_ ||
                                  control == lbl_scale_title_ || control == lbl_scale_value_ ||
                                  control == status_;
      SendMessageW(control, WM_SETFONT,
                   reinterpret_cast<WPARAM>(use_small_font ? new_small : new_ui), TRUE);
    }
    if (ui_font != nullptr) DeleteObject(ui_font);
    if (small_font != nullptr) DeleteObject(small_font);
    ui_font = new_ui;
    small_font = new_small;
  }

  void relayout_controls() {
    const auto move = [&](HWND control, int x, int y, int w, int h) {
      if (control != nullptr) {
        MoveWindow(control, px(static_cast<float>(x)), px(static_cast<float>(y)),
                   px(static_cast<float>(w)), px(static_cast<float>(h)), FALSE);
      }
    };
    apply_fonts();

    move(list_, 28, 132, 704, 178);
    if (list_ != nullptr) {
      // 预留垂直滚动条宽度：列宽合计 650 逻辑像素 < 704 - 17，避免出现水平滚动条。
      ListView_SetColumnWidth(list_, 0, px(160.0f));
      ListView_SetColumnWidth(list_, 1, px(320.0f));
      ListView_SetColumnWidth(list_, 2, px(170.0f));
    }
    move(edit_id_, 28, 318, 150, 30);
    move(edit_name_, 186, 318, 196, 30);
    move(edit_weight_, 390, 318, 96, 30);
    move(btn_add_, 496, 318, 82, 30);
    move(btn_update_, 586, 318, 146, 30);
    move(btn_delete_, 28, 358, 104, 30);
    move(btn_open_folder_, 140, 358, 146, 30);
    move(lbl_tips_, 298, 358, 400, 30);
    move(lbl_scale_title_, 28, 432, 160, 32);
    move(slider_scale_, 196, 432, 424, 32);
    move(lbl_scale_value_, 630, 432, 102, 32);
    for (int i = 0; i < static_cast<int>(core::AppConfig::kPaletteCount); ++i) {
      move(color_buttons_[static_cast<std::size_t>(i)], 28 + i * 56, 474, 46, 36);
    }
    move(btn_reset_colors_, 366, 474, 132, 36);
    move(lbl_widths_, 510, 474, 240, 36);
    move(chk_autostart_, 28, 552, 290, 26);
    move(chk_confirm_, 330, 552, 402, 26);
    move(lbl_update_source_, 28, 586, 500, 30);
    move(btn_check_update_, 536, 586, 100, 30);
    move(lbl_version_, 644, 586, 88, 30);
    move(status_, 28, 626, 704, 24);

    if (lbl_version_ != nullptr) {
      const std::wstring version = L"v" + platform::widen(core::kAppVersion);
      SetWindowTextW(lbl_version_, version.c_str());
    }
    InvalidateRect(hwnd, nullptr, TRUE);
  }

  void load_initial_data() {
    refresh_autostart_checkbox();
    Button_SetCheck(chk_confirm_, config.confirm_end_class ? BST_CHECKED : BST_UNCHECKED);
    if (slider_scale_ != nullptr) {
      SendMessageW(slider_scale_, TBM_SETPOS, TRUE,
                   static_cast<LPARAM>(std::lround(config.wheel_scale * 100.0)));
    }
    update_scale_value_label();
    refresh_list(-1);
    set_status(L"就绪。修改会立即保存。", false);
  }

  void refresh_autostart_checkbox() {
    if (chk_autostart_ != nullptr) {
      Button_SetCheck(chk_autostart_, platform::autostart_enabled() ? BST_CHECKED : BST_UNCHECKED);
    }
  }

  // ---------------------------------------------------------------------
  // 通用 UI 辅助
  // ---------------------------------------------------------------------
  void set_status(std::wstring text, bool error) {
    status_text = std::move(text);
    status_is_error = error;
    if (status_ != nullptr) {
      SetWindowTextW(status_, status_text.c_str());
      InvalidateRect(status_, nullptr, TRUE);
    }
  }

  void show_error(const std::wstring& text) {
    MessageBoxW(hwnd, text.c_str(), L"ClassWheel 设置", MB_OK | MB_ICONWARNING);
  }

  void hide_to_tray() {
    ShowWindow(hwnd, SW_HIDE);
  }

  void show_and_focus() {
    refresh_autostart_checkbox();
    ShowWindow(hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd);
    if (GetForegroundWindow() != hwnd) {
      SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
      SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
      SetForegroundWindow(hwnd);
    }
    if (list_ != nullptr) {
      SetFocus(list_);
    }
  }

  // ---------------------------------------------------------------------
  // 名单编辑
  // ---------------------------------------------------------------------
  void clear_inputs() {
    if (edit_id_ != nullptr) SetWindowTextW(edit_id_, L"");
    if (edit_name_ != nullptr) SetWindowTextW(edit_name_, L"");
    if (edit_weight_ != nullptr) SetWindowTextW(edit_weight_, L"");
  }

  void populate_fields(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= roster.size()) {
      return;
    }
    const core::Student& student = roster.students()[static_cast<std::size_t>(index)];
    const std::wstring id = platform::widen(student.id);
    const std::wstring name = platform::widen(student.name);
    const std::wstring weight = format_weight(student.weight);
    SetWindowTextW(edit_id_, id.c_str());
    SetWindowTextW(edit_name_, name.c_str());
    SetWindowTextW(edit_weight_, weight.c_str());
  }

  [[nodiscard]] int selected_index() const {
    if (list_ == nullptr) {
      return -1;
    }
    const int index = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
    if (index < 0 || static_cast<std::size_t>(index) >= roster.size()) {
      return -1;
    }
    return index;
  }

  void refresh_list(int select_index) {
    if (list_ == nullptr) {
      return;
    }
    suppress_list_events = true;
    ListView_DeleteAllItems(list_);
    for (std::size_t i = 0; i < roster.size(); ++i) {
      const core::Student& student = roster.students()[i];
      std::wstring id = platform::widen(student.id);
      std::wstring name = platform::widen(student.name);
      std::wstring weight = format_weight(student.weight);
      LVITEMW item{};
      item.mask = LVIF_TEXT;
      item.iItem = static_cast<int>(i);
      item.pszText = id.data();
      const int row = ListView_InsertItem(list_, &item);
      if (row >= 0) {
        ListView_SetItemText(list_, row, 1, name.data());
        ListView_SetItemText(list_, row, 2, weight.data());
      }
    }
    if (select_index >= 0 && static_cast<std::size_t>(select_index) < roster.size()) {
      ListView_SetItemState(list_, select_index, LVIS_SELECTED | LVIS_FOCUSED,
                            LVIS_SELECTED | LVIS_FOCUSED);
      ListView_EnsureVisible(list_, select_index, FALSE);
    }
    suppress_list_events = false;
    if (select_index >= 0 && static_cast<std::size_t>(select_index) < roster.size()) {
      populate_fields(select_index);
    } else {
      clear_inputs();
    }
  }

  [[nodiscard]] bool read_inputs(core::Student& out, std::wstring& error) const {
    const std::wstring id = platform::trim_ws(read_control_text(edit_id_));
    const std::wstring name = platform::trim_ws(read_control_text(edit_name_));
    const std::wstring weight_text = platform::trim_ws(read_control_text(edit_weight_));
    if (id.empty()) {
      error = L"请填写编号。";
      return false;
    }
    if (name.empty()) {
      error = L"请填写姓名。";
      return false;
    }
    const auto weight = core::parse_weight(platform::narrow(weight_text));
    if (!weight) {
      error = L"权重无效：" + platform::widen(weight.error()) + L"。示例：1、1.5";
      return false;
    }
    out.id = platform::narrow(id);
    out.name = platform::narrow(name);
    out.weight = *weight;
    return true;
  }

  bool commit_roster(std::vector<core::Student> students, int select_index) {
    auto result = core::Roster::from_students(std::move(students));
    if (!result) {
      show_error(L"名单无效：\n" + describe_problems(result.error()));
      return false;
    }
    std::wstring error;
    if (callbacks.apply_roster && !callbacks.apply_roster(*result, error)) {
      show_error(L"保存名单失败：\n" + error);
      return false;
    }
    roster = std::move(*result);
    refresh_list(select_index);
    return true;
  }

  void on_add() {
    core::Student student;
    std::wstring error;
    if (!read_inputs(student, error)) {
      show_error(error);
      return;
    }
    std::vector<core::Student> students = roster.students();
    students.push_back(student);
    if (commit_roster(std::move(students), -1)) {
      set_status(L"已添加：" + platform::widen(student.id) + L" " + platform::widen(student.name), false);
      clear_inputs();
    }
  }

  void on_update() {
    const int index = selected_index();
    if (index < 0) {
      show_error(L"请先在列表中选中要修改的学生。");
      return;
    }
    core::Student student;
    std::wstring error;
    if (!read_inputs(student, error)) {
      show_error(error);
      return;
    }
    std::vector<core::Student> students = roster.students();
    students[static_cast<std::size_t>(index)] = student;
    if (commit_roster(std::move(students), index)) {
      set_status(L"已更新第 " + std::to_wstring(index + 1) + L" 条记录：" + platform::widen(student.name), false);
    }
  }

  void on_delete() {
    const int index = selected_index();
    if (index < 0) {
      show_error(L"请先在列表中选中要删除的学生。");
      return;
    }
    const core::Student removed = roster.students()[static_cast<std::size_t>(index)];
    std::vector<core::Student> students = roster.students();
    students.erase(students.begin() + index);
    if (commit_roster(std::move(students), -1)) {
      set_status(L"已删除：" + platform::widen(removed.id) + L" " + platform::widen(removed.name), false);
    }
  }

  void on_open_folder() {
    if (data_dir.empty()) {
      return;
    }
    const HINSTANCE result = ShellExecuteW(hwnd, L"open", data_dir.c_str(), nullptr, nullptr,
                                           SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
      show_error(L"无法打开数据文件夹：" + data_dir);
    }
  }

  // ---------------------------------------------------------------------
  // 配置编辑
  // ---------------------------------------------------------------------
  bool commit_config(core::AppConfig next) {
    std::wstring error;
    if (callbacks.apply_config && !callbacks.apply_config(next, error)) {
      show_error(L"保存设置失败：\n" + error);
      return false;
    }
    config = std::move(next);
    return true;
  }

  void redraw_color_buttons() {
    for (HWND button : color_buttons_) {
      if (button != nullptr) {
        InvalidateRect(button, nullptr, TRUE);
      }
    }
  }

  void on_color_click(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= core::AppConfig::kPaletteCount) {
      return;
    }
    const std::uint32_t rgb = config.palette[static_cast<std::size_t>(index)];
    CHOOSECOLORW choice{};
    choice.lStructSize = sizeof(choice);
    choice.hwndOwner = hwnd;
    choice.rgbResult = RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
    choice.lpCustColors = custom_colors_.data();
    choice.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&choice)) {
      return;
    }
    const std::uint32_t picked = (static_cast<std::uint32_t>(GetRValue(choice.rgbResult)) << 16) |
                                 (static_cast<std::uint32_t>(GetGValue(choice.rgbResult)) << 8) |
                                 static_cast<std::uint32_t>(GetBValue(choice.rgbResult));
    core::AppConfig next = config;
    next.palette[static_cast<std::size_t>(index)] = picked;
    if (commit_config(next)) {
      redraw_color_buttons();
      char hex[16]{};
      std::snprintf(hex, sizeof(hex), "#%06X", picked);
      set_status(L"已更新调色盘颜色 " + std::to_wstring(index + 1) + L"：" + platform::widen(hex), false);
    }
  }

  void on_reset_colors() {
    core::AppConfig next = config;
    next.palette = core::default_config().palette;
    if (commit_config(next)) {
      redraw_color_buttons();
      set_status(L"调色盘已恢复为默认六色。", false);
    }
  }

  void update_scale_value_label() {
    if (lbl_scale_value_ == nullptr) {
      return;
    }
    const int percent = static_cast<int>(std::lround(config.wheel_scale * 100.0));
    const std::wstring text = std::to_wstring(percent) + L"%";
    SetWindowTextW(lbl_scale_value_, text.c_str());
  }

  void on_scale_slider_changed() {
    if (slider_scale_ == nullptr) {
      return;
    }
    const int position = static_cast<int>(SendMessageW(slider_scale_, TBM_GETPOS, 0, 0));
    const int percent = std::clamp(position, 40, 100);
    const double new_scale = static_cast<double>(percent) / 100.0;
    if (std::abs(new_scale - config.wheel_scale) < 1e-6) {
      update_scale_value_label();
      return;
    }
    core::AppConfig next = config;
    next.wheel_scale = new_scale;
    if (!commit_config(next)) {
      // 保存失败：滑块回到当前有效值
      SendMessageW(slider_scale_, TBM_SETPOS, TRUE,
                   static_cast<LPARAM>(std::lround(config.wheel_scale * 100.0)));
      update_scale_value_label();
      return;
    }
    update_scale_value_label();
    set_status(L"悬浮球与圆盘大小已调整为 " + std::to_wstring(percent) + L"%", false);
  }

  void on_confirm_toggled() {
    core::AppConfig next = config;
    next.confirm_end_class = Button_GetCheck(chk_confirm_) == BST_CHECKED;
    if (!commit_config(next)) {
      Button_SetCheck(chk_confirm_, config.confirm_end_class ? BST_CHECKED : BST_UNCHECKED);
    }
  }

  void on_autostart_toggled() {
    const bool wanted = Button_GetCheck(chk_autostart_) == BST_CHECKED;
    if (const auto error = platform::set_autostart_enabled(wanted)) {
      Button_SetCheck(chk_autostart_, wanted ? BST_UNCHECKED : BST_CHECKED);
      set_status(L"设置开机自启动失败", true);
      show_error(*error);
      return;
    }
    set_status(wanted ? L"已开启开机自启动（仅当前用户）。" : L"已关闭开机自启动。", false);
  }

  void on_check_update() {
    // 更新来源固定为 Bai00904/Myclass 的 Releases（界面不提供可编辑地址，只保留本按钮）。
    if (update_client == nullptr || update_client->busy()) {
      return;
    }
    Button_Enable(btn_check_update_, FALSE);
    set_status(L"正在检查更新…", false);
    update_client->check_async(hwnd, kUpdateMessage, platform::kLatestReleaseApiUrl);
  }

  void on_update_result() {
    Button_Enable(btn_check_update_, TRUE);
    if (update_client == nullptr) {
      return;
    }
    auto outcome = update_client->take_outcome();
    if (!outcome) {
      return;
    }
    const std::wstring current_text = platform::widen(core::kAppVersion);
    const bool visible = IsWindowVisible(hwnd) != FALSE;
    switch (outcome->status) {
      case platform::UpdateCheckOutcome::Status::success: {
        const auto current = core::parse_version(core::kAppVersion);
        const auto verdict = core::compare_release(current ? *current : core::Version{},
                                                   outcome->release);
        const std::wstring tag = platform::widen(outcome->release.tag_name);
        if (verdict == core::UpdateVerdict::newer) {
          set_status(L"发现新版本 " + tag + L"（当前 v" + current_text + L"）", false);
          if (visible) {
            const int answer = MessageBoxW(
                hwnd,
                (L"发现新版本 " + tag + L"！\n当前版本：v" + current_text +
                 L"\n\n是否打开项目 Releases 页面？\n" + platform::kProjectReleasesUrl).c_str(),
                L"检查更新", MB_YESNO | MB_ICONINFORMATION);
            if (answer == IDYES) {
              ShellExecuteW(hwnd, L"open", platform::kProjectReleasesUrl, nullptr, nullptr,
                            SW_SHOWNORMAL);
            }
          }
        } else if (verdict == core::UpdateVerdict::up_to_date) {
          set_status(L"已是最新版本（v" + current_text + L"）。", false);
          if (visible) {
            MessageBoxW(hwnd, (L"当前已是最新版本（v" + current_text + L"）。").c_str(),
                        L"检查更新", MB_OK | MB_ICONINFORMATION);
          }
        } else if (verdict == core::UpdateVerdict::remote_older) {
          set_status(L"远端版本 " + tag + L" 低于当前版本 v" + current_text + L"。", false);
          if (visible) {
            MessageBoxW(hwnd,
                        (L"最新 Release 为 " + tag + L"，不高于当前版本 v" + current_text + L"。").c_str(),
                        L"检查更新", MB_OK | MB_ICONINFORMATION);
          }
        } else {
          set_status(L"无法识别远端版本号：" + tag, true);
          if (visible) {
            show_error(L"无法识别远端版本号：" + tag);
          }
        }
        platform::log_info("update check succeeded: " + outcome->release.tag_name);
        break;
      }
      default: {
        set_status(L"检查更新失败：" + outcome->detail, true);
        if (visible) {
          show_error(L"检查更新失败：\n" + outcome->detail + L"\n\n可稍后重试，或手动打开 Releases 页面：\n" +
                     platform::kProjectReleasesUrl);
        }
        platform::log_warn("update check failed: " + platform::narrow(outcome->detail));
        break;
      }
    }
  }

  bool save_preview(const std::wstring& path) {
    if (hwnd == nullptr) {
      return false;
    }
    RECT rect{};
    GetWindowRect(hwnd, &rect);
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0) {
      return false;
    }
    LayeredCanvas canvas;
    if (!canvas.resize(width, height)) {
      return false;
    }
    (void)canvas.begin_frame();
    const BOOL printed = PrintWindow(hwnd, canvas.memory_dc(), PW_RENDERFULLCONTENT);
    if (!printed) {
      platform::log_warn("PrintWindow(settings) failed: " +
                         platform::narrow(platform::last_error_text(GetLastError())));
      return false;
    }
    // GDI 绘制不会写 alpha 字节；强制不透明，PNG 才能在常规查看器里正常预览。
    canvas.fill_alpha(255);
    return canvas.save_png(path);
  }

  // ---------------------------------------------------------------------
  // 绘制
  // ---------------------------------------------------------------------
  void paint(HDC hdc) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    const float s = static_cast<float>(ui_scale);
    const float w = static_cast<float>(width_px);
    const float h = static_cast<float>(height_px);

    Gdiplus::SolidBrush background(argb(255, theme::kSettingsBackground));
    g.FillRectangle(&background, 0.0f, 0.0f, w, h);

    // 顶部渐变标题带
    const float header_h = std::round(92.0f * s);
    {
      Gdiplus::LinearGradientBrush gradient(
          Gdiplus::PointF(0.0f, 0.0f), Gdiplus::PointF(w, header_h), argb(255, 0x1D6FF2),
          argb(255, 0x0B49BA));
      g.FillRectangle(&gradient, 0.0f, 0.0f, w, header_h);
      const Gdiplus::GraphicsState saved = g.Save();
      g.SetClip(Gdiplus::RectF(0.0f, 0.0f, w, header_h));
      Gdiplus::SolidBrush decor1(argb(22, 0xFFFFFF));
      g.FillEllipse(&decor1, w - 150.0f * s, -92.0f * s, 250.0f * s, 250.0f * s);
      Gdiplus::SolidBrush decor2(argb(14, 0xFFFFFF));
      g.FillEllipse(&decor2, w - 390.0f * s, -24.0f * s, 180.0f * s, 180.0f * s);
      g.Restore(saved);
    }
    draw_text(g, L"ClassWheel", Gdiplus::RectF(28.0f * s, 16.0f * s, 420.0f * s, 40.0f * s),
              27.5f * s, Gdiplus::FontStyleBold, Gdiplus::Color(255, 255, 255, 255),
              Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter);
    draw_text(g, L"课堂悬浮轮盘 · 设置", Gdiplus::RectF(30.0f * s, 56.0f * s, 420.0f * s, 24.0f * s),
              12.5f * s, Gdiplus::FontStyleRegular, Gdiplus::Color(215, 255, 255, 255),
              Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter);
    draw_text(g, L"v" + platform::widen(core::kAppVersion),
              Gdiplus::RectF(w - 140.0f * s, 30.0f * s, 112.0f * s, 30.0f * s), 12.0f * s,
              Gdiplus::FontStyleRegular, Gdiplus::Color(190, 255, 255, 255),
              Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);

    const auto section = [&](float y, const wchar_t* title, const wchar_t* hint) {
      Gdiplus::Pen accent(argb(255, theme::kAccent), 3.0f * s);
      accent.SetStartCap(Gdiplus::LineCapRound);
      accent.SetEndCap(Gdiplus::LineCapRound);
      g.DrawLine(&accent, 29.5f * s, (y + 5.0f) * s, 29.5f * s, (y + 17.0f) * s);
      draw_text(g, title, Gdiplus::RectF(40.0f * s, y * s, 300.0f * s, 22.0f * s), 14.6f * s,
                Gdiplus::FontStyleBold, argb(255, 0x0F172A), Gdiplus::StringAlignmentNear,
                Gdiplus::StringAlignmentCenter);
      if (hint != nullptr) {
        draw_text(g, hint, Gdiplus::RectF(w - 28.0f * s - 420.0f * s, y * s, 420.0f * s, 22.0f * s),
                  11.4f * s, Gdiplus::FontStyleRegular, argb(255, 0x64748B),
                  Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
      }
    };
    section(102.0f, L"抽取名单", L"编号 / 姓名 / 权重（权重越大越容易被抽中）");
    Gdiplus::Pen divider(argb(255, 0xE4EAF2), 1.0f * s);
    g.DrawLine(&divider, 28.0f * s, 398.0f * s, w - 28.0f * s, 398.0f * s);
    section(404.0f, L"外观与调色盘", L"拖动滑块调整轮盘大小；点击色块修改六色");
    g.DrawLine(&divider, 28.0f * s, 520.0f * s, w - 28.0f * s, 520.0f * s);
    section(524.0f, L"启动与更新", nullptr);

    draw_text(g, L"ClassWheel v" + platform::widen(core::kAppVersion) +
                      L" · MIT License · 所有数据仅保存在本机",
              Gdiplus::RectF(0.0f, 702.0f * s, w, 26.0f * s), 10.6f * s,
              Gdiplus::FontStyleRegular, argb(255, 0x94A3B8), Gdiplus::StringAlignmentCenter,
              Gdiplus::StringAlignmentCenter);
  }

  void draw_color_button(const DRAWITEMSTRUCT* item) {
    if (item == nullptr) {
      return;
    }
    const int id = static_cast<int>(item->CtlID);
    const int index = id - kColorBase;
    if (index < 0 || static_cast<std::size_t>(index) >= core::AppConfig::kPaletteCount) {
      return;
    }
    const HWND button = GetDlgItem(hwnd, id);
    RECT rect{};
    GetClientRect(button, &rect);
    Gdiplus::Graphics g(item->hDC);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::SolidBrush background(argb(255, theme::kSettingsBackground));
    g.FillRectangle(&background, 0.0f, 0.0f, static_cast<float>(rect.right),
                    static_cast<float>(rect.bottom));
    const float inset = 4.0f * static_cast<float>(ui_scale);
    const Gdiplus::RectF swatch(inset, inset,
                                static_cast<float>(rect.right - rect.left) - inset * 2.0f,
                                static_cast<float>(rect.bottom - rect.top) - inset * 2.0f);
    Gdiplus::GraphicsPath path;
    build_rounded_rect_path(path, swatch, 8.0f * static_cast<float>(ui_scale));
    Gdiplus::SolidBrush fill(argb(255, config.palette[static_cast<std::size_t>(index)]));
    g.FillPath(&fill, &path);
    const bool focused = (item->itemState & ODS_FOCUS) != 0;
    const bool selected = (item->itemState & ODS_SELECTED) != 0;
    Gdiplus::Pen border(focused ? argb(255, 0x2563EB)
                                : (selected ? argb(255, 0x60A5FA) : argb(255, 0xCBD5E1)),
                        1.4f * static_cast<float>(ui_scale));
    g.DrawPath(&border, &path);
  }

  // ---------------------------------------------------------------------
  // 消息分派
  // ---------------------------------------------------------------------
  LRESULT handle_message(UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
      case WM_CLOSE:
        hide_to_tray();
        return 0;
      case WM_SYSCOMMAND:
        if ((wparam & 0xFFF0) == SC_MINIMIZE) {
          hide_to_tray();
          return 0;
        }
        break;
      case WM_SIZE:
        if (wparam == SIZE_MINIMIZED) {
          hide_to_tray();
          return 0;
        }
        break;
      case WM_SHOWWINDOW:
        if (wparam == TRUE) {
          refresh_autostart_checkbox();
        }
        break;
      case WM_ERASEBKGND:
        return 1;
      case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(hwnd, &paint);
        paint_client(dc);
        EndPaint(hwnd, &paint);
        return 0;
      }
      case WM_CTLCOLORSTATIC: {
        const HDC dc = reinterpret_cast<HDC>(wparam);
        const HWND control = reinterpret_cast<HWND>(lparam);
        SetBkMode(dc, TRANSPARENT);
        if (control == status_) {
          SetTextColor(dc, status_is_error ? RGB(220, 38, 38) : RGB(71, 85, 105));
        } else {
          SetTextColor(dc, RGB(100, 116, 139));
        }
        return reinterpret_cast<LRESULT>(bg_brush);
      }
      case WM_CTLCOLORBTN: {
        const HDC dc = reinterpret_cast<HDC>(wparam);
        SetBkColor(dc, RGB(0xF4, 0xF7, 0xFB));
        return reinterpret_cast<LRESULT>(bg_brush);
      }
      case WM_CTLCOLOREDIT: {
        const HDC dc = reinterpret_cast<HDC>(wparam);
        SetTextColor(dc, RGB(15, 23, 42));
        SetBkColor(dc, RGB(255, 255, 255));
        return reinterpret_cast<LRESULT>(white_brush);
      }
      case WM_HSCROLL:
        if (slider_scale_ != nullptr && reinterpret_cast<HWND>(lparam) == slider_scale_) {
          on_scale_slider_changed();
          return 0;
        }
        break;
      case WM_COMMAND: {
        if (HIWORD(wparam) == BN_CLICKED) {
          const int id = LOWORD(wparam);
          if (id >= kColorBase && id < kColorBase + static_cast<int>(core::AppConfig::kPaletteCount)) {
            on_color_click(id - kColorBase);
            return 0;
          }
          switch (id) {
            case kBtnAdd: on_add(); return 0;
            case kBtnUpdate: on_update(); return 0;
            case kBtnDelete: on_delete(); return 0;
            case kBtnOpenFolder: on_open_folder(); return 0;
            case kBtnResetColors: on_reset_colors(); return 0;
            case kBtnCheckUpdate: on_check_update(); return 0;
            case kChkAutoStart: on_autostart_toggled(); return 0;
            case kChkConfirm: on_confirm_toggled(); return 0;
            default: break;
          }
        }
        break;
      }
      case WM_NOTIFY: {
        const auto* header = reinterpret_cast<const NMHDR*>(lparam);
        if (header != nullptr && header->idFrom == kListId && header->code == LVN_ITEMCHANGED) {
          const auto* changed = reinterpret_cast<const NMLISTVIEW*>(lparam);
          if (!suppress_list_events && changed != nullptr &&
              (changed->uChanged & LVIF_STATE) != 0 &&
              (changed->uNewState & LVIS_SELECTED) != 0 &&
              (changed->uOldState & LVIS_SELECTED) == 0) {
            if (changed->iItem >= 0 &&
                static_cast<std::size_t>(changed->iItem) < roster.size()) {
              populate_fields(changed->iItem);
            }
          }
        }
        break;
      }
      case WM_DRAWITEM: {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(lparam);
        if (item != nullptr && item->CtlID >= kColorBase &&
            item->CtlID < kColorBase + static_cast<UINT>(core::AppConfig::kPaletteCount)) {
          draw_color_button(item);
          return TRUE;
        }
        break;
      }
      case WM_DPICHANGED: {
        const WORD new_dpi = HIWORD(wparam);
        const double new_scale = compute_scale(static_cast<double>(new_dpi) / 96.0);
        if (std::abs(new_scale - ui_scale) < 0.001) {
          break;
        }
        RECT suggested{};
        if (lparam != 0) {
          suggested = *reinterpret_cast<const RECT*>(lparam);
          SetWindowPos(hwnd, nullptr, suggested.left, suggested.top, 0, 0,
                       SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE);
        }
        ui_scale = new_scale;
        RECT outer{0, 0, static_cast<int>(std::lround(kLogicalWidth * ui_scale)),
                   static_cast<int>(std::lround(kLogicalHeight * ui_scale))};
        AdjustWindowRectEx(&outer, kWindowStyle, FALSE, WS_EX_APPWINDOW);
        SetWindowPos(hwnd, nullptr, 0, 0, outer.right - outer.left, outer.bottom - outer.top,
                     SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
        RECT client{};
        GetClientRect(hwnd, &client);
        width_px = client.right - client.left;
        height_px = client.bottom - client.top;
        relayout_controls();
        return 0;
      }
      case WM_DESTROY:
        if (update_client != nullptr) {
          update_client.reset();
        }
        hwnd = nullptr;
        return 0;
      default:
        if (message == kUpdateMessage) {
          on_update_result();
          return 0;
        }
        break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
  }

  void paint_client(HDC hdc) { paint(hdc); }

  // ---------------------------------------------------------------------
  // 状态
  // ---------------------------------------------------------------------
  HINSTANCE instance = nullptr;
  HWND hwnd = nullptr;
  core::Roster roster;
  core::AppConfig config;
  Callbacks callbacks;
  HICON icon = nullptr;
  std::wstring data_dir;
  std::unique_ptr<platform::UpdateClient> update_client;

  std::vector<HWND> controls_;
  HWND list_ = nullptr;
  HWND edit_id_ = nullptr;
  HWND edit_name_ = nullptr;
  HWND edit_weight_ = nullptr;
  HWND btn_add_ = nullptr;
  HWND btn_update_ = nullptr;
  HWND btn_delete_ = nullptr;
  HWND btn_open_folder_ = nullptr;
  HWND btn_reset_colors_ = nullptr;
  HWND btn_check_update_ = nullptr;
  HWND chk_autostart_ = nullptr;
  HWND chk_confirm_ = nullptr;
  HWND lbl_update_source_ = nullptr;
  HWND lbl_tips_ = nullptr;
  HWND lbl_widths_ = nullptr;
  HWND lbl_version_ = nullptr;
  HWND status_ = nullptr;
  HWND slider_scale_ = nullptr;
  HWND lbl_scale_title_ = nullptr;
  HWND lbl_scale_value_ = nullptr;
  std::array<HWND, core::AppConfig::kPaletteCount> color_buttons_{};
  std::array<COLORREF, 16> custom_colors_{};

  HFONT ui_font = nullptr;
  HFONT small_font = nullptr;
  HBRUSH bg_brush = nullptr;
  HBRUSH white_brush = nullptr;
  double dpi = 1.0;
  double ui_scale = 1.0;
  int width_px = 0;
  int height_px = 0;
  bool suppress_list_events = false;
  std::wstring status_text;
  bool status_is_error = false;
};

// ---------------------------------------------------------------------------
// SettingsWindow 外观接口
// ---------------------------------------------------------------------------

SettingsWindow::SettingsWindow(HINSTANCE instance, core::Roster roster, core::AppConfig config,
                               Callbacks callbacks, HICON icon, std::wstring data_dir)
    : impl_(std::make_unique<Impl>(instance, std::move(roster), std::move(config),
                                   std::move(callbacks), icon, std::move(data_dir))) {}

SettingsWindow::~SettingsWindow() = default;

bool SettingsWindow::create() {
  return impl_->create();
}

void SettingsWindow::show_and_focus() {
  impl_->show_and_focus();
}

void SettingsWindow::hide() {
  if (impl_ && impl_->hwnd != nullptr) {
    impl_->hide_to_tray();
  }
}

void SettingsWindow::destroy() {
  if (impl_) {
    impl_->destroy();
  }
}

HWND SettingsWindow::hwnd() const noexcept {
  return impl_ ? impl_->hwnd : nullptr;
}

}  // namespace cw::ui

namespace cw::ui {

bool SettingsWindow::save_preview(const std::wstring& path) {
  return impl_ ? impl_->save_preview(path) : false;
}

}  // namespace cw::ui
