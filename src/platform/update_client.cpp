#include "platform/update_client.h"

#include <winhttp.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>
#include <vector>

#include "platform/logging.h"
#include "platform/win32/unique_handle.h"
#include "platform/win32/win_util.h"

namespace cw::platform {
namespace {

constexpr std::size_t kMaxResponseBytes = 1024 * 1024;

[[nodiscard]] std::wstring last_net_error() {
  return last_error_text(GetLastError());
}

[[nodiscard]] UpdateCheckOutcome perform_check(const std::wstring& endpoint,
                                               const std::stop_token& stop) {
  UpdateCheckOutcome outcome;
  if (endpoint.empty() || endpoint.find(L"://") == std::wstring::npos) {
    outcome.status = UpdateCheckOutcome::Status::invalid_url;
    outcome.detail = L"尚未配置有效的 GitHub Releases API 地址";
    return outcome;
  }

  URL_COMPONENTS components{};
  components.dwStructSize = sizeof(components);
  wchar_t host[256]{};
  wchar_t path[4096]{};
  components.lpszHostName = host;
  components.dwHostNameLength = static_cast<DWORD>(std::size(host));
  components.lpszUrlPath = path;
  components.dwUrlPathLength = static_cast<DWORD>(std::size(path));
  if (!WinHttpCrackUrl(endpoint.c_str(), static_cast<DWORD>(endpoint.size()), 0, &components)) {
    outcome.status = UpdateCheckOutcome::Status::invalid_url;
    outcome.detail = L"更新地址格式无效：" + last_net_error();
    return outcome;
  }
  if (components.nScheme != INTERNET_SCHEME_HTTPS && components.nScheme != INTERNET_SCHEME_HTTP) {
    outcome.status = UpdateCheckOutcome::Status::invalid_url;
    outcome.detail = L"更新地址必须使用 https:// 或 http://";
    return outcome;
  }

  UniqueWinHttp session(WinHttpOpen(L"ClassWheel/1.0.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (!session) {
    session.reset(WinHttpOpen(L"ClassWheel/1.0.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  }
  if (!session) {
    outcome.status = UpdateCheckOutcome::Status::network_error;
    outcome.detail = L"无法初始化 WinHTTP：" + last_net_error();
    return outcome;
  }
  WinHttpSetTimeouts(session.get(), 5000, 8000, 8000, 12000);

  UniqueWinHttp connection(
      WinHttpConnect(session.get(), host, components.nPort, 0));
  if (!connection) {
    outcome.status = UpdateCheckOutcome::Status::network_error;
    outcome.detail = L"无法连接：" + last_net_error();
    return outcome;
  }

  const DWORD flags =
      WINHTTP_FLAG_REFRESH |
      (components.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0u);
  UniqueWinHttp request(WinHttpOpenRequest(connection.get(), L"GET", path, nullptr,
                                           WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
  if (!request) {
    outcome.status = UpdateCheckOutcome::Status::network_error;
    outcome.detail = L"无法创建 HTTP 请求：" + last_net_error();
    return outcome;
  }

  constexpr wchar_t kHeaders[] =
      L"Accept: application/vnd.github+json\r\n"
      L"User-Agent: ClassWheel/1.0.0\r\n"
      L"X-GitHub-Api-Version: 2022-11-28\r\n";
  if (stop.stop_requested()) {
    outcome.status = UpdateCheckOutcome::Status::network_error;
    outcome.detail = L"已取消";
    return outcome;
  }
  if (!WinHttpSendRequest(request.get(), kHeaders, static_cast<DWORD>(-1L),
                          WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(request.get(), nullptr)) {
    outcome.status = UpdateCheckOutcome::Status::network_error;
    outcome.detail = L"网络请求失败：" + last_net_error();
    return outcome;
  }

  DWORD status_code = 0;
  DWORD status_size = sizeof(status_code);
  if (!WinHttpQueryHeaders(request.get(),
                           WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                           WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_size,
                           WINHTTP_NO_HEADER_INDEX)) {
    outcome.status = UpdateCheckOutcome::Status::network_error;
    outcome.detail = L"无法读取 HTTP 状态：" + last_net_error();
    return outcome;
  }
  if (status_code != 200) {
    outcome.status = UpdateCheckOutcome::Status::http_error;
    outcome.detail = L"GitHub 返回 HTTP " + std::to_wstring(status_code);
    if (status_code == 403) {
      outcome.detail += L"（可能是未认证请求触发了频率限制，请稍后重试）";
    } else if (status_code == 404) {
      outcome.detail += L"（请确认仓库地址正确且已有 Release）";
    }
    return outcome;
  }

  std::string body;
  std::array<char, 8192> chunk{};
  for (;;) {
    DWORD available = 0;
    if (!WinHttpQueryDataAvailable(request.get(), &available)) {
      outcome.status = UpdateCheckOutcome::Status::network_error;
      outcome.detail = L"读取响应失败：" + last_net_error();
      return outcome;
    }
    if (available == 0) {
      break;
    }
    if (stop.stop_requested()) {
      outcome.status = UpdateCheckOutcome::Status::network_error;
      outcome.detail = L"已取消";
      return outcome;
    }
    DWORD read = 0;
    const DWORD wanted = std::min<DWORD>(available, static_cast<DWORD>(chunk.size()));
    if (!WinHttpReadData(request.get(), chunk.data(), wanted, &read)) {
      outcome.status = UpdateCheckOutcome::Status::network_error;
      outcome.detail = L"读取响应失败：" + last_net_error();
      return outcome;
    }
    if (read == 0) {
      break;
    }
    if (body.size() + read > kMaxResponseBytes) {
      outcome.status = UpdateCheckOutcome::Status::parse_error;
      outcome.detail = L"响应超过 1 MB，无法解析";
      return outcome;
    }
    body.append(chunk.data(), read);
  }

  const auto release = core::parse_release_json(body);
  if (!release) {
    outcome.status = UpdateCheckOutcome::Status::parse_error;
    outcome.detail = L"响应不是可识别的 GitHub Release（缺少 tag_name）";
    return outcome;
  }
  outcome.status = UpdateCheckOutcome::Status::success;
  outcome.release = *release;
  return outcome;
}

}  // namespace

UpdateClient::~UpdateClient() {
  if (worker_.joinable()) {
    worker_.request_stop();
    worker_.join();
  }
}

void UpdateClient::check_async(HWND notify_window, UINT notify_message, std::wstring endpoint) {
  if (state_->busy.load()) {
    return;
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  {
    std::scoped_lock lock(state_->mutex);
    state_->outcome.reset();
  }
  state_->busy.store(true);
  HWND window = notify_window;
  UINT message = notify_message;
  UpdateClient::SharedState* raw_state = state_.get();
  std::shared_ptr<SharedState> keep_alive = state_;
  worker_ = std::jthread([keep_alive, raw_state, window, message,
                          endpoint = std::move(endpoint)](const std::stop_token& stop) {
    UpdateCheckOutcome outcome = perform_check(endpoint, stop);
    {
      std::scoped_lock lock(keep_alive->mutex);
      keep_alive->outcome = std::move(outcome);
    }
    keep_alive->busy.store(false);
    if (raw_state != nullptr && window != nullptr) {
      PostMessageW(window, message, 0, 0);
    }
  });
}

bool UpdateClient::busy() const noexcept {
  return state_->busy.load();
}

std::optional<UpdateCheckOutcome> UpdateClient::take_outcome() {
  std::scoped_lock lock(state_->mutex);
  if (!state_->outcome) {
    return std::nullopt;
  }
  std::optional<UpdateCheckOutcome> result = std::move(state_->outcome);
  state_->outcome.reset();
  return result;
}

}  // namespace cw::platform
