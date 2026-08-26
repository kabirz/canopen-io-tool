# canopen-io-tool 设计文档

- 日期：2026-08-26
- 状态：已获用户批准的设计（待实施）
- 目标设备：`canopen-io` 固件（iot-zephyr-app 仓 `applications/canopen-io`，节点号默认 10，can1 250 kbit/s）
- 参考实现：`C:\Users\jxwaz\code\io-edge-hub`（io-edge-hub 的 Windows 上位机，纯 Win32 C）
- 本仓库：`C:\Users\jxwaz\code\canopen-io-tool`（全新独立 git 仓库，本地起步，是否推远端由用户后续决定）

## 1. 定位

canopen-io 设备的 Windows 调试/维护工具：CANopen 主站侧窗口程序，提供**监控**（心跳/NMT/TPDO 实时 IO）、**OD 对象字典调试**（任意对象 SDO 读写）与**固件升级**（CiA 302-2 经 SDO 块传输）三大功能。

技术形态对齐 io-edge-hub 工具：

- 纯 Win32 API，C11，无 MFC/Qt/第三方 GUI 库；comctl32 tab + 程序化 CreateWindowExW 布局（不用 .rc 对话框模板；.rc 只放图标+版本信息）。
- PCAN 经运行时 `LoadLibraryW(L"PCANBasic.dll")` 动态加载，自写最小 API 声明（复用参考仓 pcan_loader 模板），编译期零依赖。
- CMake + CMakePresets 双工具链（MSVC `vs` / MinGW `mingw`），`tools/build.bat` vswhere 一键构建。
- 风格：Tab 缩进 K&R；公共 API `Module_Action` PascalCase，静态 helper snake_case，`g_` 全局前缀；全中文注释；UI 全 UNICODE；错误中文进 `last_error[128]`，UI 层 MultiByteToWideChar(CP_UTF8) 转换（禁 `%hs`）；conventional commits 英文。

## 2. 架构与模块（include/ 与 src/ 一一对应）

| 模块 | 职责 |
|---|---|
| `main.c` / `app.h` | wWinMain、InitCommonControls、tab 框架（3 tab 显隐切换）、状态栏、`AppLog_Printf`（临界区线程安全）、`WM_APP_*` 消息定义 |
| `resource.h` | 控件 ID 分段：1xxx 监控 / 2xxx OD / 3xxx 升级 / 9xxx 公共 |
| `pcan_loader.{h,c}` | PCANBasic.dll 动态加载：7 函数指针（Initialize/Uninitialize/Read/Write/FilterMessages/LookUpChannel/GetErrorText）+ 精简 TPCANMsg/TPCANStatus/波特率 BTR 常量（`PCAN_BAUD_250K 0x011C`），照搬参考实现 |
| `canopen_master.{h,c}` | 连接管理（PCAN 通道枚举 `LookUpChannel("devicetype=pcan_usb,controllernumber=N")` N=0-15、250k 连接/断开）；**CAN RX 线程**：`Pcan_Read` 轮询（5ms），按 11-bit ID 分发——SDO 响应(0x580+ID)→完成事件；心跳(0x700+ID)→状态缓存+超时监视；TPDO1(0x180+ID)/TPDO2(0x280+ID)→数据缓存+`WM_APP_DATA_CHANGED` 通知 UI；EMCY(0x80+ID)→日志。NMT 发送（0x000，cmd 01/02/80/81/82）；RPDO1 发送（0x200+ID，2B 小端 DO 位图） |
| `sdo_client.{h,c}` | CANopen SDO 客户端三模式（见 §4）。请求-响应同步模型：调用线程 `Pcan_Write` 请求后等待 RX 线程投递的完成事件（事件+结果槽，超时可配默认 1000ms，块传输期放宽） |
| `fw_upgrade.{h,c}` | CiA 302-2 固件下载流程（见 §5）+ MCUboot 镜像头校验（magic 0x96F3B83D、hdr TLV info 0x6907；参考 fw_image.c，不做 keyhash 预检——设备端不校验） |
| `monitor_tab.{h,c}` | 监控页 UI（见 §6.1） |
| `od_tab.{h,c}` | OD 调试页 UI（见 §6.2） |
| `upgrade_tab.{h,c}` | 固件升级页 UI（见 §6.3），worker 线程 + `WM_APP_UPG_PROGRESS/LOG/DONE` 三消息协议 |

目录：`include/`、`src/`、`resources/`（resource.rc + app.ico + gen_icon.py 占位图标）、`tools/`（build.bat）、`docs/superpowers/`、`out/`+`build/`（gitignore）。

## 3. 线程与并发模型

