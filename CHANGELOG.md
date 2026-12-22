# 变更记录

本工程按语义化版本管理：`MAJOR.MINOR.PATCH`。

- `MAJOR`：不兼容的数据模型或接口变更；
- `MINOR`：向后兼容的新功能；
- `PATCH`：缺陷修复、文档修正与构建脚本调整。

---

## [v1.2.2] - 2026-12-18

### Fixed（静默总线误复位问题）

- 修复 `CANParse_Task` 使用 `portMAX_DELAY` 无限阻塞取帧的问题：换成真实 CAN 后，车辆静止、总线长时间无报文时本任务无法上报心跳，看门狗会误判"任务卡死"而复位系统；
- 现在改为带 1s 超时的等待，且无论是否收到帧都上报心跳，把"任务活着但暂无数据"与"任务卡死"分开处理：数据停滞交给 `DATA_STALE` 告警提示，心跳停止才触发看门狗复位。

### Verification

- Keil UV4 编译校验：`0 Error(s), 0 Warning(s)`，`pro.axf`/`pro.hex` 均生成。

---

## [v1.2.1] - 2026-12-18

### Fixed（串口无输出问题）

- 修复 v1.2.0 开启栈溢出检测后，部分任务栈不足触发钩子自动复位、导致串口几乎无输出的问题；
- 统一加大各任务栈（`SENSOR` 768、`DISPLAY` 1024 等），为 `sprintf` 留足余量。

### Added

- 新增 `VEHICLE_DIAGNOSTIC_MODE` 诊断模式开关：可一键关闭看门狗与故障自动复位，保留串口现场用于定位启动问题；
- 启动阶段新增 `BOOT CHECK` 自检打印（堆剩余、诊断模式状态）；
- 故障钩子在诊断模式下停机而非复位，便于抓取异常现场。

### Changed

- 项目定位统一调整为"面向商业应用的高可靠嵌入式数据监控终端"，README / 简历条目 / 源码注释同步更新，保留客观事实边界。

### Verification

- Keil UV4 编译校验：`0 Error(s), 0 Warning(s)`，`pro.axf`/`pro.hex` 均生成。

---

## [v1.2.0] - 2026-12-18

### Added（可靠性与容错）

- 新增 `HARDWARE/watchdog.c/.h`：IWDG 独立看门狗 + 软件心跳健康监控，关键任务卡死时停止喂狗自动复位；
- 新增 `VEHICLE_ALARM_DATA_STALE` 数据陈旧告警，CAN/传感器停更时显式报警；
- 新增传感器连续失败计数、离线标志、成功时间戳，仪表盘输出 `SENSOR_HEALTH`；
- 开启 FreeRTOS 栈溢出检测（`configCHECK_FOR_STACK_OVERFLOW=2`）与 malloc 失败钩子；
- 新增 `docs/06-稳定性与容错设计.md`，含问题清单、机制说明与面试话术。

### Changed

- `USER/main.c::Sensor_Task`：ADC 等待由无限死等改为带超时；DHT11 增加有限重试与心跳上报；
- `HARDWARE/DHT11.c/.h`：重写为带电平超时 + 校验和验证的实现，区分"无应答/校验失败"错误码，读位时序修正；
- `HARDWARE/vehicle_data.c/.h`：`UpdateCabin` 增加成功/失败降级逻辑，`CheckAlarms` 增加离线与数据陈旧判断；
- 新增 `Watchdog_MonitorTask` 为最高优先级任务；
- `USER/pro.uvprojx`：加入 `watchdog.c` 与 `stm32f4xx_iwdg.c` 编译。

### Fixed

- 修复 DHT11 错误返回值与合法数据位 0 混淆、无校验导致坏数据污染状态的问题。

### Verification

- Keil UV4 编译校验：`0 Error(s), 0 Warning(s)`，`pro.axf`/`pro.hex` 均生成；
- 板级长期稳定性拷机（72h）尚未执行，属后续待办。

---

## [v1.1.0] - 2026-12-17

### Added

- 新增 `HARDWARE/version.h`，集中管理固件版本、构建日期和工程名称；
- 串口启动阶段打印 `FIRMWARE:` 与 `CONFIG:` 摘要，便于板级核对当前固件与配置；
- CAN 模拟队列增加 `QFULL` 发送失败计数，用于观察生产者/消费者速度不匹配；
- 新增 `tools/verify_build.ps1`，可一键复现 Keil 编译校验；
- 新增 `docs/05-工程化交付说明.md` 与 `CHANGELOG.md`，形成完整交付材料。

### Changed

- `USER/main.c` 仪表盘输出新增 `QFULL` 字段；
- `HARDWARE/can_sim.c` 中所有非阻塞发送统一走 `CanQueueSend()`，失败不再静默忽略；
- `README.md` 同步 v1.1 目录结构、启动输出和验证命令；
- `.gitignore` 补充 Keil 本地用户配置与调试配置忽略项。

### Verification

- 使用 Keil UV4 命令行完成编译校验；
- 校验标准：退出码 0、`0 Error(s), 0 Warning(s)`、`pro.axf` 与 `pro.hex` 均生成；
- 板级运行、云端 MQTT 和真实 CAN 未在本版本中验证，保持默认关闭/模拟状态。

---

## [v1.0.0] - 2026-12-17

### Added

- 基于 STM32F407 + FreeRTOS 的车载数据监控学习工程；
- 软件模拟 CAN 数据源 → FreeRTOS 队列 → CAN 帧解析 → `VehicleData_t` 状态快照；
- 互斥锁保护共享状态、阈值告警位图、告警环形日志、USART1 串口仪表盘；
- 预留 ESP8266 + MQTT 云端上报路径，默认关闭；
- 系统架构、学习路线、真实 CAN 扩展说明与简历写法文档。
