# 砚 Yan 输入法 —— TSF 文本服务 DLL（原创，MIT）
# 用法（Windows + Visual Studio 2022）：
#   cmake -S . -B build -A x64
#   cmake --build build --config Release
# 产物 build/Release/YanTSF.dll，管理员终端 regsvr32 注册（见上级 README）。
# 注意：引擎源码在 ../YanEngine，本目标直接编入其 .cpp（如引擎改为静态库，
# 把下面 YanEngine 的源文件换成 target_link_libraries(YanTSF PRIVATE YanEngine)）。

cmake_minimum_required(VERSION 3.20)
project(YanTSF LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
  message(FATAL_ERROR "YanTSF 只能在 Windows 上构建（TSF 是 Windows 接口）")
endif()

add_library(YanTSF SHARED
  YanTSF.cpp
  YanTSF.h
  CandidateWindow.cpp
  CandidateWindow.h
  YanConfig.cpp
  YanConfig.h
  YanTSF.def
  # 拼音引擎（同仓库 ../YanEngine）
  ../YanEngine/YanEngine.cpp
)

target_include_directories(YanTSF PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/..
)

target_compile_definitions(YanTSF PRIVATE
  UNICODE
  _UNICODE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)

if(MSVC)
  target_compile_options(YanTSF PRIVATE /utf-8 /W4)
endif()

# ole32: COM 基础；uuid: TSF 接口 GUID；gdiplus: 候选窗绘制；
# advapi32: 注册表；user32/gdi32: 窗口与分层窗口。
target_link_libraries(YanTSF PRIVATE
  ole32
  uuid
  gdiplus
  advapi32
  user32
  gdi32
)

set_target_properties(YanTSF PROPERTIES
  OUTPUT_NAME "YanTSF"
  PREFIX ""
)
