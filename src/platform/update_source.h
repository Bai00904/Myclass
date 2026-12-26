#pragma once

namespace cw::platform {

// 本项目固定的更新来源。界面不提供可编辑地址；检查更新与打开下载页都只指向这里。
inline constexpr wchar_t kProjectReleasesUrl[] =
    L"https://github.com/Bai00904/Myclass/releases";
inline constexpr wchar_t kLatestReleaseApiUrl[] =
    L"https://api.github.com/repos/Bai00904/Myclass/releases/latest";

}  // namespace cw::platform
