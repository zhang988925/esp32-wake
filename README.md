# esp_wake 使用说明

## 1 功能特性

- **双芯片支持**：支持 ESP32-S3 和 ESP32-C3。
- **蓝牙 HID 键盘**：设备以 BLE HID 键盘形式广播，蓝牙设备名为 `esp_wake`。
- **远程唤醒/按键触发**：收到 MQTT 指令 `on` 后，通过蓝牙 HID 向已连接主机发送一次空格键。
- **MQTT 接入**：连接巴法云 MQTT 服务，通过网页配置 MQTT Client ID 和订阅主题。
- **自动状态回传**：执行空格键触发后，向订阅主题追加 `/up` 的上报主题发布 `off`。
- **WiFi + MQTT 配网**：首次启动、未保存 WiFi 配置或未保存 MQTT 配置时，自动进入 AP 配置模式。
- **网页配置**：手机或电脑连接设备热点后，可通过网页填写 WiFi SSID、WiFi 密码、MQTT Client ID 和 MQTT 订阅主题。
- **配置持久化**：WiFi 和 MQTT 信息保存到设备 NVS，重启后自动使用。
- **配置回填**：进入 AP 配置页面时会自动读取并明文显示上一次保存的配置，便于修改。
- **强制进入配置模式**：长按 BOOT 按键约 5 秒后，设备重启并进入 AP 配置模式，不清除已有配置。
- **自动重连**：WiFi 和 MQTT 断开后会自动尝试重连。
- **状态指示灯**：通过 LED 显示当前网络/MQTT 状态。

### 默认参数

| 项目 | 默认值 |
| --- | --- |
| BLE 设备名 | `esp_wake` |
| 配网热点 SSID | `esp_wake` |
| 配网热点密码 | `12345678` |
| 配网页面地址 | `http://192.168.4.1/` |
| MQTT 服务器 | `bemfa.com:9501` |
| MQTT Client ID | 通过配网页面填写 |
| MQTT 订阅主题 | 通过配网页面填写 |
| MQTT 上报主题 | 自动使用 `订阅主题/up` |
| LED GPIO | GPIO 8 |
| BOOT GPIO | GPIO 9 |

### 指示灯状态

| 状态 | 指示灯表现 |
| --- | --- |
| WiFi 连接中 | 快闪 |
| AP 配置模式 | 慢闪 |
| WiFi 已连接且 MQTT 已连接 | 常亮 |
| 空闲/未连接 | 熄灭 |

## 2 操作

### 2.1 编译与烧录

在 Windows PowerShell 中先加载 ESP-IDF 环境：

```powershell
. 'C:\Espressif\tools\Microsoft.v5.5.4.PowerShell_profile.ps1'
```

编译默认目标：

```powershell
idf.py build
```

指定芯片编译：

```powershell
idf.py -DIDF_TARGET=esp32s3 fullclean build
idf.py -DIDF_TARGET=esp32c3 fullclean build
```

烧录并打开串口监视器：

```powershell
# ESP32-S3 常用串口
idf.py -p COM3 flash monitor

# ESP32-C3 常用串口
idf.py -p COM7 flash monitor
```

### 2.2 首次配置

1. 给设备上电。
2. 如果设备没有保存完整配置，会自动开启热点：`esp_wake`。
3. 使用手机或电脑连接该热点，密码为：`12345678`。
4. 浏览器打开：`http://192.168.4.1/`。
5. 填写以下配置：
   - WiFi SSID
   - WiFi Password
   - MQTT Client ID
   - MQTT Sub Topic
6. 点击 **Save & Reboot**。
7. 设备保存配置后自动重启，并尝试连接目标 WiFi 和 MQTT。

> 如果目标 WiFi 是开放网络，WiFi Password 可以留空。

### 2.3 修改已有配置

1. 长按设备 BOOT 按键约 5 秒。
2. 设备会设置强制配置标记并自动重启。
3. 重启后进入 AP 配置模式。
4. 连接热点 `esp_wake`，浏览器打开 `http://192.168.4.1/`。
5. 页面会自动回填上一次保存的 WiFi 和 MQTT 配置，包括 WiFi 密码明文。
6. 修改需要变更的字段后点击 **Save & Reboot**。
7. 保存成功后设备会清除强制配置标记并重启，下次正常连接 WiFi 和 MQTT。

> 长按 BOOT 不会清除已有配置，只是让下次启动直接进入 AP 配置模式。

### 2.4 蓝牙配对

1. 在电脑、手机或其他需要被唤醒/控制的主机上打开蓝牙。
2. 搜索蓝牙设备 `esp_wake`。
3. 选择并配对该设备。
4. 如果系统提示配对码，使用设备日志中显示的配对信息；当前程序内置配对码为 `123456`。
5. 配对完成后，设备作为蓝牙键盘使用。

### 2.5 MQTT 控制

1. 确认设备已经连接 WiFi，并且 MQTT 已连接。
2. 向配置的 MQTT 订阅主题发布消息：

```text
主题：<MQTT Sub Topic>
内容：on
```

例如 MQTT Sub Topic 配置为 `espwake006` 时：

```text
主题：espwake006
内容：on
```

3. 设备收到 `on` 后，会向已连接的蓝牙主机发送一次空格键。
4. 执行完成后，设备自动向上报主题发布 `off`。上报主题固定为订阅主题后追加 `/up`：

```text
主题：<MQTT Sub Topic>/up
内容：off
```

例如 MQTT Sub Topic 配置为 `espwake006` 时：

```text
主题：espwake006/up
内容：off
```

### 2.6 日常使用流程

1. 设备上电。
2. 自动连接已保存的 WiFi。
3. WiFi 连接成功后自动连接 MQTT。
4. 主机连接蓝牙设备 `esp_wake`。
5. 通过 MQTT 向配置的订阅主题发布 `on`。
6. 设备触发一次空格键，并向 `订阅主题/up` 发布 `off` 作为状态回传。

## 3 配置说明

设备使用 NVS 保存以下运行配置：

| 配置项 | 说明 |
| --- | --- |
| `wifi_ssid` | WiFi SSID |
| `wifi_pass` | WiFi 密码，可为空 |
| `mqtt_client_id` | 巴法云 MQTT Client ID / 私钥 |
| `mqtt_sub_topic` | MQTT 订阅主题 |
| `force_ap` | 强制进入 AP 配置模式标记，保存配置成功后自动清除 |

启动时，如果存在 `force_ap`，或者 WiFi/MQTT 配置不完整，设备会进入 AP 配置模式。