# PressVox — 应用指南

> 最后更新：2026-05-30 | 固件版本：v1.0
> 硬件：Movecall Moji ESP32S3（N16R8：16MB Flash + 8MB Octal PSRAM）

## 环境要求

| 项目 | 说明 |
|------|------|
| ESP-IDF | v5.5.4（**必须使用 VSCode 扩展托管的安装**，路径 `~/.espressif/v5.5.4/esp-idf`） |
| Python | 3.11+ |
| 芯片 | ESP32-S3 |
| 操作系统 | macOS / Windows / Linux |

## 快速开始

### 1. 配置 Wi-Fi 和服务器

编辑 [firmware/main/app_config.h](../firmware/main/app_config.h)：

```c
#define WIFI_SSID           "你的WiFi名"
#define WIFI_PASSWORD       "你的WiFi密码"
#define WS_SERVER_IP        "你的PC_IP地址"   // 如 192.168.2.102
#define WS_SERVER_PORT      8765
```

获取本机局域网 IP：
- **macOS**：`ifconfig | grep "inet " | grep -v 127.0.0.1`
- **Windows**：`ipconfig | findstr "IPv4"`

### 2. 编译

```bash
# 使用 VSCode 托管的干净 ESP-IDF（重要！）
export IDF_PATH=~/.espressif/v5.5.4/esp-idf
source $IDF_PATH/export.sh
cd firmware
idf.py set-target esp32s3
idf.py build
```

**为什么必须用托管 ESP-IDF？** `~/esp/esp-idf` 手动 git clone 的仓库子模块可能处于 dirty 状态（7 个子模块 commit 不匹配，尤其是 `components/esp_wifi/lib`），导致 `esp_wifi_init` 返回 `ESP_ERR_INVALID_ARG` (0x102)。

### 3. 烧录

```bash
# 首次烧录建议擦除 Flash（NVS 可能有残留配置）
idf.py erase_flash
idf.py flash monitor
```

### 4. 启动 PC Server

```bash
cd server
python3 -m server.main
# → INFO: Uvicorn running on http://0.0.0.0:8765
```

---

## 按键操作

| 操作 | 时长 | 功能 | WebSocket 协议 |
|------|------|------|---------------|
| 短按第 1 次 | < 2s | 开始录音 | `{"type":"start"}` |
| 短按第 2 次 | < 2s | 停止录音 | `{"type":"stop"}` |
| 长按 | ≥ 2s | 触发回车键（Agent 执行） | `{"type":"agent","press":"enter"}` |

- 短按在 **START ↔ STOP** 之间交替切换
- **断连自动恢复**：录音中 WebSocket 断开 → 5 秒后自动重连 → 自动发送 start 恢复录音
- 无需双击操作

---

## LED 状态

| 模式 | 含义 |
|------|------|
| 快闪 3Hz | Wi-Fi 连接中 |
| 慢闪 1Hz | 空闲待机 |
| 常亮 | 录音中 |
| 双闪 | 转写中 |
| 急闪 10Hz ×5 | 错误（自动恢复空闲） |
| 灭 2s + 闪一次 | WebSocket 断线 |

---

## GC9A01 LCD 仪表盘

240×240 圆屏（SPI, LVGL v9.5）：

| 区域 | 内容 | 数据来源 |
|------|------|---------|
| 顶部 | 当前活跃窗口名（灰色小字） | Server 推送 `window_info` |
| 中央 | Session Token 消耗（白色大字） | Server 推送 `token_usage` |
| 底部弧环 | 日配额百分比（绿→橙→红） | Server 推送 `token_usage` |
| 弧环下方 | 已用 / 配额上限 | Server 推送 `token_usage` |

**录音指示器**：按下按键进入录音状态后，仪表盘全屏切换为绿色扩散波纹动画（3 环，品牌绿 `#00FF88`）+ "● REC" 指示文字。停止录音后自动恢复仪表盘。

---

## 音频规格

| 参数 | 值 |
|------|-----|
| 采样率 | 16000 Hz |
| 位深 | 16 bit signed int |
| 声道 | Mono |
| 帧长 | 20ms（320 samples = 640 bytes） |
| Ring Buffer | 10 帧 = 200ms（循环覆盖） |

---

## WebSocket 协议 v1.4

| 方向 | 格式 | 频率 |
|------|------|------|
| ESP32 → Server | **Binary**：`[4B session_id LE][640B PCM]` | 每 20ms |
| ESP32 → Server | **Text JSON**：`{"type":"start"/"stop"/"agent"/"telemetry"}` | 事件驱动 |
| ESP32 → Server | **Telemetry**：`{"type":"telemetry","uptime_s":N,"wifi_rssi":N,"fw_version":"v1.0"}` | 每 5s |
| Server → ESP32 | **Text JSON**：status / partial_result / result / window_info / token_usage / error | 事件驱动 |

详见 [protocol.md](protocol.md)。

---

## 故障排查

| 现象 | 原因 | 解决 |
|------|------|------|
| 启动后反复重启，PSRAM 报错 | PSRAM 模式不匹配 | sdkconfig 检查 `SPIRAM_MODE_OCT=y` + `SPIRAM_SPEED_40M=y` |
| `esp_wifi_init` 返回 `0x102` | ESP-IDF 子模块 dirty | 改用 `~/.espressif/v5.5.4/esp-idf` |
| LCD 不亮 | SPI 总线或初始化问题 | 确认 `SPI3_HOST`（非 SPI2）；BGR 字节序；`swap_bytes=1` |
| 音频服务器收不到数据 | `esp_codec_dev_read` 返回值 bug | 固件 v1.0 已修复：`ret >= 0` 替代 `ret > 0` |
| 启动后 `lv_theme_default_init` WDT | 默认主题太重在 `app_main` 上下文 | 固件已移除，改为手动设置样式 |
| I2C 通信失败 (`dev 0x18`) | ES8311 地址格式错误 | 使用 `0x30`（8-bit），驱动内部做 `>>1` → `0x18` |
| WebSocket 连接超时 | PC 防火墙或 IP 不对 | 检查 `app_config.h` 中 `WS_SERVER_IP`；检查 PC 防火墙 8765 端口 |
| 编译报 `OS adapter function version error` | v5.4 WiFi blob 与 v5.5 wpa_supplicant 不兼容 | 使用干净 ESP-IDF；弱符号桩函数已在 `wifi_mgr.c` 中提供 |
