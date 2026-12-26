#pragma once

#include <windows.h>

#include <memory>
#include <string>
#include <vector>

namespace cw::app {

/// 应用顶层协调者：加载配置/名单、创建各窗口、分派动作、在退出时持久化状态。
class Application {
 public:
  explicit Application(HINSTANCE instance, std::vector<std::wstring> arguments = {});
  ~Application();
  Application(const Application&) = delete;
  Application& operator=(const Application&) = delete;

  /// 创建全部窗口并进入消息循环；返回进程退出码。重复实例会唤起已有实例并返回 0。
  [[nodiscard]] int run();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace cw::app
