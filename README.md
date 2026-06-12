# esp_wake

esp_wake 是一个基于 ESP-IDF 的 ESP32 远程唤醒/按键触发项目。
设备通过 WiFi 接入 MQTT，收到控制消息后以 BLE HID 键盘方式向已连接主机发送一次空格键，可用于远程唤醒或简单按键触发场景。

## 功能特性

- 支持 ESP32-C3 和 ESP32-S3。
- 作为 BLE HID 键盘工作，蓝牙设备名为 `esp_wake`。
- 通过 WiFi 连接 MQTT 服务器，订阅控制主题。
- 收到 MQTT 消息 `on` 后发送一次空格键。
- 执行后自动向 `<订阅主题>/up` 发布 `off`。
- 支持 AP 网页配置 WiFi 和 MQTT 参数。
- WiFi 与 MQTT 配置保存到 NVS，重启后自动使用。
- 长按 BOOT 可强制进入 AP 配置模式，且不清除已有配置。
- AP 配置页面会回填上一次保存的配置，便于修改。
- WiFi 和 MQTT 断开后会自动尝试重连。
- LED 显示当前 WiFi / MQTT 状态。

## 硬件支持

| 项目 | 说明 |
| --- | --- |
| 支持芯片 | ESP32-C3 / ESP32-S3 |
| LED GPIO | GPIO 8 |
| BOOT GPIO | GPIO 9 |
| BLE 设备名 | `esp_wake` |

> GPIO 定义可在 `components/app_config/include/app_config.h` 中修改。

## 默认参数

| 项目 | 默认值 / 说明 |
| --- | --- |
| 配网热点 SSID | `esp_wake` |
| 配网热点密码 | `12345678` |
| 配网页面地址 | `http://192.168.4.1/` |
| MQTT 服务器 | `bemfa.com:9501` |
| MQTT Client ID | 通过网页配置 |
| MQTT 订阅主题 | 通过网页配置 |
| MQTT 上报主题 | 自动使用 `<订阅主题>/up` |
| BLE 配对码 | `123456` |

## 工作流程

1. 设备启动后读取 NVS 中保存的 WiFi 和 MQTT 配置。
2. 如果配置不完整，或检测到强制配置标记，则进入 AP 配置模式。
3. 配置完整时，设备连接 WiFi。
4. WiFi 连接成功后启动 MQTT 客户端。
5. MQTT 连接成功后订阅配置的主题。
6. 收到 `on` 后，通过 BLE HID 向主机发送一次空格键。
7. 发送完成后，向 `<订阅主题>/up` 发布 `off`。

## 快速开始

### 环境要求

- ESP-IDF v5.5.4
- ESP32-C3 或 ESP32-S3 开发板
- 已正确配置 ESP-IDF 命令行环境

以下命令请在已加载 ESP-IDF 环境的终端中执行。

### 编译

编译当前目标：

```powershell
idf.py build
```

指定目标芯片编译：

```powershell
idf.py -DIDF_TARGET=esp32c3 fullclean build
idf.py -DIDF_TARGET=esp32s3 fullclean build
```

### 烧录与监视

```powershell
idf.py -p COMx flash monitor
```

其中 `COMx` 请替换为实际串口号。

## 设备配置

### 首次配置

首次启动时，如果设备没有保存完整的 WiFi / MQTT 配置，会自动进入 AP 配置模式。

1. 给设备上电。
2. 使用手机或电脑连接热点 `esp_wake`。
3. 输入热点密码 `12345678`。
4. 浏览器打开 `http://192.168.4.1/`。
5. 填写以下配置：
   - WiFi SSID
   - WiFi Password
   - MQTT Client ID
   - MQTT Sub Topic
6. 点击 **Save & Reboot**。
7. 设备保存配置后自动重启，并尝试连接 WiFi 和 MQTT。

> 如果目标 WiFi 是开放网络，WiFi Password 可以留空。

### 修改已有配置

如果需要修改 WiFi 或 MQTT 参数，可以长按 BOOT 按键约 5 秒。

