# 砚 Yan 输入法安装脚本：以管理员身份运行。
# 把 DLL/词典/配置复制到 Program Files\Yan 并注册 TSF 文本服务。
$ErrorActionPreference = "Stop"
$src = Split-Path -Parent $MyInvocation.MyCommand.Path
$dst = Join-Path $env:ProgramFiles "Yan"
New-Item -ItemType Directory -Force $dst | Out-Null
Copy-Item (Join-Path $src "YanTSF.dll") $dst -Force
Copy-Item (Join-Path $src "yan_dict.tsv") $dst -Force
if (-not (Test-Path (Join-Path $dst "yan_config.json"))) {
    Copy-Item (Join-Path $src "yan_config.json") $dst
}
& regsvr32.exe /s (Join-Path $dst "YanTSF.dll")
Write-Host "砚 Yan 已安装。按 Win+空格，在列表里选「砚 Yan」即可打字。"
Write-Host "若列表里没有，先注销再登录一次 Windows。"
