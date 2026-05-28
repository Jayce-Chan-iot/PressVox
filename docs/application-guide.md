# PressVox Server 应用指南

如何在 macOS / Windows 上安装、配置、运行  PressVox PC 端服务。

## 环境要求

| 项目 | 最低版本 |
|------|----------|
| Python | 3.9+ |
| pip | 23.0+ |
| 操作系统 | macOS 14+ (Apple Silicon) 或 Windows 10+ |

macOS 需要授予终端 **辅助功能权限**（pyautogui 模拟键盘输入），路径：系统设置 → 隐私与安全性 → 辅助功能。

## 安装

```bash
cd  PressVox 

# 通用依赖（FastAPI, uvicorn, pyautogui, pyyaml, pygetwindow 等）
pip3 install -r server/requirements.txt

# Whisper 引擎（按平台二选一）

# macOS（Apple Silicon）
pip3 install 'mlx-whisper[mlx]'

# Windows（NVIDIA GPU）
pip3 install faster-whisper
```

## Whisper 引擎

服务端启动时自动探测，优先级：mlx-whisper → faster-whisper → OpenAI API。

| 优先级 | 引擎 | 适用平台 | 模型 |
|--------|------|----------|------|
| 1 | mlx-whisper | macOS (Apple Silicon) | `mlx-community/distil-large-v3` |
| 2 | faster-whisper | Windows (CUDA) / 跨平台 | `large-v3` (CTranslate2, float16) |
| 3 | OpenAI API | 跨平台（兜底） | `whisper-1` |

本地引擎都不可用时，设置 `OPENAI_API_KEY` 环境变量使用 API 兜底：

```bash
export OPENAI_API_KEY="sk-..."
```

## 启动

```bash
python3 -m server.main
```

启动成功后输出 `INFO:voxa: PressVox server ready, engine=mlx`。

| 端点 | 协议 | 地址 |
|------|------|------|
| WebSocket | ws:// | `0.0.0.0:8765/ws` |
| Health Check | HTTP GET | `http://0.0.0.0:8765/health` |

## 验证

```bash
# Health check
curl http://localhost:8765/health
# → {"status":"ok","engine":"mlx"}

# WebSocket 快速测试
echo '{"type":"start"}' | websocat ws://localhost:8765/ws
# → {"type":"status","state":"recording","session_id":"..."}
```

没有 `websocat` 可以用 Python 替代：

```bash
pip3 install websockets
python3 -c "
import asyncio, websockets, json
async def test():
    async with websockets.connect('ws://localhost:8765/ws') as ws:
        await ws.send(json.dumps({'type': 'start'}))
        print(await ws.recv())
asyncio.run(test())
"
```

## 配置

### 服务端参数

修改 [server/config.py](../server/config.py)：

| 常量 | 默认值 | 说明 |
|------|--------|------|
| `WS_PORT` | 8765 | WebSocket 监听端口 |
| `SILENCE_THRESHOLD` | 300 | RMS 静音阈值，值越大判定越宽容（环境噪音大时可调高） |
| `MIN_SILENCE_FRAMES` | 25 | 连续静音帧数 (25 × 20ms = 500ms)，越大语句切分越慢 |
| `STREAMING_POLL_MS` | 100 | 流式轮询间隔，越小响应越快但 CPU 开销越大 |
| `TYPEWRITE_INTERVAL` | 0.01 | 逐字输入间隔 (秒) |
| `TRANSCRIBE_TIMEOUT` | 60 | 单次转写超时 (秒) |
| `AGENT_TIMEOUT` | 120 | Agent CLI 调用超时 (秒) |

### 仪表盘（可选）

编辑 [server/config.yaml](../server/config.yaml) 启用仪表盘数据推送（窗口名 + Token 用量 → ESP32 LCD）。无此文件或 `ccswitch_db` 为空时自动禁用。

```yaml
# ccsswitch SQLite 数据库路径（用于读取 Token 用量）
#   macOS:  /Users/<用户名>/Library/Application Support/com.ccswitch.app/cc-switch.db
#   Windows: C:\\Users\\<用户名>\\AppData\\Roaming\\com.ccswitch.app\\cc-switch.db
ccswitch_db: "/path/to/cc-switch.db"

dashboard:
  daily_token_limit: 1000000   # 每日配额上限，0 = 无限制
  window_poll_sec: 1           # 窗口标题检测间隔 (秒)
  db_poll_sec: 2               # Token 数据查询间隔 (秒)
```

推送数据（通过现有 WebSocket，仅值变化时推送）：

| 消息类型 | 示例 | 推送时机 |
|---------|------|---------|
| `window_info` | `{"type":"window_info","name":"Claude Code"}` | 前台窗口切换时 |
| `token_usage` | `{"type":"token_usage","session_total":125000,"daily_total":450000,"daily_limit":1000000}` | Token 变化时 |

## 测试

```bash
python3 -m pytest server/tests/ -v
```

当前 52 个测试全部通过。

## 常见问题

### macOS 辅助功能权限

pyautogui 模拟键盘输入需要辅助功能权限。如果 typewrite 没反应：系统设置 → 隐私与安全性 → 辅助功能 → 勾选终端.app。

### 启动报 "No Whisper engine available"

安装对应平台的 Whisper 引擎，或设置 `OPENAI_API_KEY` 环境变量。

### faster-whisper 安装报错 (Windows)

确保已安装 CUDA 工具链。无 GPU 可用 CPU 模式：

```bash
pip3 install faster-whisper
# 自动使用 CPU 推理，速度较慢但可用
```

### 端口被占用

```bash
lsof -i :8765                    # 查看占用进程
# 或修改 config.py 中的 WS_PORT
```

## 与 ESP32 联调

1. PC 端启动服务：`python3 -m server.main`
2. 查看 PC 局域网 IP：`ifconfig | grep "inet "` (macOS) 或 `ipconfig` (Windows)
3. ESP32 固件配置 WebSocket 地址为 `ws://<PC_IP>:8765/ws`
4. 按 ESP32 的 BTN_START 开始录音，服务端返回 `{"type":"status","state":"recording",...}`
5. 开始说话，ESP32 持续推送 binary PCM 帧（20ms/帧）
6. 服务端实时检测语句边界，`partial_result` 推送 + typewrite 自动输入到 PC 光标位置

协议详情见 [protocol.md](protocol.md) (v1.3)。系统架构见 [architecture.md](architecture.md)。