1. 设备检测到长按后会设置强制配置标记并重启。
2. 重启后直接进入 AP 配置模式。
3. 连接热点 `esp_wake`，打开 `http://192.168.4.1/`。
4. 页面会自动回填上一次保存的配置，包括 WiFi 密码明文。
5. 修改需要变更的字段后点击 **Save & Reboot**。
6. 保存成功后设备会清除强制配置标记并重启。
7. 下次启动时设备恢复正常连接 WiFi 和 MQTT。

> 长按 BOOT 不会删除已有配置，只是让设备下次启动进入 AP 配置模式。

## MQTT 协议

### 控制指令

向配置的 MQTT 订阅主题发布：

```text
主题：your_topic
内容：on
```

设备收到 `on` 后，会通过 BLE HID 发送一次空格键。

### 状态回传

设备执行完按键动作后，会向订阅主题后追加 `/up` 的主题发布 `off`：

```text
主题：your_topic/up
内容：off
```

也就是说，如果订阅主题配置为：

```text
your_topic
```

则上报主题固定为：

```text
your_topic/up
```

## 蓝牙配对

1. 在需要被唤醒或控制的主机上打开蓝牙。
2. 搜索并连接蓝牙设备 `esp_wake`。
3. 如系统要求输入配对码，使用 `123456`。
4. 配对完成后，设备会作为蓝牙键盘使用。

## 按键与指示灯

### BOOT 按键

| 操作 | 行为 |
| --- | --- |
| 长按约 5 秒 | 设置强制配置标记并重启，进入 AP 配置模式 |

### LED 状态

| 状态 | 指示灯表现 |
| --- | --- |
| WiFi 连接中 | 快闪 |
| AP 配置模式 | 慢闪 |
| WiFi 已连接且 MQTT 已连接 | 常亮 |
| 空闲 / 未连接 | 熄灭 |

## 配置存储

设备使用 NVS 保存运行配置：

| 配置项 | 说明 |
| --- | --- |
| `wifi_ssid` | WiFi SSID |
| `wifi_pass` | WiFi 密码，可为空 |
| `mqtt_client_id` | MQTT Client ID / 私钥 |
| `mqtt_sub_topic` | MQTT 订阅主题 |
| `force_ap` | 强制进入 AP 配置模式标记，保存配置成功后自动清除 |

启动时，如果存在 `force_ap`，或者 WiFi / MQTT 配置不完整，设备会进入 AP 配置模式。

## 项目配置

常用配置位置：

| 文件 | 说明 |
| --- | --- |
| `components/app_config/include/app_config.h` | AP、GPIO、MQTT 服务器等固定配置 |
| `sdkconfig.defaults` | 通用 ESP-IDF 默认配置 |
| `sdkconfig.defaults.esp32c3` | ESP32-C3 默认配置 |
| `sdkconfig.defaults.esp32s3` | ESP32-S3 默认配置 |

`sdkconfig` 是 ESP-IDF 自动生成文件，不建议直接提交或手动维护。需要调整默认配置时，优先修改 `sdkconfig.defaults*`。

## 已知问题

- ESP32 的 WiFi 和蓝牙共用射频资源/天线，BLE HID 工作时可能会影响 WiFi 稳定性。
- 在部分路由器环境下，设备可能会被路由器踢下线并触发 WiFi 重连。
- 当前程序已包含 WiFi / MQTT 自动重连逻辑，但该问题仍可能与路由器兼容性、信道环境、蓝牙连接状态和 ESP-IDF 共存策略有关。
- 如果你对 ESP32 WiFi / Bluetooth coexistence 有经验，欢迎提交 Issue 或 PR 协助改进。

## 注意事项

- MQTT Client ID / 私钥不会写死在代码中，需要通过 AP 配置页面填写。
- AP 配置页面会明文回填 WiFi 密码，请只在可信环境中使用。
- 默认 AP 密码 `12345678` 和 BLE 配对码 `123456` 适合开发测试，公开部署前建议修改。
- 当前 MQTT 上报主题不单独配置，固定为 `<订阅主题>/up`。
- 如果修改 `sdkconfig.defaults*` 后配置未生效，可删除自动生成的 `sdkconfig` 后重新构建。
