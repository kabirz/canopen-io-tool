# demo_gui_check.ps1 - ui_auto.ps1 用法示例: 验证 canopen-io-tool 打开即自动扫描
# 运行 (仓库根目录): powershell -ExecutionPolicy Bypass -File tools\automation\demo_gui_check.ps1
# 注意: 本文件必须保存为带 BOM 的 UTF-8 (Windows PowerShell 5.1 否则按 ANSI 解析中文)

$ErrorActionPreference = "Stop"
. "$PSScriptRoot\ui_auto.ps1"

# 控件 ID 来自 include/resource.h
$IDC_MON_CHANNEL = 1001
$IDC_MON_LOG     = 1099

$proc = Start-Process -FilePath "out\bin\Release\canopen-io-tool.exe" `
    -WorkingDirectory (Get-Location) -PassThru
try {
    $main   = Find-UaWindow -Class "CanopenIoToolCls" -TimeoutSec 8
    $tabctl = Find-UaChild -Parent $main -Class "SysTabControl32"
    $mon    = Find-UaChild -Parent $tabctl -Class "CanopenIoMonTab"
    if (-not $main -or -not $tabctl -or -not $mon) { throw "窗口结构未找到" }

    Start-Sleep -Milliseconds 1000   # 等自动扫描落日志
    $logH = Get-UaChildById -Parent $mon -Id $IDC_MON_LOG
    $cmbH = Get-UaChildById -Parent $mon -Id $IDC_MON_CHANNEL
    $log  = Get-UaText -Hwnd $logH
    $n    = Get-UaComboCount -Hwnd $cmbH
    $one  = $log -replace "`r`n", " | "
    Write-Host "监控日志: $one"
    Write-Host "通道下拉项数: $n"

    $ok = ($log -match "找到") -and ($n -gt 0)
    if ($ok) { Write-Host "AUTO-SCAN: PASS" } else { Write-Host "AUTO-SCAN: FAIL" }
    exit $(if ($ok) { 0 } else { 1 })
}
finally {
    Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
}
