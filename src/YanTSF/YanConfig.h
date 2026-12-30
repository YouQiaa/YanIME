#pragma once
// 砚 Yan 输入法 —— 配置与主题（原创实现，MIT）
// 配置文件 yan_config.json 与 DLL 同目录，格式从简，例如：
//   { "theme": "dark", "font_size": 18, "corner_radius": 12 }
// 解析不用第三方 JSON 库，只做子串查找提取；读不到一律用默认值，绝不崩溃。

#include <string>

namespace yan {

struct ThemeColors {
  unsigned int bg;     // 候选框背景
  unsigned int text;   // 选中词文字
  unsigned int muted;  // 未选中词 / 序号
  unsigned int accent; // 选中下划线 / 状态点
  unsigned int border; // 描边
  unsigned int hover;  // 状态胶囊底
};

struct Config {
  std::wstring themeName = L"dark";
  ThemeColors theme{0x1C1C1F, 0xF2F2F4, 0x8A8A93, 0x5B8CFF, 0x2E2E35, 0x26272F};
  float fontSize = 18.0f;     // 候选字号（像素）
  float cornerRadius = 12.0f; // 候选框圆角
};

// 五套主题配色表（与砚原型一致）
inline ThemeColors ThemeByName(const std::wstring& name) {
  if (name == L"light") return {0xFFFFFF, 0x171717, 0x6B6B73, 0x3B6FE0, 0xE4E4E8, 0xF0F0F3};
  if (name == L"green") return {0x12211B, 0xEAF3EE, 0x8FA89A, 0x34C98E, 0x22382E, 0x1B2F26};
  if (name == L"blue")  return {0x16202E, 0xEAF1FA, 0x8FA3BC, 0x6EA8FF, 0x26364A, 0x1F2C3E};
  if (name == L"warm")  return {0x2A211A, 0xF7EFE6, 0xB8A08C, 0xF0A35E, 0x40342A, 0x382C22};
  return {0x1C1C1F, 0xF2F2F4, 0x8A8A93, 0x5B8CFF, 0x2E2E35, 0x26272F}; // dark
}

// 从 dllDir/yan_config.json 读取配置；任何失败都返回默认配置。
Config LoadConfig(const std::wstring& dllDir);

// DLL 所在目录（带末尾反斜杠），失败返回空串。
std::wstring GetDllDirectory();

} // namespace yan
