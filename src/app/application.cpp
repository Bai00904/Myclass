#include "app/application.h"

#include <objbase.h>
#include <commctrl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "core/annotation.h"
#include "core/config.h"
#include "core/draw_session.h"
#include "core/roster.h"
#include "core/version.h"
#include "cw_assets.h"
#include "platform/app_messages.h"
#include "platform/autostart.h"
#include "platform/file_io.h"
#include "platform/logging.h"
#include "platform/paths.h"
#include "platform/process_cleanup.h"
#include "platform/single_instance.h"
#include "platform/win32/win_util.h"
#include "ui/annotation_overlay.h"
#include "ui/app_icon.h"
#include "ui/dismiss_catcher.h"
#include "ui/settings_window.h"
#include "ui/tray_icon.h"
#include "ui/draw_util.h"
#include "ui/theme.h"
#include "ui/wheel_window.h"

namespace cw::app {
namespace {

constexpr wchar_t kAppTitle[] = L"ClassWheel";

[[nodiscard]] std::wstring gdiplus_error_text() {
  return L"GDI+ 初始化失败，无法创建界面。";
}

struct GdiplusScope {
  ULONG_PTR token = 0;
  bool ok = false;
  GdiplusScope() {
    Gdiplus::GdiplusStartupInput input;
    ok = Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok;
  }
  ~GdiplusScope() {
    if (ok) {
      Gdiplus::GdiplusShutdown(token);
    }
  }
  GdiplusScope(const GdiplusScope&) = delete;
  GdiplusScope& operator=(const GdiplusScope&) = delete;
};

struct ComScope {
  bool ok = false;
  ComScope() { ok = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)); }
  ~ComScope() {
    if (ok) {
      CoUninitialize();
    }
  }
  ComScope(const ComScope&) = delete;
  ComScope& operator=(const ComScope&) = delete;
};

[[nodiscard]] std::string join_problems(const std::vector<core::RosterProblem>& problems) {
  std::string out;
  for (std::size_t i = 0; i < problems.size() && i < 6; ++i) {
    if (i > 0) out += "; ";
    out += "line " + std::to_string(problems[i].line) + ": " + problems[i].message;
  }
  if (problems.size() > 6) {
    out += "; ...";
  }
  return out;
}

}  // namespace

struct Application::Impl {
  explicit Impl(HINSTANCE instance_handle, std::vector<std::wstring> cli_arguments)
      : instance(instance_handle), arguments(std::move(cli_arguments)) {
    for (std::size_t i = 0; i < arguments.size(); ++i) {
      if (arguments[i] == L"--self-test") {
        self_test = true;
      } else if (arguments[i] == L"--preview" && i + 1 < arguments.size()) {
        preview_dir = arguments[i + 1];
      }
    }
    std::random_device rd;
    std::array<std::uint32_t, 8> seeds{};
    for (auto& seed : seeds) {
      seed = rd();
    }
    std::seed_seq sequence(seeds.begin(), seeds.end());
    rng.seed(sequence);
  }

  HINSTANCE instance = nullptr;
  platform::AppPaths paths;
  core::AppConfig config;
  core::Roster roster;
  core::DrawSession session;
  core::AnnotationDocument annotations;
  std::mt19937 rng;

  std::unique_ptr<platform::SingleInstance> single_instance;
  std::unique_ptr<ui::WheelWindow> wheel;
  std::unique_ptr<ui::AnnotationOverlay> overlay;
  std::unique_ptr<ui::DismissCatcher> catcher;
  std::unique_ptr<ui::SettingsWindow> settings;
  std::unique_ptr<ui::TrayIcon> tray;
  HICON app_icon = nullptr;
  bool own_app_icon = false;
  bool annotating = false;
  bool exiting = false;
  int exit_code = 0;

  // ---------------------------------------------------------------------
  // 持久化
  // ---------------------------------------------------------------------
  [[nodiscard]] bool save_config() const {
    const auto error = platform::write_text_file_atomic(paths.config_file,
                                                         core::serialize_config(config));
    if (error) {
      platform::log_error("save config failed: " + platform::narrow(*error));
      return false;
    }
    return true;
  }

