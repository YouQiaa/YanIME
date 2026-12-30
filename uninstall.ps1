# 砚 Yan 输入法卸载脚本：以管理员身份运行。
$dst = Join-Path $env:ProgramFiles "Yan"
& regsvr32.exe /s /u (Join-Path $dst "YanTSF.dll")
Write-Host "砚 Yan 已注销。删除 $dst 文件夹即可彻底移除（用户学习记录也在里面）。"
