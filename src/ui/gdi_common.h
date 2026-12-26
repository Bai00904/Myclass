#pragma once

// GDI+ 头文件依赖 min/max；项目全局定义了 NOMINMAX，因此先引入 <algorithm> 提供 std::min/max。
#include <algorithm>

#include <windows.h>

#include <objidl.h>
#include <gdiplus.h>

namespace cw::ui {
// GDI+ 需要链接 gdiplus.lib（由 CMakeLists.txt 的 target_link_libraries 负责）。
}