- **UI 线程**：全部窗口消息；短 SDO 操作（expedited 读写）允许 UI 线程同步调用（超时 1s，不卡顿感知）。
- **CAN RX 线程**（canopen_master 内，连接时创建）：唯一 `Pcan_Read` 消费者；分发后各走无锁路径——SDO 响应写入 per-call 结果槽并 SetEvent；TPDO/心跳写入双缓存结构（UI 侧 WM_TIMER 200ms 拉取 + 变更时 PostMessage 提示）；EMCY/异常 PostMessage 日志字符串。
- **FW worker 线程**（upgrade_tab CreateThread）：执行块下载长任务；仅经 `WM_APP_UPG_PROGRESS`（wParam=0-100，lParam=阶段码）、`WM_APP_UPG_LOG`（lParam=堆字符串指针，UI 消费后 free）、`WM_APP_UPG_DONE`（wParam=1 成功）与 UI 通信；取消用 `volatile LONG` + InterlockedExchange；WM_DESTROY 走参考仓的"有界等待"防 use-after-free。
- PCAN-Basic 句柄跨线程 `CAN_Write`(UI/worker) 与 `CAN_Read`(RX 线程) 并发安全（官方文档保证）。
- SDO 并发约束：同一时刻只允许一个在途 SDO 请求（UI 单线程发起 + worker 前置检查，无需锁队列；进入固件下载后 UI 禁用 OD/监控的手动 SDO 按钮）。

## 4. SDO 客户端（三模式）

COB：请求 `0x600+节点号`，响应 `0x580+节点号`。所有多字节载荷小端。

1. **Expedited**（≤4B）：读=发起 0x40（index/sub LE，F=0 size 指示）；写=0x23/0x2F（n 指示字节）。响应 0x43/0x60。超时 1000ms，3 次重试后报错（对齐 python 工具体验）。
2. **Segmented**：读字符串（如 0x1008/0x1009/0x100A）——0x40 起始（响应 0x41 带 size），后续 0x60/0x70 toggle 位交替收段；写同理 0x21 起 + 0x00-0x7x 段。缓冲上限 256B（本设备最长对象即版本串）。
3. **块下载**（固件通道，0x1F50:0）：
   - 初始化：cmd 0xC2（带 3 字节 size 指示）+ index/sub + crc 支持 + data-size LE32；响应 0xA4（device sc/index/byte，确认 device 可用块大小，本设备=127 帧/子块，缓冲 900B）。
   - 数据：每子块至多 `sc` 帧序号 1..n 的 0xC1 连续帧 + 0xA2 确认（回 ack seq）；帧间不停等（PCAN 队列自然节流），每子块后等确认再发下一块。
   - 结束：0xA1 + CRC16-CCITT（poly 0x1021 init 0，对全数据）小端，n=0 尾长指示；响应 0xA1。
   - 任一步响应超时 5000ms（设备侧含 flash 懒擦尖峰）。
   - **契约注意（设备端已验证事实）**：0x1F50/0x1F51 是 VAR（子索引 0）；服务端在传输中回 PARTIAL 语义由协议层吸收；写 0x1F51:0=0 时设备会预擦 slot1 尾部（约 100ms，应答稍慢）。

## 5. 固件升级流程（fw_upgrade）

1. 选文件（GetOpenFileNameW *.bin）→ 读全量入堆 → MCUboot 头校验（magic/hdr_size/img_size/TLV info magic），失败拒绝并日志。
2. 读当前版本（SDO 读 0x100A，segmented）缓存为旧版本。
3. 写 `0x1F51:0 = 0`（expedited u32）——设备复位下载状态机 + 预擦 trailer。
4. SDO 块下载镜像到 `0x1F50:0`，进度 0-90%（进度回调驱动 WM_APP_UPG_PROGRESS）。
5. 写 `0x1F51:0 = 1`（expedited u32）——设备 flush + boot_request_upgrade + 500ms 后重启。
6. 等待离线：心跳监视判定离线（心跳消失 >3 周期）或最长 10s；然后等待上线（心跳恢复）+ MCUboot swap 10-30s，阶段文字"等待设备重启/交换"（进度 90-99%）。
7. 上线后读 0x100A：与旧版本不同 或 曾见离线 → 成功；显示"旧 → 新"对比（进度 100）。持续 60s 未上线 → 失败（日志给出排查提示：镜像签名/密钥不匹配时 MCUboot 会回滚，版本不变）。
8. 全程可取消（中断块传输即中止；设备端靠下次 0x1F51=0 复位，无害）。

## 6. 三个 Tab

### 6.1 监控（monitor_tab，1xxx）

