#include "YanConfig.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace yan {
namespace {

// 在 JSON 文本里找 "key" : "value" 的字符串值，找不到返回空。
std::wstring FindStringValue(const std::string& json, const char* key) {
  std::string needle = std::string("\"") + key + "\"";
  size_t pos = json.find(needle);
  if (pos == std::string::npos) return L"";
  pos = json.find(':', pos + needle.size());
  if (pos == std::string::npos) return L"";
  pos = json.find('"', pos);
  if (pos == std::string::npos) return L"";
  size_t end = json.find('"', pos + 1);
  if (end == std::string::npos) return L"";
  std::string value = json.substr(pos + 1, end - pos - 1);
  return std::wstring(value.begin(), value.end()); // 主题名是 ASCII，足够
}

// 在 JSON 文本里找 "key" : 123.4 的数值，找不到返回 fallback。
float FindNumberValue(const std::string& json, const char* key, float fallback) {
  std::string needle = std::string("\"") + key + "\"";
  size_t pos = json.find(needle);
  if (pos == std::string::npos) return fallback;
  pos = json.find(':', pos + needle.size());
  if (pos == std::string::npos) return fallback;
  const char* begin = json.c_str() + pos + 1;
  char* end = nullptr;
  double value = std::strtod(begin, &end);
  if (end == begin) return fallback;
  return static_cast<float>(value);
}

float Clamp(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

} // namespace

std::wstring GetDllDirectory() {
  wchar_t path[MAX_PATH] = {};
  HMODULE module = nullptr;
  // 用本函数地址定位 DLL 模块，避免依赖全局句柄。
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&GetDllDirectory), &module)) {
    return L"";
  }
  DWORD len = GetModuleFileNameW(module, path, MAX_PATH);
  if (len == 0 || len >= MAX_PATH) return L"";
  std::wstring full(path, len);
  size_t slash = full.find_last_of(L"\\/");
  if (slash == std::wstring::npos) return L"";
  return full.substr(0, slash + 1);
}

Config LoadConfig(const std::wstring& dllDir) {
  Config config;
  try {
    std::wstring file = dllDir + L"yan_config.json";
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, file.c_str(), L"rb") != 0 || !fp) return config;
    std::string json;
    char buffer[4096];
    size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), fp)) > 0) {
      json.append(buffer, read);
      if (json.size() > 64 * 1024) break; // 配置文件不该这么大，防异常输入
    }
    std::fclose(fp);

    std::wstring theme = FindStringValue(json, "theme");
    if (!theme.empty()) {
      config.themeName = theme;
      config.theme = ThemeByName(theme);
    }
    config.fontSize = Clamp(FindNumberValue(json, "font_size", config.fontSize), 12.0f, 28.0f);
    config.cornerRadius =
        Clamp(FindNumberValue(json, "corner_radius", config.cornerRadius), 0.0f, 24.0f);
  } catch (...) {
    // 配置出错绝不影响打字，退回默认值。
    return Config{};
  }
  return config;
}

} // namespace yan
