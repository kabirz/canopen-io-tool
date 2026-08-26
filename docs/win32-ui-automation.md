# Win32 原生窗口界面自动化实战指南（Python + PowerShell）

本文沉淀 canopen-io-tool 开发过程中真机验证过的 Win32 GUI 自动化手法：**不依赖 UIA/Selenium/pywinauto 等任何框架**，仅用窗口句柄 + 窗口消息驱动原生 Win32 程序，与真人操作等价，可完全脚本化、可进 CI。所有代码在本文对应的 [`tools/automation/`](../tools/automation/) 目录下可运行。

- 配套库：`tools/automation/ui_auto.py`（Python/ctypes）、`tools/automation/ui_auto.ps1`（PowerShell + Add-Type P/Invoke）
- 配套示例：`demo_gui_check.py` / `demo_gui_check.ps1`（对本工具做"打开即自动扫描"验证）
- 文中每个"陷阱"都是本项目真实踩过并解决的，带验证方法

---

## 1. 原理与适用范围

纯 Win32 API 写的程序（`CreateWindowExW` + 资源 ID，如本工具）天然适合消息级自动化：

1. **定位窗口**：`FindWindowW(类名, 标题)` 找顶层窗口；`FindWindowExW` 找子窗口；`EnumChildWindows` + `GetDlgCtrlID` 按控件 ID 找任意深度后代。控件 ID 来自源码的 `resource.h`，是程序化 UI 最稳定的锚点（比坐标、比标题都稳）。
2. **驱动控件**：给控件发消息——按钮 `BM_CLICK`（会让按钮像真人点击一样向父窗口发 `WM_COMMAND`）、输入框 `WM_SETTEXT`、组合框 `CB_SETCURSEL`、Tab 控件 `TCM_SETCURSEL`。
3. **读取状态**：用 `WM_GETTEXT`/`WM_GETTEXTLENGTH` 读控件文本（日志框是最常用的断言出口）。
4. **同步语义**：`SendMessage`（调用方阻塞至目标窗口过程处理完，跨线程时在目标 UI 线程执行）用于"做了再走"；`PostMessage`（异步入队）用于关闭窗口等收尾。

限制：对 DirectUI/自绘/浏览器内容无效（拿不到控件句柄）；本文面向经典 Win32 控件（BUTTON/EDIT/COMBOBOX/ListView/Tab 等）。

## 2. 常用消息速查表

| 常量 | 值 | 用途 |
|---|---|---|
| `WM_SETTEXT` | 0x000C | 写控件文本（含公共对话框的文件名框） |
| `WM_GETTEXT` / `WM_GETTEXTLENGTH` | 0x000D / 0x000E | 读控件文本 / 取长度（跨进程读文本唯一可靠途径） |
| `WM_COMMAND` | 0x0111 | 模拟命令通知（一般不必直接用，BM_CLICK 会自动产生） |
| `WM_CLOSE` | 0x0010 | 请求关窗（等价点 X，走程序的 WM_DESTROY 清理） |
| `BM_CLICK` | 0x00F5 | 点按钮 |
| `CB_SETCURSEL` / `CB_GETCOUNT` | 0x014E / 0x0146 | 组合框选中第 n 项 / 取项数 |
| `TCM_SETCURSEL` | 0x130C | Tab 控件切页（**不触发 TCN_SELCHANGE**，见陷阱 7） |

## 3. Python 实现（ctypes，零第三方依赖）

`ui_auto.py` 全文见库文件，核心骨架：

```python
import ctypes, ctypes.wintypes as wt
user32 = ctypes.windll.user32

@ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
def _enum_proc(h, lp):                       # EnumChildWindows 回调: 收集 ID→句柄
    targets[user32.GetDlgCtrlID(h)] = h
    return True

def child_by_id(parent, cid):                # 按控件 ID 找任意深度后代
    targets.clear()
    user32.EnumChildWindows(parent, _enum_proc, 0)
    return targets.get(cid)

def text_of(h):                              # 跨进程读文本必须走 WM_GETTEXT
    n = user32.SendMessageW(h, 0x000E, 0, 0)
    buf = ctypes.create_unicode_buffer(n + 2)
    user32.SendMessageW(h, 0x000D, n + 2, buf)
    return buf.value

def click(h):                                # BM_CLICK: 按钮自行向父窗口发 WM_COMMAND
    user32.SendMessageW(h, 0x00F5, 0, 0)
```

