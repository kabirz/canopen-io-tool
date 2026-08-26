"""demo_gui_check.py — ui_auto.py 用法示例: 验证 canopen-io-tool 打开即自动扫描.

运行 (仓库根目录): python tools\\automation\\demo_gui_check.py
"""
import subprocess
import sys
import time

sys.path.insert(0, r"tools\automation")
import ui_auto as ua  # noqa: E402

# 控件 ID 来自 include/resource.h
IDC_MON_CHANNEL = 1001
IDC_MON_CONNECT = 1005
IDC_MON_LOG = 1099

proc = subprocess.Popen([r"out\bin\Release\canopen-io-tool.exe"])
try:
    main = ua.find_window("CanopenIoToolCls", timeout=8)
    tabctl = ua.find_child(main, "SysTabControl32")
    mon = ua.find_child(tabctl, "CanopenIoMonTab")
    assert main and tabctl and mon, "窗口结构未找到"

    time.sleep(1.0)  # 等自动扫描落日志
    log = ua.text_of(ua.child_by_id(mon, IDC_MON_LOG))
    n = ua.combo_count(ua.child_by_id(mon, IDC_MON_CHANNEL))
    print("监控日志:", log.replace("\r\n", " | "))
    print("通道下拉项数:", n)

    ok = ("找到" in log) and n > 0
    print("AUTO-SCAN:", "PASS" if ok else "FAIL")
    sys.exit(0 if ok else 1)
finally:
    proc.terminate()