- 顶部连接组：通道下拉（自动扫描 + 刷新按钮）、波特率下拉（默认 250k，BTR 表）、节点号 Edit（默认 10，1-127）、连接/断开按钮、状态指示（已连接/心跳在线 LED——300ms 内有心跳为绿，超时变红并显示"离线"）。
- 信息组：设备版本（0x100A，连接时读一次 + 手动刷新）、NMT 状态（由心跳 byte0 语义化：05 运行/04 停止/7F 预运行）、心跳周期显示（实测两次心跳间隔）。
- NMT 控制组：启动(01)/停止(02)/复位节点(81)/复位通信(82) 四按钮。
- IO 组：AI×4 数值面板（TPDO1 解包 i16，标注 0.01mA/0.01V 语义）；DI×16 LED（TPDO2 前 2B 位图，绿=ON）；DO×8 按钮（点击翻转：读当前 DO 位图 → 翻转位 → RPDO1 发送；DO 状态由 TPDO2 后 2B 回显）。TPDO 数据 UI 刷新：WM_TIMER 200ms 拉取双缓存 + 收到变更通知立即刷。

### 6.2 OD 调试（od_tab，2xxx）

- 预设对象 ListView（report 四列：Index:Sub / 名称 / 值 / 备注）：0x1000 设备类型、0x1008/1009/100A 字符串、0x1017 心跳时间、0x1018:1-4 身份、0x2000:1-4 AI、0x2001 DI、0x2002 DO、0x2004:1-6 配置（值语义化：使能位图十六进制/间隔 ms/触发写 1）、0x1F51 固件状态（0-4 语义化 IDLE/READY/STREAMING/CONFIRMED/ERROR）。双击行按对象类型调起读或写（触发类提示确认）。
- 手动区：index/sub/value 输入 + 读/写按钮（自动选 expedited/segmented）。
- 日志框：带时间戳的读写记录与 abort 码解释（0x06010002 只读、0x08000020 传输失败等常用码）。

### 6.3 固件升级（upgrade_tab，3xxx）

对齐 io-edge-hub 升级页裁剪版：镜像路径+浏览、头校验结果显示（大小/版本字段）、升级按钮、进度条+阶段文字、取消按钮、日志框、完成后版本对比文字。升级期间禁用其他 tab 的 SDO 操作（置灰监控/OD 页相关按钮）。

## 7. 构建体系

- `CMakeLists.txt`：cmake_minimum_required(3.25)、`project(canopen-io-tool VERSION 0.1.0 LANGUAGES C RC)`、C11、UNICODE/_UNICODE/_CRT_SECURE_NO_WARNINGS、WIN32 GUI 子系统、链接 `comctl32 comdlg32 gdi32 user32`；MinGW 分支 `-municode -finput-charset=UTF-8 -fexec-charset=GBK -mwindows -static-libgcc -s`，MSVC 分支 `/utf-8`；版本宏注入（APP_VERSION_* 双层字符串化）。
- `CMakePresets.json`（version 7）：configure `mingw`（Ninja，`build/`，x86_64-w64-mingw32-gcc/windres）/ `vs`（VS 生成器，`out/`）；build `mingw-release`/`mingw-debug`/`vs-release`/`vs-debug`；同名 workflow。
- `tools/build.bat`：vswhere 定位 VS → vcvars64 → cmake preset vs-release。
- `.gitignore`：`build/`、`out/`、`.zcode/`、`.superpowers/`、`*.exe`、`*.obj`、`*.o`。

## 8. 验收标准

1. `cmake --preset mingw` 与 `--preset vs` 配置 + release 构建零错误零警告；产物 `canopen-io-tool.exe` 双击启动，无 PCAN 硬件时报"未找到 PCANBasic.dll/设备"且不崩溃。
2. 真机（PCAN-USB 接入 Windows 且与 canopen-io 同总线，250k）：连接 2s 内心跳 LED 绿、NMT 状态"运行"；TPDO 订阅下 AI/DI/DO 实时刷新（DO 按钮→实际输出翻转且 TPDO2 回显）；NMT 停止后 TPDO 静默、心跳仍在。
3. OD 页：读 0x100A 版本串、读写 0x2002、改 0x2004:3 钳位回读、0x2004:5=1 保存后重启保持。
4. 升级页：选择 canopen-io 的 `zephyr.signed.bin` → 完整下载 → 设备 swap → 显示"旧 → 新"版本对比；中途取消后重跑成功。
5. 代码风格走查对齐 io-edge-hub（Tab 缩进/命名/中文注释/日志范式）。

## 9. 风险与开放问题

| 风险 | 缓解 |
|---|---|
| SDO 块传输客户端为新实现（设备端已验证，客户端首次写） | 契约细节来自已验证的 python-canopen 交互与 CO_SDOserver 源码；真机联调覆盖整包下载与中断重试；分段模式作为应急读通道 |
| Windows 本机当前无 PCAN 硬件（PCAN 在 Linux 测试机） | 验收 1 无硬件冒烟先行；真机联调由用户择机（或把 PCAN 挪到 Windows / 借用第二只）；协议层与 UI 层分离，便于无硬件自测 |
| PCAN 驱动版本差异（BTR 表/结构布局） | 沿用参考仓在真机上已验证的精简结构与 0x011C BTR |
| MinGW GBK exec-charset 与源码 UTF-8 中文 | 沿用参考仓同款 flag 组合（已验证） |
