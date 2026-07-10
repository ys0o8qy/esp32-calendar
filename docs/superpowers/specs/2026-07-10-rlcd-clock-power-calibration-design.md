# RLCD 时钟首页、永久在线省电与温湿度校准设计

日期：2026-07-10

## 目标

将 Waveshare ESP32-S3-RLCD-4.2 的 400×300 首页改造成低干扰的常显时钟，只在正常状态展示时间、日期、温度和湿度；同时在 Wi-Fi、HTTP、ESP-Claw 和即时消息永久在线的前提下降低空闲功耗，并增加可在网页完成的 SHTC3 单点校准闭环。

本设计不把参考温湿度写死到 UI，也不承诺未经硬件功耗仪验证的具体 mA 降幅。

## 已确认的产品决策

- Wi-Fi 永久在线，不实现离线时钟模式、deep-sleep 或自动 light-sleep。
- 正常画面只显示日期、时间、温度和湿度。
- 异常时才显示一行状态原因。
- 温度保留一位小数，湿度显示整数百分比。
- 采用无边框居中布局。
- 校准由用户在网页输入同一时刻的参考温湿度，设备自动采样、计算并持久化偏移。
- 功耗实现采用“永久在线定向省电”，不采用仅改 UI 的低收益方案，也不裁掉 ESP-Claw 在线能力。

## 当前证据

### 页面

`components/calendar_home/src/calendar_ui.c` 当前每次更新先调用 `lv_obj_clean()`，再重建 Wi-Fi、电量、日期、时间、助手卡、温湿度卡、待办、月历和底部状态栏。现有 `build-sim/calendar-render.png` 结构正常，但右侧空待办与密集月历占据主要面积，不符合四项信息的目标。

### 功耗

- `calendar_home.c` 的 LVGL tick 每 5 ms 触发，任务每 10 ms 唤醒。
- 实际模型刷新间隔由 `sdkconfig.defaults` 配置为 30 秒。
- 当前 24 行局部缓冲会让 LVGL 一次整屏重绘产生多次 flush；Waveshare 驱动每次 flush 都发送完整 15 KB 1bpp 帧。
- Emote 以 10 FPS 常驻渲染，即使日历持有显示权也继续执行。
- CPU 固定 240 MHz，`CONFIG_PM_ENABLE` 未启用。
- Wi-Fi 默认以 `ap_behavior=keep` 保持 APSTA。
- SHTC3 正常路径会在采样后休眠，但中途错误可能在发送休眠命令前返回。

### 传感器

`calendar_board_data.c` 已使用 SHTC3 标准链路：唤醒、发送 `0x7866`、读取 6 字节、CRC 校验、按数据手册公式换算。当前没有校准参数、成功路径原始值诊断或采样聚合，浮点温度在进入 UI 模型时即被取整。

## 页面设计

### 正常状态

屏幕采用 16 px 安全边距和无卡片背景：

- 日期：`x=16, y=18, w=368, h=22`，居中显示 `周五 · 7月10日`。
- 时间：`x=16, y=58, w=368, h=86`，居中显示 `10:28`，不显示秒。
- 分隔线：`x=24, y=174, w=352, h=1`。
- 传感器区域：`y=190..268`，左右等宽。
  - 左侧显示标签“温度”和数值 `27.1°C`。
  - 右侧显示标签“湿度”和数值 `76%`。
- 异常行：`x=16, y=278, w=368, h=18`；正常时隐藏且不绘制任何内容。

页面不显示日历、待办、助手状态、Wi-Fi、电量、RTC、SHTC3 名称或常驻状态栏。

### 字体

- 新增 `calendar_font_digits_96`，覆盖 `0123456789:-`，用于主时间。
- 新增 `calendar_font_digits_40`，覆盖 `0123456789.-%°C`，用于温湿度。
- 日期、标签和异常提示继续使用仓库已有中文字体；若 16 px 在最终 RLCD render 中层级过弱，只调整该字体变体，不改变布局结构。
- 旧的 48/28 数字字体在确认无其他消费者后删除，避免保留未使用字模。

### 异常状态

- 时间无效：主时间显示 `--:--`，异常行加入“时间未同步”。
- SHTC3 读取无效：温湿度显示 `--`，异常行加入“传感器异常”。
- Wi-Fi 断开：日期、时间和传感器继续显示，异常行加入“WiFi 未连接”。
- 多个异常同时发生时，按“时间、传感器、Wi-Fi”的固定顺序用 ` · ` 连接，不循环、不闪烁。

## 运行与功耗设计

### 永久在线策略

