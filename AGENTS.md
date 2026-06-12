# AGENTS.md

## 项目概述

ESP-IDF v5.5.4 项目，支持 **ESP32-S3**（Xtensa）和 **ESP32-C3**（RISC-V）双芯片。提供蓝牙 HID + WiFi + MQTT 功能。

## 环境准备（Windows）

运行任何 `idf.py` 命令前，**必须先加载 ESP-IDF 环境**（每个 PowerShell 会话一次）：

```powershell
. 'C:\Espressif\tools\Microsoft.v5.5.4.PowerShell_profile.ps1'
```

> 绝不修改 ESP-IDF 安装本身，只加载环境。

## 常用命令

```powershell
# 构建（默认目标，由 sdkconfig.defaults.<target> 决定）
idf.py build

# 指定目标芯片构建
idf.py -DIDF_TARGET=esp32s3 fullclean build
idf.py -DIDF_TARGET=esp32c3 fullclean build

# 完整清理后重建
idf.py fullclean
idf.py build

# 烧录并监控（串口 COM3 / COM7）
idf.py -p COM3 flash monitor

# 仅监控
idf.py -p COM3 monitor

# 交互式配置
idf.py menuconfig
```

## 目标芯片与串口

- **支持的芯片**: `esp32s3`（Xtensa）/ `esp32c3`（RISC-V）
- **默认芯片**: 由 `sdkconfig.defaults.<target>` 决定，.vscode 当前配置为 `esp32c3`
- **串口**: `COM3`（S3）/ `COM7`（C3，见 .vscode/settings.json）

双芯片配置通过 `sdkconfig.defaults.esp32s3` 和 `sdkconfig.defaults.esp32c3` 自动切换，不要直接修改 `sdkconfig`。

## 构建注意事项

- `MINIMAL_BUILD=ON`：不会编译未使用的 IDF 组件，构建更快，但不要引用未在 `REQUIRES` 中声明的组件头文件。
- `sdkconfig` 是**自动生成**的，不要直接修改。如需调整默认配置，请改 `sdkconfig.defaults`，然后**必须手动删除 `sdkconfig` 文件**，再运行 `idf.py build` 重新生成，否则配置不生效。
- `.clangd` 使用 `build/compile_commands.json`，构建成功后语言服务器才能正确索引 IDF 头文件。

## 编码规范

- **遵循 ESP-IDF 官方示例**：任何涉及 ESP-IDF API（WiFi、GPIO、LEDC、MQTT、HTTP Server 等）的用法，**优先参考 `C:\esp\v5.5.4\esp-idf\examples` 中的官方示例**，确保写法与官方推荐一致。不要凭猜测或过往经验随意构造。

- **结构体初始化**：配置结构体优先使用 **designated initializer**，显式列出所需字段，不依赖默认值。例如：
  ```c
  wifi_config_t wifi_config = {
      .ap = {
          .ssid = "esp_finger",
          .ssid_len = strlen("esp_finger"),
          .channel = 1,
          .password = "12345678",
          .max_connection = 4,
          .authmode = WIFI_AUTH_WPA2_PSK,
      },
  };
  ```
  避免先 `{0}` 再逐个字段赋值的非标准写法，除非特殊场景需要动态计算字段值。

## 工作规范

- **Git 提交**：不要自主执行 `git commit`、`git push` 或创建 PR，除非用户指令明确要求。每次执行前都需确认。
- **分步执行**：复杂任务应拆解为多步执行，每步完成后进行验证或确认，避免单次执行过长导致 token 溢出或中断。
- **回答风格**：避免过分夸赞。回答不一定正确，用户的判断也不一定正确。对待所有问题都要反复推敲，优先保证准确性。
- **信息补充**：必要时主动索要补充信息或证据，不要凭猜测下结论。
- **输出格式**：保持结构化输出，条理清晰。

## 相关资源

- ESP-IDF 官方示例：`C:\esp\v5.5.4\esp-idf\examples`