  [[nodiscard]] bool ensure_data_files() {
    std::wstring error;
    if (!platform::ensure_app_directories(paths, error)) {
      platform::log_error("ensure directories failed: " + platform::narrow(error));
      return false;
    }

    std::string config_text;
    if (platform::file_exists(paths.config_file)) {
      const platform::ReadTextResult result = platform::read_text_file(paths.config_file);
      if (result.ok()) {
        auto parsed = core::parse_config(result.data);
        config = std::move(parsed.config);
        for (const auto& warning : parsed.warnings) {
          platform::log_warn("config: " + warning);
        }
      } else {
        platform::log_error("read config failed: " + platform::narrow(result.error));
        config = core::default_config();
      }
    } else {
      config = core::default_config();
      (void)save_config();
    }

    const auto load_default_roster = [this]() {
      std::string csv = "\xEF\xBB\xBF";
      csv.append(cw::assets::kDefaultRosterCsv);
      auto parsed = core::Roster::from_csv(csv);
      if (parsed) {
        roster = std::move(*parsed);
      } else {
        platform::log_error("embedded roster parse failed: " + join_problems(parsed.error()));
        roster = core::Roster{};
      }
      return csv;
    };

    if (platform::file_exists(paths.roster_file)) {
      const platform::ReadTextResult result = platform::read_text_file(paths.roster_file);
      if (!result.ok()) {
        platform::log_error("read roster failed: " + platform::narrow(result.error));
        load_default_roster();
      } else {
        auto parsed = core::Roster::from_csv(result.data);
        if (parsed) {
          roster = std::move(*parsed);
        } else {
          const std::string problems = join_problems(parsed.error());
          platform::log_error("roster parse failed: " + problems);
          startup_notice = L"名单文件解析失败，已临时使用内置示例名单；请到“设置 → 抽取名单”修正后保存。\n\n" +
                           platform::widen(problems);
          load_default_roster();
        }
      }
    } else {
      const std::string csv = load_default_roster();
      if (const auto write_error = platform::write_text_file_atomic(paths.roster_file, csv)) {
        platform::log_error("write default roster failed: " + platform::narrow(*write_error));
      }
    }
    session.set_population(roster.students());
    return true;
  }

  bool apply_roster_from_settings(const core::Roster& next, std::wstring& error) {
    const auto write_error = platform::write_text_file_atomic(paths.roster_file, next.to_csv());
    if (write_error) {
      error = *write_error;
      platform::log_error("save roster failed: " + platform::narrow(*write_error));
      return false;
    }
    roster = next;
    session.set_population(roster.students());
    platform::log_info("roster updated: " + std::to_string(roster.size()) + " students");
    return true;
  }

  bool apply_config_from_settings(const core::AppConfig& next, std::wstring& error) {
    const core::AppConfig previous = config;
    config = next;
    if (!save_config()) {
      config = previous;
      error = L"无法写入配置文件，请检查数据目录是否可写：" + paths.config_file;
      return false;
    }
    if (wheel) wheel->invalidate();
    if (overlay) overlay->refresh();
    return true;
  }

  // ---------------------------------------------------------------------
  // 批注状态
  // ---------------------------------------------------------------------
  void exit_annotation_mode() {
    if (!annotating) {
      return;
    }
    annotating = false;
    if (overlay) overlay->hide();
    if (wheel) wheel->set_annotating(false);
    platform::log_info("annotation mode exited");
  }