- 保留 Wi-Fi STA、HTTP server、ESP-Claw、scheduler 和已配置的即时消息能力。
- 设置 `WIFI_PS_MIN_MODEM`，避免最大省电模式带来的额外在线延迟。
- 启用 ESP-IDF power management，最大频率 240 MHz、最小频率 80 MHz，`light_sleep_enable=false`。
- STA 获取 IP 后切换到 STA-only；连续重连失败后沿用现有 `wifi_manager` 回退逻辑重新开放配网 AP。
- 产品配置强制使用 `close_on_sta` 行为，避免旧 NVS 中的默认 `keep` 让 APSTA 长期驻留。
- 关闭 `CONFIG_APP_CLAW_ENABLE_EMOTE`，使 `app_claw_ui_start()` 成为 no-op；ESP-Claw core 和网络能力不受影响。

CPU/Wi-Fi 策略封装到新组件 `components/calendar_power_policy`：

- `calendar_power_policy_init_cpu()` 配置动态频率。
- `calendar_power_policy_apply_wifi()` 在 Wi-Fi driver 启动后设置 modem sleep。
- 失败时记录明确日志并继续启动，不让省电策略阻断基本时钟功能。

### 事件驱动刷新

`calendar_home` 继续拥有 LVGL 和 SHTC3/RTC 的调度权，但改为队列/通知驱动：

- 启动时立即读取一次时间和传感器。
- 时间更新严格对齐下一分钟边界。
- 温湿度正常采样周期为 5 分钟。
- 单次传感器失败后以 30 秒、60 秒重试两次，之后恢复 5 分钟周期。
- Wi-Fi 状态改变、校准命令或显示所有权改变时通过通知唤醒。
- 空闲时不再存在 5 ms tick timer 或 10 ms 轮询循环。
- 页面没有动画；LVGL 只在模型文本实际变化时执行一次刷新。

### 单次物理帧提交

固件使用一个 400×300 RGB565 全屏 LVGL buffer，共 240 KB，优先分配在 PSRAM，并设置 `LV_DISPLAY_RENDER_MODE_FULL`。一次 UI transaction 因此只产生一次 `esp_lcd_panel_draw_bitmap()`，Waveshare 驱动只发送一次 15 KB 物理帧。

这在实现上完成了“更新渲染内存”和“提交 RLCD”分离，同时避免新增 calendar_home 到 Waveshare 私有驱动 API 的耦合。PSRAM 分配失败时启动失败并给出明确错误，不静默回退到会重复发送完整帧的局部模式。

### 诊断计数

`calendar_home` 维护以下单调计数：

- task wake 次数
- model 更新次数
- SHTC3 采样次数与失败次数
- LVGL render 次数
- RLCD frame commit 次数

计数通过只读状态接口查询，不增加周期日志任务。验收要求正常运行时每分钟最多一次时间 render，每次 render 恰好一次物理帧提交。

## 温湿度校准设计

### 数据顺序

`SHTC3 raw word → 数据手册换算 → 单点偏移 → RH 0..100 clamp → UI 格式化`

标准换算公式保持不变；持久化的是偏移，不是用户输入的参考值。

### 校准流程

网页“环境传感器校准”区域提供参考温度、参考湿度、开始校准和恢复出厂校准：

1. 用户把参考仪表与设备放在同一位置，并输入当时的参考值。
2. Web API 把校准命令放入 `calendar_home` 队列，HTTP 请求不阻塞 30 秒。
3. `calendar_home` 在约 30 秒内采集 12 次，每次采样后发送 SHTC3 sleep。
4. 分别丢弃温度和湿度的最高、最低样本，对剩余 10 个样本求平均。
5. 计算参考值与未校准平均值的差，量化为十分之一单位。
6. 仅在完整校验通过后原子保存两个偏移，并立即刷新首页。

校准期间正常的 5 分钟采样暂停，避免 I2C 并发。校准任务完成或失败后恢复原调度。

### 校验规则

- 参考温度范围：`-20.0..60.0°C`。
- 参考湿度范围：`0..100%`。
- 12 次样本温度极差不得超过 `1.0°C`。
- 12 次样本湿度极差不得超过 `5.0%`。
- 计算出的温度偏移范围：`-10.0..10.0°C`。
- 计算出的湿度偏移范围：`-25.0..25.0%`。
- 任一读取、CRC、范围或持久化步骤失败时保留上一次有效偏移。
- 同一时间只允许一个校准任务。

### 持久化与接口

`app_config_t` 增加两个字符串字段，由边界层严格解析成 `int16_t` 十分之一单位；NVS 使用不超过 15 字符的 key：

- `sens_t_off`
- `sens_h_off`

缺失或非法值回退到零偏移并记录警告。恢复出厂校准把两个偏移原子重置为零。

