# LCD 录音波纹指示器 — 设计规格

## 概述

在 GC9A01 240×240 圆屏上，当用户按下按键进入录音状态时，LCD 全屏切换为绿色扩散波纹动画 + "● REC" 指示文字，提供清晰的"正在录音"视觉反馈。录音停止后恢复原有仪表盘。

## 动画规格

| 参数 | 值 |
|------|-----|
| 风格 | 环形扩散波（Siri/雷达式），3 个圆环 |
| 圆环最大半径 | `[64, 96, 128]` px（内→外逐层增大） |
| 线宽 | 12 px |
| 颜色 | 起始 `#00FF88`（品牌绿），扩散中混合深绿 `#003322` |
| 透明度 | 起始 `opa: 60%` → 结束 `opa: 0%` |
| 周期 | scale 0→1.0 + 淡出，总时长 ~1.2s |
| 间隔 | 每 ~700ms 生成一个新环（第一环启动 700ms 后第二环，再 700ms 后第三环） |
| 循环 | 第三个环结束后重新开始，无限循环 |

## 中央指示器

- **绿点**：小圆形对象（~10px），颜色 `#00FF88`，`opa: 80%`
- **"REC" 文字**：`lv_label`，字体 `Montserrat 14`，颜色 `#00FF88`
- 两者水平排列，整体居中于屏幕 `(120, 120)`
- 始终可见，不随波纹淡出

## 屏幕模式

- **录音中**：`lv_obj_add_flag(hidden)` 隐藏仪表盘控件（窗口名、Token 数、弧线、百分比、配额），显示波纹 + REC
- **录音停止**：`lv_obj_remove_flag(hidden)` 恢复仪表盘，停止并隐藏波纹

## 技术实现

### 动画引擎

使用 LVGL 内置 `lv_anim_t`，不引入额外定时器：

```c
lv_anim_t anim;
lv_anim_init(&anim);
lv_anim_set_var(&anim, ring_obj);
lv_anim_set_values(&anim, LV_SCALE_NONE, 256);  // scale 0→1.0（LVGL scale=256 表示 100%）
lv_anim_set_time(&anim, 1200);
lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
lv_anim_set_exec_cb(&anim, ripple_anim_cb);  // 同时驱动 scale + opa
lv_anim_start(&anim);
```

### 圆环对象

使用 `lv_obj` 创建空心圆环：
```c
lv_obj_t *ring = lv_obj_create(parent);
lv_obj_set_size(ring, max_diameter, max_diameter);
lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
lv_obj_set_style_border_width(ring, 12, 0);
lv_obj_set_style_border_color(ring, color_green, 0);
lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);  // 透明填充
```

### 数据流

```
ws_client.c (s_recording 状态变化)
    ↓ xQueueSend(lcd_queue, LCD_UPDATE_RECORDING)
lcd.c (lcd_task, 新增 case LCD_UPDATE_RECORDING)
    ↓ lcd_ui_set_recording(bool)
lcd_ui.c (隐藏/显示仪表盘 + 启动/停止波纹动画)
```

### 文件变更

| 文件 | 变更 |
|------|------|
| `ws_client.h` | 枚举加 `LCD_UPDATE_RECORDING`，struct 加 `bool recording` |
| `lcd_ui.h` | 新增 `lcd_ui_set_recording(bool)` |
| `lcd_ui.c` | 波纹动画对象 + 中央指示器 + 仪表盘显隐 + 动画回调 |
| `lcd.c` | `lcd_task()` 新增 `LCD_UPDATE_RECORDING` case |
| `ws_client.c` | 4 处录音状态变化点发送 `LCD_UPDATE_RECORDING` |

### 状态变化点（ws_client.c）

1. **开始录音**：收到 `{"type":"status","state":"recording"}` → 发送 `recording=true`
2. **停止录音**：收到 `{"type":"status","state":"transcribing"}` → 发送 `recording=false`
3. **结果返回**：收到 `{"type":"result"}` → 发送 `recording=false`
4. **取消**：`CMD_CANCEL` / `CMD_STOP` / `CMD_AGENT` 处理中 → 发送 `recording=false`

## 性能考量

- 3 个圆环对象 + 1 个绿点 + 1 个标签 ≈ 5 个 LVGL 对象（极少）
- `lv_anim` 由 LVGL 内部 tick 驱动，无额外 FreeRTOS 任务
- 圆环使用纯色边框 + 透明背景，无位图渲染开销
- 40 MHz SPI 总线可轻松支撑 30fps 动画刷新

## 边界条件

- **圆屏安全区**：最大圆环半径 128px 在 240×240 方形画布内，但物理圆屏半径约 120px，最大环边缘会略微超出可视区（无影响，因为 opa 淡出时已经几乎不可见）
- **动画循环**：使用 `lv_anim_set_completed_cb()` 回调触发下一轮
- **快速切换**：`set_recording(false)` 立即停止所有动画并清理状态，避免在动画中切换导致的对象残留

## 参考

- Xiaozhi Moji 板级配置：`DISPLAY_OFFSET_X=0, DISPLAY_OFFSET_Y=0, DISPLAY_MIRROR_X=true, DISPLAY_MIRROR_Y=false`（[78/xiaozhi-esp32: movecall-moji-esp32s3/config.h](https://github.com/78/xiaozhi-esp32/blob/main/boards/movecall-moji-esp32s3/config.h)）
- GC9A01 驱动：`esp_lcd_gc9a01` 托管组件，`set_gap()` 默认 (0,0)
- 现有代码：[lcd.c](../firmware/main/lcd.c)、[lcd_ui.c](../firmware/main/lcd_ui.c)、[ws_client.c](../firmware/main/ws_client.c)