  void enter_annotation_mode() {
    if (annotating || overlay == nullptr || wheel == nullptr) {
      return;
    }
    annotating = true;
    overlay->show_over_content();
    // 批注层刚刚置顶；把轮盘重新抬到它上面，保证轮盘与调色盘始终可点击。
    SetWindowPos(wheel->hwnd(), HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    wheel->set_annotating(true);
    platform::log_info("annotation mode entered");
  }

  void toggle_annotation_mode() {
    if (annotating) {
      exit_annotation_mode();
    } else {
      enter_annotation_mode();
    }
  }

  // ---------------------------------------------------------------------
  // 动作
  // ---------------------------------------------------------------------
  void open_settings() {
    if (wheel && wheel->roll_active()) {
      wheel->dismiss_roll();
    }
    exit_annotation_mode();
    if (settings == nullptr) {
      ui::SettingsWindow::Callbacks callbacks;
      callbacks.apply_roster = [this](const core::Roster& next, std::wstring& error) {
        return apply_roster_from_settings(next, error);
      };
      callbacks.apply_config = [this](const core::AppConfig& next, std::wstring& error) {
        return apply_config_from_settings(next, error);
      };
      settings = std::make_unique<ui::SettingsWindow>(instance, roster, config, std::move(callbacks),
                                                      app_icon, paths.data_dir);
      if (!settings->create()) {
        settings.reset();
        MessageBoxW(wheel ? wheel->hwnd() : nullptr, L"无法创建设置窗口。", kAppTitle,
                    MB_OK | MB_ICONERROR | MB_TOPMOST);
        return;
      }
    }
    settings->show_and_focus();
  }

  void show_end_class_summary(const platform::CleanupReport& report) {
    std::wstring message;
    if (report.terminated.empty()) {
      message = L"没有发现可结束的前台应用。";
    } else {
      message = L"已结束 " + std::to_wstring(report.terminated.size()) + L" 个前台应用";
      if (!report.failed.empty()) {
        message += L"，另有 " + std::to_wstring(report.failed.size()) + L" 个未能结束";
      }
      message += L"：\n\n";
      const std::size_t shown = std::min<std::size_t>(report.terminated.size(), 14);
      for (std::size_t i = 0; i < shown; ++i) {
        message += L"• " + report.terminated[i] + L"\n";
      }
      if (report.terminated.size() > shown) {
        message += L"… 以及另外 " + std::to_wstring(report.terminated.size() - shown) + L" 个\n";
      }
    }
    if (!report.failed.empty()) {
      message += L"\n未能结束（权限不足或已受保护）：\n";
      const std::size_t shown = std::min<std::size_t>(report.failed.size(), 6);
      for (std::size_t i = 0; i < shown; ++i) {
        message += L"• " + report.failed[i] + L"\n";
      }
      if (report.failed.size() > shown) {
        message += L"…\n";
      }
    }
    message += L"\n系统进程、Windows 外壳（Explorer/开始菜单/输入法）与应用自身已自动排除。";
    MessageBoxW(wheel ? wheel->hwnd() : nullptr, message.c_str(), L"一键下课",
                MB_OK | MB_ICONINFORMATION | MB_TOPMOST);
  }

  void end_class() {
    exit_annotation_mode();
    if (config.confirm_end_class) {
      const wchar_t* text =
          L"将结束当前会话中所有拥有可见窗口的前台应用进程（系统进程、Explorer 外壳及 ClassWheel 自身除外）。\n\n"
          L"未保存的文档、聊天、浏览器内容可能会丢失。是否继续？\n\n"
          L"（可在设置中关闭此确认）";
      const int answer = MessageBoxW(wheel ? wheel->hwnd() : nullptr, text, L"一键下课",
                                     MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2 | MB_TOPMOST);
      if (answer != IDYES) {
        platform::log_info("end-class cancelled by user");
        return;
      }
    }
    platform::log_info("end-class started");
    const platform::CleanupReport report = platform::terminate_foreground_apps();
    platform::log_info("end-class finished: terminated=" + std::to_string(report.terminated.size()) +
                       " failed=" + std::to_string(report.failed.size()) +
                       " protected=" + std::to_string(report.protected_skipped.size()));
    for (const auto& name : report.terminated) {
      platform::log_info("end-class terminated: " + platform::narrow(name));
    }
    show_end_class_summary(report);
  }

  void handle_wheel_action(int action) {
    switch (action) {
      case 0: {  // 抽取学号
        if (wheel && !wheel->begin_roll()) {
          MessageBoxW(wheel->hwnd(), L"抽取名单为空。请先在“设置 → 抽取名单”中添加学生。", kAppTitle,
                      MB_OK | MB_ICONINFORMATION | MB_TOPMOST);
          open_settings();
          if (settings && settings->hwnd() != nullptr) {
            SetFocus(GetDlgItem(settings->hwnd(), 100));  // 列表控件
          }
        }
        break;
      }
      case 1:  // 批注
        toggle_annotation_mode();
        break;
      case 2:  // 撤销
        if (annotations.undo()) {
          if (overlay) overlay->refresh();
          if (wheel) wheel->invalidate();
          platform::log_info("annotation undo");
        }
        break;
      case 3:  // 清屏
        if (!annotations.empty()) {
          annotations.clear();
          if (overlay) overlay->refresh();
          if (wheel) wheel->invalidate();
          platform::log_info("annotation cleared");
        }
        break;
      case 4:  // 设置
        open_settings();
        break;
      case 5:  // 一键下课
        end_class();
        break;
      default:
        break;
    }
  }

  void request_exit() {
    if (exiting) {
      return;
    }
    exiting = true;
    if (wheel) {
      const POINT center = wheel->ball_center();
      config.ball_center = std::pair<int, int>{center.x, center.y};
    }
    (void)save_config();
    if (tray) {
      tray->remove();
    }
    platform::log_info("application exit requested");
    PostQuitMessage(0);
  }

  // ---------------------------------------------------------------------
  // 自测（--self-test）：通过窗口消息驱动真实交互路径，只在临时数据目录里运行。
  // 不触碰“一键下课”的终止逻辑，只验证受保护进程名单。
  // ---------------------------------------------------------------------
  void pump_messages_for(int milliseconds) {
    const std::uint64_t end = GetTickCount64() + static_cast<std::uint64_t>(milliseconds);
    while (GetTickCount64() < end) {
      MSG message{};
      while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
          return;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
      }
      Sleep(8);
    }
  }