HTTP service 增加三个回调，不让 server 直接访问 I2C：

- 开始校准
- 查询校准状态
- 重置校准

Web 前端显示阶段、已采样数量、未校准平均值、最终偏移和错误原因。

用户此前给出的 `27.1°C / 76%` 仅作为交互示例；新版固件运行后必须重新录入同一时刻的参考值。

## 模块边界

### `calendar_ui`

只创建和更新日期、时间、温度、湿度与异常提示的 LVGL 对象。对象只创建一次，setter 在格式化文本未变化时不触发 invalidation。

### `calendar_model`

保留日期时间、时间有效性、温度十分之一、湿度整数、传感器有效性、Wi-Fi 连接状态和异常位。删除月历事件、ISO 周、助手卡、电量和待办相关首页字段与 helper。

### `calendar_board_data`

负责 RTC 与 SHTC3 的硬件事务、CRC 和数据手册换算。成功日志可按调试级别输出 raw word 与未校准浮点值。所有 wake 后的退出路径都通过统一 cleanup 尝试发送 sleep。

### `calendar_sensor_calibration`

纯逻辑模块，负责偏移解析、样本聚合、极差与范围校验、偏移计算和应用。它不读取 I2C、不调用 HTTP、不直接读写 LVGL。

### `calendar_power_policy`

封装 CPU DFS 和 Wi-Fi modem-sleep，不依赖 UI 或传感器。

### `http_server` 与 `main`

`http_server` 只处理输入、输出和异步状态；`main` 负责把 app_config、calibration callbacks、power policy 与 calendar_home 接线。

## 错误处理

- 页面初始化失败：返回明确 `esp_err_t`，不启动半初始化 UI task。
- PM 或 Wi-Fi power-save 设置失败：记录警告并继续以功能优先模式运行。
- SHTC3 失败：保证 sleep cleanup，显示无效状态并按退避重试。
- Wi-Fi 失败：系统时间与 RTC/SHTC3 继续运行，复用现有重连和 AP fallback。
- 校准失败：保留旧配置并返回结构化错误；不产生部分写入。
- 全屏 PSRAM buffer 分配失败：明确失败，避免退回重复整帧传输而让功耗目标失真。

## 测试与验收

### 自动测试

- 更新 `tests/test_calendar_ui_layout.py`：断言无日历、待办、助手和常驻状态；断言无边框布局、异常行和新字体。
- 更新字体生成测试：覆盖 `calendar_font_digits_96`、`calendar_font_digits_40`、小数点、摄氏度和百分号。
- C 测试覆盖温度十分之一格式、异常状态组合和简化后的 model。
- C 测试覆盖 12 样本 trimmed mean、偏移、极差、范围、RH clamp、零偏移与 reset。
- 配置测试覆盖缺失、非法、越界、保存与重启加载。
- board-data contract 覆盖 wake 后所有失败路径均进入 sleep cleanup。
- 调度 contract 覆盖分钟边界、5 分钟采样、退避重试和单一校准任务。
- 功耗 contract 覆盖 Emote 禁用、PM 启用、Wi-Fi MIN_MODEM、无 10 ms 轮询和单 render/单 commit。

### 仓库验证

依次执行：

1. `python3 -m unittest discover -s tests`
2. `cmake -S tests -B build-tests && cmake --build build-tests && ctest --test-dir build-tests --output-on-failure`
3. `python3 scripts/generate-zh-font.py`
4. `python3 scripts/check-font-coverage.py`
5. `./scripts/dev-verify.sh --esp32`
6. `./scripts/render-check.sh build-sim/calendar-render.png`

最后人工检查 PNG 的字重、层级、居中、基线、间距、边界、缺字、碰撞和异常提示。正常画面必须只出现四项核心信息。

### 硬件验收

- STA 保持在线，HTTP、ESP-Claw 与即时消息仍可用。
- STA 正常时 SoftAP 关闭，连续失败后配网 AP 能恢复。
- 页面分钟切换准确，传感器按 5 分钟更新。
- 校准偏移重启后保持，reset 后恢复零偏移。
- 通过诊断计数证明没有 10 ms UI 轮询，且一次 render 只有一次 frame commit。
- 使用外部功耗仪比较相同 Wi-Fi、亮屏和业务条件下的修改前后平均电流；没有实测数据时只报告结构性优化，不声称具体节省比例。

## 非目标

- Wi-Fi 定时断开、deep-sleep、自动 light-sleep 或电池寿命估算。
- 多点 gain/offset 拟合、湿度滞后模型或温度交叉补偿。
- 秒钟、日历、待办、助手动画、电池百分比和常驻网络图标。
- 用 `27.1°C / 76%` 直接生成固定偏移。
