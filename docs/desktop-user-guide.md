# PressVox Desktop 使用指南

PressVox Desktop 是  PressVox AI 语音小键盘的上位机管理工具，运行在您的电脑上（macOS / Windows），通过图形界面来管理语音输入服务、查看 Token 用量、自定义按键功能和查看运行日志。

---

## 1. 认识 PressVox Desktop

### 它是什么？

PressVox Desktop 是一个桌面管理程序，负责：

- **启动和停止** 后台语音转写服务（PressVox Server）
- **显示 Token 用量** —— 您今天和当前会话消耗了多少 AI Token
- **自定义按键** —— 修改 ESP32 小键盘上单按、双击、长按三种操作分别触发什么动作
- **查看运行日志** —— 了解语音服务是否正常、有没有报错

### 系统托盘

PressVox Desktop 启动后，会在电脑右上角（macOS）或右下角（Windows）的系统托盘区域显示一个图标。**关闭主窗口不会退出程序**，它会继续在后台运行。

左键点击托盘图标 → 打开主窗口
右键点击托盘图标 → 弹出菜单：

| 菜单项 | 作用 |
|--------|------|
| Dashboard | 打开主窗口，显示仪表盘 |
| Stop Server | 停止后台语音转写服务 |
| Start Server | 启动后台语音转写服务 |
| Preferences... | 打开设置页面 |
| Quit PressVox | 完全退出程序（同时停止语音服务） |

---

## 2. 主窗口概览

打开 PressVox Desktop 后，您会看到一个 680×460 的窗口，分为三个区域：

```
┌──────────────────────────────────────────┐
│  ●  ●  ●   PressVox Desktop                  │   ← 标题栏
├──────┬───────────────────────────────────┤
│      │                                   │
│ 图标  │         内容区域                   │   ← 点左侧图标切换
│ 导航  │                                   │
│      │                                   │
├──────┴───────────────────────────────────┤
│  Server 状态  ·  ESP32 状态  ·  系统信息    │   ← 状态栏
└──────────────────────────────────────────┘
```

左侧是四个图标按钮，点击切换不同功能页面：

| 图标 | 页面 | 用途 |
|------|------|------|
| 📊 | Dashboard | 查看服务状态和 Token 用量 |
| 🎛️ | Buttons | 自定义按键功能 |
| 📜 | Logs | 查看运行日志 |
| ⚙️ | Settings | 修改配置参数 |

底部状态栏显示：Server 是否运行（绿灯/灰灯）、ESP32 是否在线（绿灯/灰灯）、当前操作系统。

---

## 3. Dashboard（仪表盘）

这是打开程序后的默认页面，展示最重要的信息。

### 3.1 服务状态卡片

显示后台语音转写服务的运行状态：

- **Server: Running（绿色）** —— 服务正常，可以开始使用语音输入
- **Server: Stopped（灰色）** —— 服务已停止，语音输入不可用

卡片上还会显示当前使用的转写引擎（如 mlx）和已运行时长。

### 3.2 Token 用量卡片

两张卡片分别显示：

| 卡片 | 含义 |
|------|------|
| Session | 当前会话累计使用的 Token 数 |
| Daily Usage | 今日累计使用的 Token 数 |

Daily Usage 卡片下方有一个进度条：
- **绿色** —— 用量正常
- **橙色** —— 用量超过 70%
- **红色** —— 用量超过 90%，接近每日配额上限

> **注意**：Token 用量数据需要配置 ccsswitch 数据库路径才能读取。如果卡片一直显示 0，请在设置页面配置数据库路径。

### 3.3 ESP32 状态

显示 ESP32 小键盘的在线状态。目前版本仅显示在线/离线，电量、Wi-Fi 信号等详细信息将在后续版本中提供。

---

## 4. Buttons（按键配置）

自定义 ESP32 小键盘上三种按键操作对应的功能。

### 三种按键操作

| 操作 | 触发方式 | 默认功能 |
|------|---------|---------|
| Short Press（短按） | 快速按下松开 | 切换录音（开始/停止） |
| Double Press（双击） | 快速连按两次 | Agent + Enter（转写后自动发送） |
| Long Press（长按） | 按住超过 2 秒 | 取消当前录音并丢弃 |

### 每个按键可以改成什么？

点击下拉菜单，七个选项：

