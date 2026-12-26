cmake_minimum_required(VERSION 3.28)

project(ClassWheel VERSION 1.0.0 DESCRIPTION "Classroom floating radial wheel for Windows" LANGUAGES CXX)

if(NOT WIN32)
  message(FATAL_ERROR "ClassWheel 是 Windows 桌面应用（依赖 Win32 / GDI+ / WinHTTP）。")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 静态链接 MSVC 运行库：发布物只有一个 ClassWheel.exe，无需另外安装 VC Redist。
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(CLASSWHEEL_WARNINGS_AS_ERRORS "把编译警告当作错误" ON)

function(classwheel_configure_target target)
  target_compile_definitions(${target} PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
    WIN32_WINNT=0x0A00
  )
  if(MSVC)
    target_compile_options(${target} PRIVATE
      /W4
      /permissive-
      /utf-8
      /Zc:__cplusplus
      /EHsc
      $<$<BOOL:${CLASSWHEEL_WARNINGS_AS_ERRORS}>:/WX>
    )
  endif()
endfunction()

# ---------------------------------------------------------------------------
# 资源内嵌：把 assets/icons/*.svg 与示例名单生成为头文件，避免运行期找路径。
# 修改 SVG 后重新配置即可生效（configure_file 会追踪这些输入文件）。
# ---------------------------------------------------------------------------
set(CW_ASSET_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets")
file(READ "${CW_ASSET_SRC_DIR}/icons/ball.svg" CW_BALL_SVG)
file(READ "${CW_ASSET_SRC_DIR}/icons/draw.svg" CW_DRAW_SVG)
file(READ "${CW_ASSET_SRC_DIR}/icons/annotate.svg" CW_ANNOTATE_SVG)
file(READ "${CW_ASSET_SRC_DIR}/icons/undo.svg" CW_UNDO_SVG)
file(READ "${CW_ASSET_SRC_DIR}/icons/clear.svg" CW_CLEAR_SVG)
file(READ "${CW_ASSET_SRC_DIR}/icons/settings.svg" CW_SETTINGS_SVG)
file(READ "${CW_ASSET_SRC_DIR}/icons/leave.svg" CW_LEAVE_SVG)
file(READ "${CW_ASSET_SRC_DIR}/icons/back.svg" CW_BACK_SVG)
file(READ "${CW_ASSET_SRC_DIR}/icons/menu.svg" CW_MENU_SVG)
file(READ "${CW_ASSET_SRC_DIR}/roster.example.csv" CW_DEFAULT_ROSTER_CSV)
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/cw_assets.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/generated/cw_assets.h"
  @ONLY
)

# ---------------------------------------------------------------------------
# 核心逻辑库：纯 C++（无 Win32 依赖），可独立单元测试。
# ---------------------------------------------------------------------------
add_library(classwheel_core STATIC
  src/core/annotation.cpp
  src/core/animation.cpp
  src/core/config.cpp
  src/core/draw_session.cpp
  src/core/roster.cpp
  src/core/version.cpp
)
target_include_directories(classwheel_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(classwheel_core PUBLIC cxx_std_23)
classwheel_configure_target(classwheel_core)

# ---------------------------------------------------------------------------
# 平台层：Win32 / GDI+ / WinHTTP 的薄封装，不包含界面布局。
# ---------------------------------------------------------------------------
add_library(classwheel_platform STATIC
  src/platform/autostart.cpp
  src/platform/file_io.cpp
  src/platform/logging.cpp
  src/platform/paths.cpp
  src/platform/process_cleanup.cpp
  src/platform/single_instance.cpp
  src/platform/update_client.cpp
  src/platform/win32/win_util.cpp
)
target_include_directories(classwheel_platform PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(classwheel_platform PUBLIC classwheel_core)
classwheel_configure_target(classwheel_platform)

# ---------------------------------------------------------------------------
# 界面层：分层窗口、GDI+ 绘制、SVG 图标、轮盘、批注层、设置窗口、托盘。
# ---------------------------------------------------------------------------
add_library(classwheel_ui STATIC
  src/ui/annotation_overlay.cpp
  src/ui/app_icon.cpp
  src/ui/dismiss_catcher.cpp
  src/ui/draw_util.cpp
  src/ui/layered_canvas.cpp
  src/ui/settings_window.cpp
  src/ui/svg_icon.cpp
  src/ui/tray_icon.cpp
  src/ui/wheel_window.cpp
)
target_include_directories(classwheel_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(classwheel_ui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(classwheel_ui PUBLIC classwheel_platform)
classwheel_configure_target(classwheel_ui)

# ---------------------------------------------------------------------------
# 可执行文件
# ---------------------------------------------------------------------------
add_executable(ClassWheel WIN32
  src/main.cpp
  src/app/application.cpp
  src/app/app.rc
)
target_include_directories(ClassWheel PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${CMAKE_CURRENT_BINARY_DIR}/generated"
)
target_link_libraries(ClassWheel PRIVATE
  classwheel_ui
  gdiplus
  user32
  gdi32
  advapi32
  shell32
  ole32
  shcore
  dwmapi
  winhttp
  comctl32
  comdlg32
)
classwheel_configure_target(ClassWheel)
if(MSVC)
  # 清单由 app.rc 内嵌（含 Common Controls v6 与 PerMonitorV2），关闭链接器默认清单避免重复。
  target_link_options(ClassWheel PRIVATE /MANIFEST:NO)
endif()

install(TARGETS ClassWheel RUNTIME DESTINATION .)

# ---------------------------------------------------------------------------
# 测试：核心逻辑无需 GUI 即可运行（CTest）。
# ---------------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
  add_executable(classwheel_tests
    tests/test_main.cpp
    tests/test_core.cpp
  )
  target_link_libraries(classwheel_tests PRIVATE classwheel_core)
  classwheel_configure_target(classwheel_tests)
  add_test(NAME classwheel_core_tests COMMAND classwheel_tests)

  add_executable(classwheel_platform_tests
    tests/test_main.cpp
    tests/test_platform.cpp
  )
  target_link_libraries(classwheel_platform_tests PRIVATE
    classwheel_platform
    shcore
    dwmapi
    advapi32
    user32
    shell32
    ole32
  )
  classwheel_configure_target(classwheel_platform_tests)
  add_test(NAME classwheel_platform_tests COMMAND classwheel_platform_tests)
endif()