  void self_test_click_wheel(double logical_x, double logical_y) {
    if (!wheel) return;
    const double scale = platform::dpi_scale_for_window(wheel->hwnd());
    const int x = static_cast<int>(std::lround(logical_x * scale));
    const int y = static_cast<int>(std::lround(logical_y * scale));
    const LPARAM coordinates = MAKELPARAM(x, y);
    SendMessageW(wheel->hwnd(), WM_MOUSEMOVE, 0, coordinates);
    SendMessageW(wheel->hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, coordinates);
    SendMessageW(wheel->hwnd(), WM_LBUTTONUP, 0, coordinates);
    pump_messages_for(35);
  }

  [[nodiscard]] std::pair<double, double> self_test_action_point(int index) const {
    const double radians = (-90.0 + 60.0 * static_cast<double>(index)) * 3.14159265358979323846 / 180.0;
    const double orbit = ui::theme::orbit_radius(static_cast<float>(config.wheel_scale));
    return {ui::theme::kCenterX + std::cos(radians) * orbit,
            ui::theme::kCenterY + std::sin(radians) * orbit};
  }

  [[nodiscard]] int run_self_test() {
    int failures = 0;
    const auto check = [&](bool condition, const wchar_t* label) {
      const std::string line = std::string(condition ? "self-test PASS: " : "self-test FAIL: ") +
                               platform::narrow(label);
      if (condition) {
        platform::log_info(line);
      } else {
        ++failures;
        platform::log_error(line);
      }
    };
    const auto click_action = [&](int index) {
      const auto p = self_test_action_point(index);
      self_test_click_wheel(p.first, p.second);
    };

    check(wheel != nullptr && wheel->hwnd() != nullptr, L"wheel window exists");
    check(catcher != nullptr && catcher->hwnd() != nullptr, L"dismiss catcher exists");
    check(overlay != nullptr && overlay->hwnd() != nullptr, L"annotation overlay exists");
    if (wheel == nullptr) return failures + 1;

    // 用 2 人小名单验证“抽完重置 / 收起重置”。
    session.set_population(std::vector<core::Student>{
        core::Student{"T001", "测试甲", 1.0}, core::Student{"T002", "测试乙", 1.0}});
    check(session.remaining_count() == 2, L"self-test population set");

    self_test_click_wheel(ui::theme::kCenterX, ui::theme::kCenterY);
    pump_messages_for(900);
    check(!wheel->roll_active(), L"no roll before clicking draw");
    click_action(0);
    check(wheel->roll_active(), L"draw click starts roll-call animation");
    pump_messages_for(3200);
    check(wheel->roll_active(), L"result stays until a click dismisses it");
    check(session.remaining_count() == 1, L"finished draw removes one student from temporary list");
    check(catcher && catcher->visible(), L"dismiss catcher visible while result is shown");
    if (catcher) {
      SendMessageW(catcher->hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 20));
      pump_messages_for(60);
    }
    check(!wheel->roll_active(), L"click anywhere dismisses result display");
    check(session.remaining_count() == 1, L"dismissing does not draw again");