典型用法（`demo_gui_check.py` 摘要）：

```python
proc = subprocess.Popen([r"out\bin\Release\canopen-io-tool.exe"])
main   = ua.find_window("CanopenIoToolCls", timeout=8)          # 主窗口类名
tabctl = ua.find_child(main, "SysTabControl32")                 # Tab 容器
mon    = ua.find_child(tabctl, "CanopenIoMonTab")               # tab 子页窗口

time.sleep(1.0)                                                  # 等程序落日志
log = ua.text_of(ua.child_by_id(mon, 1099))                      # IDC_MON_LOG
n   = ua.combo_count(ua.child_by_id(mon, 1001))                  # IDC_MON_CHANNEL
assert "找到" in log and n > 0
ua.click(ua.child_by_id(mon, 1005))                              # IDC_MON_CONNECT
```

## 4. PowerShell 实现（Add-Type + P/Invoke）

`ui_auto.ps1` 用 `Add-Type -TypeDefinition` 内嵌 C# 声明 user32 函数，再包一层 `*-Ua*` 函数（dot-source 导入）：

```powershell
. .\tools\automation\ui_auto.ps1

$main   = Find-UaWindow -Class "CanopenIoToolCls" -TimeoutSec 8
$tabctl = Find-UaChild -Parent $main -Class "SysTabControl32"
$mon    = Find-UaChild -Parent $tabctl -Class "CanopenIoMonTab"

Start-Sleep -Milliseconds 1000
$log  = Get-UaText -Hwnd (Get-UaChildById -Parent $mon -Id 1099)   # IDC_MON_LOG
$count = Get-UaComboCount -Hwnd (Get-UaChildById -Parent $mon -Id 1001)

Invoke-UaClick -Hwnd (Get-UaChildById -Parent $mon -Id 1005)       # 点"连接"
Select-UaTab -Hwnd $tabctl -Index 1                                # 切到第 2 个 tab
```

**设计要点（都是踩坑后的结论）**：

- 枚举子控件（`FindChildById`）与跨进程读文本（`GetText`）**直接在 C# 里实现**，PowerShell 只调用——避开委托脚本块作用域漂移与 `SendMessage` 重载误选两个深坑（陷阱 5、6）。
- `FindWindowW/FindWindowExW` 的标题参数必须传 `[NullString]::Value` 表示"任意标题"（陷阱 2）。
- `.ps1` 文件**必须保存为带 BOM 的 UTF-8**（仓库提供 `add_bom.py` 一键转换；陷阱 4）。

## 5. 公共对话框自动化（文件打开 / MessageBox）

`GetOpenFileNameW` 弹出的对话框与 MessageBox 都是 `#32770` 窗口：

```python
# 驱动"打开文件"对话框: 找可见 #32770 → 其 Edit 子控件填路径 → 发 IDOK
def drive_open_dialog(path):
    dlg = None
    for _ in range(40):                                   # 轮询等对话框出现
        for dlg in [h for h in enum_toplevel("#32770") if is_visible(h)]:
            if has_edit_child(dlg):
                break
        else:
            time.sleep(0.15); continue
        break
    edit = find_visible_edit(dlg)
    user32.SendMessageW(edit, WM_SETTEXT, 0, path)
    time.sleep(0.4)                                       # 等对话框消化输入
    user32.SendMessageW(dlg, WM_COMMAND, 1, 0)            # IDOK = 1

# MessageBox: 按标题定位, WM_CLOSE 或点击"确定"(ID 2 / IDOK=1)
mb = user32.FindWindowW("#32770", "镜像无效")
user32.SendMessageW(mb, WM_CLOSE, 0, 0)
```

多对话框并存时用"是否有 Edit 子控件"区分文件对话框与 MessageBox。

## 6. 陷阱清单（全部真实踩过）

