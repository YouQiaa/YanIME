# 砚 Yan 输入法（自研）

完全自研的 Windows 中文输入法：TSF 文本服务、拼音引擎、候选窗全部原创代码，MIT 协议。
不依赖任何第三方输入法引擎或外壳。

![status](https://img.shields.io/badge/status-骨架完成，待真机验证-blue)

## 组成

- `src/YanTSF/` — TSF 文本服务（C++）：按键、组合文本、光标定位、候选窗绘制
  （圆角深色框、序号悬左上角、选中短横线无色块、状态胶囊、五套主题）
- `src/YanEngine/` — 拼音引擎（C++）：全拼 / 简拼 / 部分上屏 / 选词学习，首字母分桶索引
- `data/yan_dict.tsv` — 16 万词词典：公开词表 jieba（MIT）+ pypinyin 标注（MIT）+ 砚精选词，
  生成脚本在 `tools/build_dict.py`
- `yan_config.json` — 主题 / 字号 / 圆角（设置中心读写）
- `install.ps1` / `uninstall.ps1` — 管理员 PowerShell 安装/卸载（注册 TSF 服务）

## 构建

推到 GitHub 后 Actions（windows-2022）自动构建，产物 `YanIME-x64.zip`。
本地构建：Visual Studio 2022 + CMake，`cmake -S src/YanTSF -B build -A x64` 后编译 Release。

## 安装与切换

解压构建产物，右键 `install.ps1` 以管理员身份运行，然后按 `Win+空格` 选「砚 Yan」。
列表里没有就注销再登录一次。

## 已知待办

- 真机验证：记事本 / 浏览器 / Office 的组合文本、Shift 中英切换、光标跟随
- 组合拼音下划线样式（ITfDisplayAttributeProvider）
- 候选窗 Per-Monitor DPI 缩放
- 词典二进制缓存（当前每进程加载约 0.6 秒）
- 安装包（MSI/NSIS）与代码签名

## 许可证

MIT。词典数据来源 jieba 与 pypinyin 均为 MIT，署名见词典文件头。
由 GitHub [YouQiaa](https://github.com/YouQiaa) 开源 · Xuexue 开发
