# ui_auto.ps1 - Win32 原生窗口自动化最小库 (PowerShell, 零依赖)
# 适用: 纯 Win32 API 程序. 与 Python 版 ui_auto.py 同构, 详见
# docs/win32-ui-automation.md
#
# 用法: . .\ui_auto.ps1  (dot-source 导入函数)

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class UaNative {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr FindWindowW(string cls, string title);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr FindWindowExW(IntPtr parent, IntPtr after,
                                              string cls, string title);

    public delegate bool EnumProc(IntPtr h, IntPtr lp);

    [DllImport("user32.dll")]
    public static extern bool EnumChildWindows(IntPtr parent, EnumProc proc,
                                               IntPtr lp);

    [DllImport("user32.dll")]
    public static extern int GetDlgCtrlID(IntPtr h);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern int GetClassNameW(IntPtr h, StringBuilder sb, int max);

    [DllImport("user32.dll")]
    public static extern bool IsWindowVisible(IntPtr h);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr SendMessageW(IntPtr h, int msg, IntPtr wp,
                                             string lp);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr SendMessageW(IntPtr h, int msg, IntPtr wp,
                                             StringBuilder lp);

    [DllImport("user32.dll")]
    public static extern IntPtr SendMessageW(IntPtr h, int msg, IntPtr wp,
                                             IntPtr lp);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern bool PostMessageW(IntPtr h, int msg, IntPtr wp,
                                           IntPtr lp);

    // ---- 下沉到 C# 的组合操作: 规避 PowerShell 委托作用域与重载误选 ----
    // 注: 静态字段方案仅适用于单线程脚本调用
    private static int _wantId;
    private static IntPtr _found;

    private static bool EnumCb(IntPtr h, IntPtr lp) {
        if (GetDlgCtrlID(h) == _wantId) {
            _found = h;
            return false;   // 命中即停止枚举
        }
        return true;
    }

    public static IntPtr FindChildById(IntPtr parent, int id) {
        _wantId = id;
        _found = IntPtr.Zero;
        EnumChildWindows(parent, new EnumProc(EnumCb), IntPtr.Zero);
        return _found;
    }

    public static string GetText(IntPtr h) {
        int n = SendMessageW(h, 0x000E, IntPtr.Zero,
                             IntPtr.Zero).ToInt32();
        StringBuilder sb = new StringBuilder(n + 2);
        SendMessageW(h, 0x000D, (IntPtr)(n + 2), sb);
        return sb.ToString();
    }
}
"@

# ===== 消息常量 =====
$script:WM_SETTEXT       = 0x000C
$script:WM_GETTEXT       = 0x000D
$script:WM_GETTEXTLENGTH = 0x000E
$script:WM_CLOSE         = 0x0010
$script:BM_CLICK         = 0x00F5
$script:CB_SETCURSEL     = 0x014E
$script:CB_GETCOUNT      = 0x0146
$script:TCM_SETCURSEL    = 0x130C

function Find-UaWindow {
    param([string]$Class, [string]$Title = $null, [double]$TimeoutSec = 5.0)
    # 标题缺省必须传 [NullString]::Value——PowerShell 会把 $null 字符串
    # 参数封送成空串 "" 而非 NULL; 且类型化参数 [string]$Title = $null
    # 的默认值本身就会被强转为 "", 必须用 IsNullOrEmpty 判断.
    $t = if (-not [string]::IsNullOrEmpty($Title)) { $Title }
         else { [NullString]::Value }
    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    while ((Get-Date) -lt $deadline) {
        $h = [UaNative]::FindWindowW($Class, $t)
        if ($h -ne [IntPtr]::Zero) { return $h }
        Start-Sleep -Milliseconds 100
    }
    return [IntPtr]::Zero
}

function Find-UaChild {
    param([IntPtr]$Parent, [string]$Class)
    return [UaNative]::FindWindowExW($Parent, [IntPtr]::Zero, $Class,
                                     [NullString]::Value)
}

function Get-UaChildById {
    # 枚举全部后代, 返回控件 ID 等于 $Id 的句柄 (ID 来自 resource.h).
    # 实际枚举在 C# 侧完成, 避开 PS 委托作用域问题.
    param([IntPtr]$Parent, [int]$Id)
    return [UaNative]::FindChildById($Parent, $Id)
}

function Get-UaText {
    # 必须用 WM_GETTEXT: 跨进程时 Win32 的 GetWindowText 会返回空串;
    # 缓冲区在 C# 侧构造, 避免 PS 重载误选.
    param([IntPtr]$Hwnd)
    return [UaNative]::GetText($Hwnd)
}

function Set-UaText {
    param([IntPtr]$Hwnd, [string]$Text)
    [UaNative]::SendMessageW($Hwnd, $script:WM_SETTEXT,
                             [IntPtr]::Zero, $Text) | Out-Null
}

function Invoke-UaClick {
    # BM_CLICK: 按钮向父窗口发 WM_COMMAND, 与真人点击一致
    param([IntPtr]$Hwnd)
    [UaNative]::SendMessageW($Hwnd, $script:BM_CLICK,
                             [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
}

function Select-UaComboItem {
    param([IntPtr]$Hwnd, [int]$Index)
    [UaNative]::SendMessageW($Hwnd, $script:CB_SETCURSEL,
                             [IntPtr]$Index, [IntPtr]::Zero) | Out-Null
}

function Get-UaComboCount {
    param([IntPtr]$Hwnd)
    return [UaNative]::SendMessageW($Hwnd, $script:CB_GETCOUNT,
                                    [IntPtr]::Zero, [IntPtr]::Zero).ToInt32()
}

function Select-UaTab {
    # 切换 Tab 页. 注意: 不触发 TCN_SELCHANGE, 程序若靠该通知切换子页
    # 显隐, 子控件句柄仍有效、消息仍可达, 但界面上可能仍显示旧页.
    param([IntPtr]$Hwnd, [int]$Index)
    [UaNative]::SendMessageW($Hwnd, $script:TCM_SETCURSEL,
                             [IntPtr]$Index, [IntPtr]::Zero) | Out-Null
}

function Close-UaWindow {
    param([IntPtr]$Hwnd)
    [UaNative]::PostMessageW($Hwnd, $script:WM_CLOSE,
                             [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
}
