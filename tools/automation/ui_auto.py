"""ui_auto.py — Win32 原生窗口自动化最小库 (Python/ctypes, 零第三方依赖).

适用: 纯 Win32 API 写的程序 (如本工具). 不走 UIA/MSAA, 直接用窗口句柄 +
窗口消息驱动, 与真人点击等价且完全可脚本化.

用法: import ui_auto 后参照 demo_gui_check.py; 详见 docs/win32-ui-automation.md
"""
import ctypes
import ctypes.wintypes as wt
import time

user32 = ctypes.windll.user32

# ===== 本库用到的窗口消息/常量 =====
WM_SETTEXT = 0x000C
WM_GETTEXT = 0x000D
WM_GETTEXTLENGTH = 0x000E
WM_COMMAND = 0x0111
WM_CLOSE = 0x0010
BM_CLICK = 0x00F5            # 按钮"点击" (等价于用户按下并抬起)
CB_SETCURSEL = 0x014E        # 组合框选中第 n 项
CB_GETCOUNT = 0x0146
TCM_SETCURSEL = 0x130C       # Tab 控件切换页 (注意: 不触发 TCN_SELCHANGE)

targets = {}


@ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
def _enum_proc(h, lp):
    targets[user32.GetDlgCtrlID(h)] = h
    return True


def find_window(cls, title=None, timeout=5.0):
    """按窗口类名(可带标题)找顶层窗口, 轮询直到 timeout."""
    deadline = time.time() + timeout
    while time.time() < deadline:
        h = user32.FindWindowW(cls, title)
        if h:
            return h
        time.sleep(0.1)
    return None


def find_child(parent, cls, title=None, timeout=3.0):
    """在 parent 下按类名找直接子窗口."""
    deadline = time.time() + timeout
    while time.time() < deadline:
        h = user32.FindWindowExW(parent, None, cls, title)
        if h:
            return h
        time.sleep(0.1)
    return None


def child_by_id(parent, cid):
    """枚举 parent 的全部后代, 返回控件 ID == cid 的句柄.
    控件 ID 来自 resource.h, 是 Win32 程序化 UI 最稳定的定位手段."""
    targets.clear()
    user32.EnumChildWindows(parent, _enum_proc, 0)
    return targets.get(cid)


def text_of(h):
    """读控件文本. 必须用 WM_GETTEXT——跨进程时 GetWindowTextW 会返回空串."""
    n = user32.SendMessageW(h, WM_GETTEXTLENGTH, 0, 0)
    buf = ctypes.create_unicode_buffer(n + 2)
    user32.SendMessageW(h, WM_GETTEXT, n + 2, buf)
    return buf.value


def set_text(h, s):
    user32.SendMessageW(h, WM_SETTEXT, 0, s)


def click(h):
    """点击按钮 (BM_CLICK 会让按钮向父窗口发 WM_COMMAND, 与真人点击一致)."""
    user32.SendMessageW(h, BM_CLICK, 0, 0)


def combo_select(h, index):
    user32.SendMessageW(h, CB_SETCURSEL, index, 0)


def combo_count(h):
    return user32.SendMessageW(h, CB_GETCOUNT, 0, 0)


def close_window(h):
    user32.PostMessageW(h, WM_CLOSE, 0, 0)