    // 收起 → 临时列表重置。
    self_test_click_wheel(ui::theme::kCenterX, ui::theme::kCenterY);
    pump_messages_for(900);
    check(session.remaining_count() == 2, L"collapse resets temporary list");

    // 再次展开 → 抽完最后一人后自动重置为完整名单。
    self_test_click_wheel(ui::theme::kCenterX, ui::theme::kCenterY);
    pump_messages_for(900);
    click_action(0);
    pump_messages_for(3200);
    check(session.remaining_count() == 1, L"second draw removes the remaining student");
    if (catcher) {
      SendMessageW(catcher->hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 20));
      pump_messages_for(60);
    }
    // 再抽一次：此时临时列表已空，抽完最后一人后应立即重置为完整名单。
    click_action(0);
    pump_messages_for(3200);
    check(session.remaining_count() == 2, L"exhausted temporary list resets to full roster");
    if (catcher) {
      SendMessageW(catcher->hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 20));
      pump_messages_for(60);
    }

    // 进入批注，选择调色盘颜色与粗细。
    click_action(1);
    pump_messages_for(120);
    check(annotating && overlay && overlay->visible(), L"annotate button enters annotation mode");
    const double palette_top = ui::theme::palette_y(static_cast<float>(config.wheel_scale));
    self_test_click_wheel(ui::theme::kPaletteX + 50.0 + 76.0, palette_top + 54.0 + 34.0);
    check(config.active_color == 4, L"palette swatch click selects color index 4");
    self_test_click_wheel(ui::theme::kPaletteX + 50.0 + 2.0 * 76.0, palette_top + 133.0);
    check(config.active_width == 2, L"palette thickness click selects width index 2");

    // 在批注层上用窗口消息画一笔：按下 → 移动 → 抬起。
    if (overlay) {
      const LPARAM p0 = MAKELPARAM(600, 400);
      const LPARAM p1 = MAKELPARAM(700, 450);
      const LPARAM p2 = MAKELPARAM(800, 420);
      SendMessageW(overlay->hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, p0);
      SendMessageW(overlay->hwnd(), WM_MOUSEMOVE, MK_LBUTTON, p1);
      SendMessageW(overlay->hwnd(), WM_MOUSEMOVE, MK_LBUTTON, p2);
      SendMessageW(overlay->hwnd(), WM_LBUTTONUP, 0, p2);
    }
    pump_messages_for(80);
    check(annotations.strokes().size() == 1, L"dragging on overlay commits one stroke");
    if (!annotations.strokes().empty()) {
      check(annotations.strokes().front().color == config.palette[4], L"stroke uses selected palette color");
    }

    click_action(2);  // 撤销
    check(annotations.empty() && !annotations.can_undo(), L"undo removes last stroke");

    // 再画一笔 → 清屏 → 撤销恢复。
    if (overlay) {
      const LPARAM p0 = MAKELPARAM(620, 420);
      const LPARAM p1 = MAKELPARAM(780, 470);
      SendMessageW(overlay->hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, p0);
      SendMessageW(overlay->hwnd(), WM_MOUSEMOVE, MK_LBUTTON, p1);
      SendMessageW(overlay->hwnd(), WM_LBUTTONUP, 0, p1);
    }
    pump_messages_for(80);
    check(annotations.strokes().size() == 1, L"second stroke recorded");
    click_action(3);  // 清屏
    check(annotations.empty() && annotations.can_undo(), L"clear empties strokes but is undoable");
    click_action(2);  // 撤销清屏
    check(annotations.strokes().size() == 1, L"undo restores strokes cleared by clear-screen");

    // 退出批注：批注层隐藏但记录保留。
    click_action(1);
    pump_messages_for(80);
    check(!annotating && overlay && !overlay->visible(), L"annotate button again exits annotation mode");
    check(annotations.strokes().size() == 1, L"strokes survive leaving annotation mode");

    // 打开设置并添加一条学生记录（写入临时数据目录）。
    const std::size_t roster_before = roster.size();
    click_action(4);
    pump_messages_for(250);
    check(settings != nullptr && settings->hwnd() != nullptr && IsWindowVisible(settings->hwnd()),
          L"settings button opens settings window");
    if (settings != nullptr) {
      HWND dialog = settings->hwnd();
      SetWindowTextW(GetDlgItem(dialog, 101), L"T999");
      SetWindowTextW(GetDlgItem(dialog, 102), L"自测学生");
      SetWindowTextW(GetDlgItem(dialog, 103), L"2.5");
      SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(104, BN_CLICKED),
                   reinterpret_cast<LPARAM>(GetDlgItem(dialog, 104)));
      pump_messages_for(150);
      check(roster.size() == roster_before + 1, L"settings add-student updates app roster");
      check(session.remaining_count() == roster.size(), L"roster change refills temporary list");
      const platform::ReadTextResult roster_file = platform::read_text_file(paths.roster_file);
      check(roster_file.ok() && roster_file.data.find("T999") != std::string::npos,
            L"roster change persisted to CSV");
      // 大小滑块：40–100%，默认 50%。通过真实 Trackbar 消息驱动设置界面。
      HWND slider = GetDlgItem(dialog, 117);
      check(slider != nullptr, L"settings has size slider");
      if (slider != nullptr) {
        SendMessageW(slider, TBM_SETPOS, TRUE, 60);
        SendMessageW(dialog, WM_HSCROLL, MAKEWPARAM(SB_THUMBPOSITION, 60),
                     reinterpret_cast<LPARAM>(slider));
        pump_messages_for(120);
        check(std::abs(config.wheel_scale - 0.6) < 1e-6,
              L"size slider updates wheel scale to 60%");
        SendMessageW(slider, TBM_SETPOS, TRUE, 50);
        SendMessageW(dialog, WM_HSCROLL, MAKEWPARAM(SB_THUMBPOSITION, 50),
                     reinterpret_cast<LPARAM>(slider));
        pump_messages_for(120);
        check(std::abs(config.wheel_scale - 0.5) < 1e-6,
              L"size slider can restore the default 50%");
      }
      settings->hide();
    }

    // 配置写入检查与进程保护名单检查。
    const platform::ReadTextResult config_file = platform::read_text_file(paths.config_file);
    check(config_file.ok() && config_file.data.find("pen.color=4") != std::string::npos &&
              config_file.data.find("pen.width=2") != std::string::npos &&
              config_file.data.find("wheel.scale=0.5") != std::string::npos,
          L"pen selections and wheel.scale persisted in config.ini");
    check(platform::is_protected_process_name(L"explorer.exe") &&
              platform::is_protected_process_name(L"EXPLORER.EXE") &&
              platform::is_protected_process_name(L"dwm.exe") &&
              !platform::is_protected_process_name(L"notepad.exe"),
          L"protected process name allowlist works (explorer protected, notepad endable)");

    platform::log_info("self-test finished: failures=" + std::to_string(failures));
    return failures;
  }

  // ---------------------------------------------------------------------
  // 启动与消息循环
  // ---------------------------------------------------------------------
  [[nodiscard]] int run() {
    // 必须在创建任何窗口前设置；manifest 里也有静态声明，二者互为兜底。
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
      SetProcessDPIAware();
    }

    paths = platform::resolve_app_paths();
    std::wstring directory_error;
    if (!platform::ensure_app_directories(paths, directory_error)) {
      MessageBoxW(nullptr, directory_error.c_str(), kAppTitle, MB_OK | MB_ICONERROR);
      return 1;
    }
    platform::init_logging(paths.log_file);
    platform::log_info(std::string("ClassWheel v") + std::string(core::kAppVersion) + " starting");

    single_instance = std::make_unique<platform::SingleInstance>();
    if (!single_instance->valid()) {
      platform::log_warn("single instance mutex unavailable; continuing without it");
    } else if (!single_instance->primary()) {
      (void)platform::SingleInstance::signal_existing_instance();
      platform::log_info("another instance is running; signal sent");
      single_instance.reset();
      platform::shutdown_logging();
      return 0;
    }

    gdiplus_scope_holder = std::make_unique<GdiplusScope>();
    if (!gdiplus_scope_holder->ok) {
      MessageBoxW(nullptr, gdiplus_error_text().c_str(), kAppTitle, MB_OK | MB_ICONERROR);
      return 1;
    }
    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES;
    InitCommonControlsEx(&controls);

    try {
      if (!ensure_data_files()) {
        return 1;
      }
    } catch (const std::exception& error) {
      platform::log_error(std::string("startup data error: ") + error.what());
      return 1;
    }

    initialized = true;  // 从这里开始 cleanup() 才允许写回 config（避免第二实例/早期失败覆盖用户配置）
    app_icon = ui::create_app_icon(32);
    if (app_icon != nullptr) {
      own_app_icon = true;
    } else {
      platform::log_warn("create_app_icon failed; falling back to system icon");
      app_icon = LoadIconW(nullptr, IDI_APPLICATION);
    }

    overlay = std::make_unique<ui::AnnotationOverlay>(instance, annotations, config);
    if (!overlay->create()) {
      platform::log_warn("annotation overlay creation failed; annotation will be unavailable");
      overlay.reset();
    } else {
      overlay->set_on_document_changed([this]() {
        if (wheel) wheel->invalidate();
      });
    }

    catcher = std::make_unique<ui::DismissCatcher>(instance);
    if (!catcher->create()) {
      platform::log_warn("dismiss catcher creation failed");
      catcher.reset();
    } else {
      catcher->set_on_click([this]() {
        if (wheel && wheel->roll_active()) {
          wheel->dismiss_roll();
        }
      });
    }

    ui::WheelWindow::Callbacks callbacks;
    callbacks.on_action = [this](int action) { handle_wheel_action(action); };
    callbacks.on_collapse_started = [this]() {
      exit_annotation_mode();
    };
    callbacks.on_collapse_finished = [this]() {
      // 回到悬浮球：重置抽取临时列表。
      session.reset();
    };
    callbacks.on_modal_begin = [this]() {
      if (catcher) catcher->show_above_all();
    };
    callbacks.on_modal_end = [this]() {
      if (catcher) catcher->hide();
    };
    callbacks.on_position_changed = [this]() {
      if (wheel) {
        const POINT center = wheel->ball_center();
        config.ball_center = std::pair<int, int>{center.x, center.y};
      }
      (void)save_config();
    };
    callbacks.on_pen_changed = [this]() { (void)save_config(); };
    callbacks.on_show_settings_request = [this]() { open_settings(); };
    callbacks.on_taskbar_restarted = [this]() {
      if (tray) {
        tray->install();
      }
    };
    callbacks.is_action_enabled = [this](int action) {
      if (action == 2) return annotations.can_undo();
      if (action == 3) return !annotations.empty();
      return true;
    };
    callbacks.on_message = [this](UINT message, WPARAM wparam, LPARAM lparam) {
      return tray != nullptr && message == ui::TrayIcon::kCallbackMessage &&
             tray->handle_message(wparam, lparam);
    };

    wheel = std::make_unique<ui::WheelWindow>(instance, config, session, rng, std::move(callbacks));
    if (!wheel->create()) {
      MessageBoxW(nullptr, L"无法创建悬浮轮盘窗口。", kAppTitle, MB_OK | MB_ICONERROR);
      exit_code = 1;
      cleanup();
      return exit_code;
    }

    ui::TrayIcon::Callbacks tray_callbacks;
    tray_callbacks.on_open_settings = [this]() { open_settings(); };
    tray_callbacks.on_exit = [this]() { request_exit(); };
    tray = std::make_unique<ui::TrayIcon>(wheel->hwnd(), app_icon, std::move(tray_callbacks));
    if (!tray->install()) {
      platform::log_warn("tray icon install failed");
    }

    if (!startup_notice.empty()) {
      MessageBoxW(wheel->hwnd(), startup_notice.c_str(), kAppTitle,
                  MB_OK | MB_ICONWARNING | MB_TOPMOST);
      startup_notice.clear();
    }

    if (self_test) {
      const int failures = run_self_test();
      cleanup();
      platform::log_info(failures == 0 ? "self-test OK" : "self-test FAILED");
      platform::shutdown_logging();
      return failures == 0 ? 0 : 1;
    }

    if (!preview_dir.empty()) {
      // 开发 / 视觉回归：把轮盘典型状态直接渲染成 PNG，不进入消息循环。
      (void)platform::ensure_directory(preview_dir);
      bool saved = wheel->save_previews(preview_dir);

      // 批注层：临时写入几条示例笔迹，显示批注层并导出 PNG（仅预览模式，随后退出不落盘）。
      if (overlay != nullptr) {
        const int ox = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const int oy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const auto point = [&](double x, double y) {
          return core::PointF{static_cast<double>(ox) + x, static_cast<double>(oy) + y};
        };
        core::Stroke wave;
        wave.color = config.palette[4];
        wave.width = config.pen_widths[2] * 1.25;
        for (int i = 0; i <= 48; ++i) {
          const double t = static_cast<double>(i) / 48.0;
          wave.points.push_back(point(260.0 + t * 720.0, 330.0 + std::sin(t * 12.0) * 44.0));
        }
        annotations.add_stroke(std::move(wave));
        core::Stroke underline;
        underline.color = config.palette[2];
        underline.width = config.pen_widths[1] * 1.25;
        for (int i = 0; i <= 12; ++i) {
          const double t = static_cast<double>(i) / 12.0;
          underline.points.push_back(point(310.0 + t * 620.0, 470.0 - t * 18.0));
        }
        annotations.add_stroke(std::move(underline));
        core::Stroke dot;
        dot.color = config.palette[0];
        dot.width = config.pen_widths[0] * 1.25;
        dot.points.push_back(point(300.0, 520.0));
        annotations.add_stroke(std::move(dot));
        overlay->show_over_content();
        overlay->refresh();
        saved = overlay->save_preview(preview_dir + L"\\annotation.png") && saved;
        overlay->hide();
        annotations.clear();
      }

      // 设置窗口：用 PRINT 消息打印到 DIB 再存 PNG，不依赖屏幕截图。
      open_settings();
      if (settings != nullptr) {
        ShowWindow(settings->hwnd(), SW_SHOWNORMAL);
        UpdateWindow(settings->hwnd());
        MSG pump{};
        while (PeekMessageW(&pump, nullptr, 0, 0, PM_REMOVE)) {
          TranslateMessage(&pump);
          DispatchMessageW(&pump);
        }
        const bool settings_saved = settings->save_preview(preview_dir + L"\\settings.png");
        saved = saved && settings_saved;
        settings->hide();
      }
      platform::log_info(saved ? "preview PNGs saved" : "preview PNGs failed");
      cleanup();
      platform::shutdown_logging();
      return saved ? 0 : 2;
    }

    MSG message{};
    int result = 0;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    result = static_cast<int>(message.wParam);
    cleanup();
    platform::log_info("ClassWheel stopped");
    platform::shutdown_logging();
    return exit_code != 0 ? exit_code : result;
  }

  void cleanup() {
    if (cleaned) {
      return;
    }
    cleaned = true;
    if (wheel) {
      const POINT center = wheel->ball_center();
      config.ball_center = std::pair<int, int>{center.x, center.y};
    }
    if (initialized && !exiting) {
      (void)save_config();
    }
    if (tray) {
      tray->remove();
      tray.reset();
    }
    if (settings) {
      settings->destroy();
      settings.reset();
    }
    if (catcher) {
      catcher.reset();
    }
    if (overlay) {
      overlay.reset();
    }
    if (wheel) {
      wheel.reset();
    }
    if (own_app_icon && app_icon != nullptr) {
      DestroyIcon(app_icon);
    }
    app_icon = nullptr;
    ui::clear_drawing_caches();  // 字体缓存必须在 GdiplusShutdown 之前释放
    gdiplus_scope_holder.reset();
    single_instance.reset();
  }

  std::vector<std::wstring> arguments;
  std::wstring preview_dir;
  bool self_test = false;
  bool initialized = false;
  bool cleaned = false;
  std::wstring startup_notice;
  std::unique_ptr<GdiplusScope> gdiplus_scope_holder;
};

Application::Application(HINSTANCE instance, std::vector<std::wstring> arguments)
    : impl_(std::make_unique<Impl>(instance, std::move(arguments))) {}

Application::~Application() {
  if (impl_) {
    impl_->cleanup();
  }
}

int Application::run() {
  ComScope com;
  return impl_->run();
}

}  // namespace cw::app
