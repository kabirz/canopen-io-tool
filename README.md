# canopen-io-tool

canopen-io 设备（CANopen IO 节点）的 Windows 调试工具。纯 Win32 C，PCAN-USB。

## 功能

- **监控**：PCAN 通道扫描/连接（打开即自动扫描, 250k 默认）、心跳在线/NMT 状态、NMT 控制、
  TPDO1（AI×4）/TPDO2（DI×16 + DO 回读）实时显示、DO 按钮（RPDO1）。
- **OD 调试**：预设对象表（0x1000-0x2004/0x1F51）双击读写、一键读取全部预设对象，任意 index:sub 手动 SDO 读写。
- **固件升级**：MCUboot 签名镜像（*.bin）经 CiA 302-2（0x1F50/0x1F51）SDO 块传输，
  进度/取消/新旧版本对比。

## 依赖

- PCAN 驱动（PCAN-Basic.dll，运行时动态加载，无需编译期头文件/库）：
  https://www.peak-system.com/PCAN-Basic.239.0.html

## 构建

Visual Studio（本机）：

    cmake --preset vs
    cmake --build --preset vs-release
    :: 产物 out\bin\Release\canopen-io-tool.exe

或一键 `tools\build.bat`。MinGW 交叉（Linux）：`cmake --workflow --preset mingw-release`。

## 使用注意

- 波特率须与设备一致（固件默认 250 kbit/s）。
- 升级中断可直接重跑：设备端写 0x1F51=0 即复位下载状态。
- 升级期间监控/OD 页的 SDO 操作自动禁用。