| # | 陷阱 | 现象 | 解法 |
|---|---|---|---|
| 1 | **`GetWindowTextW` 跨进程读控件返回空串** | 长度明明 >0，`GetWindowTextW` 拿到 "" | 一律用 `WM_GETTEXTLENGTH` + `WM_GETTEXT` + 缓冲区（两语言库的 `text_of`/`Get-UaText` 已内置） |
| 2 | **PowerShell `$null` 字符串参数被封送成 `""` 而非 NULL** | `FindWindowW(cls, $null)` 永远找不到窗口（变成按"空标题"精确匹配） | 传 `[NullString]::Value`；实测对照：`$null`→0，`[NullString]::Value`→句柄 |
| 3 | **类型化参数默认值 `[string]$x = $null` 被强转为 `""`** | 函数内 `$null -ne $Title` 恒为真，永远走不到 NullString 分支 | 用 `[string]::IsNullOrEmpty($Title)` 判断 |
| 4 | **PowerShell 5.1 把无 BOM 的 UTF-8 脚本按 ANSI 解析** | 中文全成乱码且语法直接报错 | `.ps1` 存带 BOM 的 UTF-8（`add_bom.py` 一键转） |
| 5 | **PS 委托脚本块内 `$script:` 作用域漂移** | EnumChildWindows 回调里赋值，外层读不到，`Get-UaChildById` 恒空 | 枚举逻辑下沉到 C# 静态方法（`UaNative.FindChildById`） |
| 6 | **PS 调 `SendMessage` 重载误选**（StringBuilder 被转 string） | `WM_GETTEXT` 写进了临时串，函数返回空 | 取文本下沉到 C#（`UaNative.GetText`） |
| 7 | **`TCM_SETCURSEL` 不触发 `TCN_SELCHANGE`** | tab"切换"了但程序靠通知做的子页显隐没执行，画面停在旧页 | 若只发消息（控件句柄仍有效、消息可达）可不管显隐；需视觉一致则向 tab 控件发 `WM_NOTIFY` 模拟或接受差异（本工具属前者） |
| 8 | **按钮用 `WM_COMMAND` 直发 vs `BM_CLICK`** | 直发 `WM_COMMAND` 也要构造 wParam；某些程序校验 lParam 来源 | 首选 `BM_CLICK`（等价真人按下+抬起，父窗口自然收到通知） |
| 9 | **时序**：启动、落日志、模态框出现都需要时间 | 断言过早而偶发失败 | 全部"轮询 + 超时"式等待（库内 `find_window` 即此模式），关键步骤间 `Sleep 0.4~1s` |
| 10 | **控件定位锚点**：坐标会随布局变、标题会本地化 | 脚本脆弱 | 用 resource.h 的控件 ID（`GetDlgCtrlID`）与窗口类名；本工具 ID 见 `include/resource.h` |
| 11 | **强杀持有驱动句柄的进程**（如 PCAN） | `Stop-Process -Force` 绕过清理，驱动侧句柄/状态可能残留 | 测试收尾优先 `WM_CLOSE` 让程序自清理；强杀仅作兜底 |
| 12 | **同名类型重复 `Add-Type`** | 同一 PS 会话二次 dot-source 报"类型已存在" | 每次测试用独立 `powershell -File` 进程（demo 即如此） |

## 7. 运行方式

```shell
# Python (仓库根目录)
python tools\automation\demo_gui_check.py

# PowerShell (Windows PowerShell 5.1 与 pwsh 7 均可)
powershell -NoProfile -ExecutionPolicy Bypass -File tools\automation\demo_gui_check.ps1

# 新增/修改 .ps1 后确认 BOM
python tools\automation\add_bom.py
```

两个 demo 的通过标准：程序启动 → 监控页日志出现"找到 N 个通道"且通道下拉非空（N≥1 需 PCAN 硬件在位；无硬件时为 0 属预期，可把断言放宽）。

## 8. 已验证能力清单（本项目实测）

窗口定位（类名/控件 ID）、中文日志读取、按钮点击（扫描/连接/查版本/DO/NMT）、组合框选择、Tab 切页、文件打开对话框驱动（选镜像）、MessageBox 定位与关闭、完整 GUI 固件升级端到端（选镜像→下载→确认→版本对比断言）——见 `.superpowers/sdd/` 下 `gui_verify.py`、`gui_upgrade.py`、`gui_features.py`（开发台账，未入库）。