| 选项 | 效果 |
|------|------|
| Toggle Recording | 未录音时开始，录音中停止（默认短按） |
| Start Only | 只开始录音，不停止 |
| Stop Only（no Enter） | 只停止录音，转写文字留在输入框等待确认 |
| Agent + Enter | 停止录音 → 转写 → 输入文字 → 自动按回车发送 |
| Cancel Recording | 取消录音，已录内容全部丢弃 |
| Custom Hotkey... | 自定义快捷键（后续版本支持） |
| Do Nothing | 禁用此按键操作 |

### 操作步骤

1. 点击左侧 🎛️ 图标进入按键配置页面
2. 在三个卡片中分别选择您想要的功能
3. 底部预览栏会实时显示当前配置："短按 → xxx | 双击 → xxx | 长按 → xxx"
4. 点击 **Save** 保存配置
5. 如需恢复默认设置，点击 **Reset to Default**

---

## 5. Logs（日志查看）

查看后台语音服务输出的运行日志，帮助了解程序运行状态或排查问题。

### 功能按钮

| 按钮 | 作用 |
|------|------|
| Live / Paused | 切换自动滚动：Live 时新日志自动滚到底部，Paused 时冻结不动 |
| ALL / INFO / WARN / ERROR | 按级别筛选日志 |
| 搜索框 | 输入关键字过滤，只显示包含关键字的行 |
| Copy | 复制全部可见日志 |
| Clear | 清空日志显示（不影响实际日志输出） |

### 日志级别说明

- **INFO（蓝色）** —— 正常信息，如"服务已启动"、"会话已开始"
- **WARN（黄色）** —— 警告信息，如"收到的数据太短"，不影响使用
- **ERROR（红色）** —— 错误信息，表示出现了问题

---

## 6. Settings（设置）

修改 PressVox Desktop 和后台服务的各项配置。

### 6.1 Daily Quota（每日配额）

| 设置项 | 说明 |
|--------|------|
| Daily Token Limit | 每日 Token 用量上限，达到后 Dashboard 进度条变红。设为 0 表示不限制 |

### 6.2 Server（服务端参数）

| 设置项 | 说明 |
|--------|------|
| Port | 服务端口号，默认 8765。**修改后需重启服务才能生效** |
| Whisper Engine | 语音转写引擎：Auto（自动选择）、mlx-whisper（macOS）、faster-whisper（Windows）、OpenAI API（需联网） |
| Silence Threshold | 静音检测灵敏度，默认 300。数值越小越敏感，说话停顿更容易触发断句 |

### 6.3 Startup（启动选项）

| 开关 | 说明 |
|------|------|
| Start server on app launch | 打开 PressVox Desktop 时自动启动后台语音服务 |
| Minimize to tray on close | 关闭主窗口时最小化到托盘而不是退出程序 |
| Launch on system startup | 开机自动启动 PressVox Desktop |

### 6.4 Appearance（外观）

| 设置项 | 说明 |
|--------|------|
| Theme | 界面主题：System（跟随系统）、Light（浅色）、Dark（深色） |

---

## 7. 日常使用流程

### 开始使用

1. 打开 PressVox Desktop
2. 确认左下角状态栏 Server 指示灯为绿色（如不是，点击托盘菜单的 Start Server）
3. 确保 ESP32 小键盘已通电并连接 Wi-Fi
4. 确认状态栏 ESP32 指示灯为绿色
5. 拿起小键盘，短按按键开始说话

### 暂时不用

- 关闭主窗口（程序继续在后台运行，托盘图标常驻）
- 需要重新打开时，点击托盘图标选 Dashboard，或左键单击托盘图标

### 完全退出

- 右键点击托盘图标 → Quit PressVox 
- 语音服务会同时停止

---

## 8. 常见问题

**Q: Dashboard 上 Token 用量一直显示 0？**

需要在 Settings 中配置 ccsswitch 的数据库路径。路径格式：
- macOS：`/Users/您的用户名/Library/Application Support/com.ccswitch.app/cc-switch.db`
- Windows：`C:\Users\您的用户名\AppData\Roaming\com.ccswitch.app\cc-switch.db`

**Q: 修改端口后语音输入不工作了？**

端口修改后需要重启后台服务才能生效。点击托盘菜单 Stop Server，再点击 Start Server。

**Q: 日志里出现红色的 ERROR？**

偶尔的 ERROR 不一定会影响使用（如网络波动导致的瞬时断连）。如果持续出现，请检查 ESP32 的 Wi-Fi 连接和电脑的防火墙设置。

**Q: 按键改完之后怎么恢复原来的设置？**

进入 Buttons 页面，点击 Reset to Default 按钮即可恢复出厂默认配置。
