# Codex USB 仪表盘

中文 | [English](README-en.md)

本项目使用 ESP32-S3-Touch-AMOLED-2.16 屏幕和 Mac 端 USB 桥接程序，显示 Codex 的用量及会话状态。

当 Codex Monitor 提供数据时，屏幕显示主要和次要用量窗口的剩余百分比、活动会话数及最早开始轮次的时间。Hook 观察到权限请求时显示 `CHECK CODEX`；其余情况显示 `Unknown`。

## 整体通信架构

```mermaid
flowchart LR
    Codex[Codex 客户端] -->|本地会话记录| Monitor[Codex Monitor]
    Monitor -->|App Server：账号额度| Server[Codex App Server]
    Codex -->|权限请求、轮次结束等 Hook| Hook[Hook 探针]
    Hook -->|事件元数据| Events[本地事件记录]
    Monitor -->|本地 HTTP 快照| Bridge[Mac USB 桥接程序]
    Events -->|读取审批提示| Bridge
    Bridge -->|USB 串口：JSON 行| ESP[ESP32-S3 固件]
    ESP -->|LVGL 与 Waveshare BSP| Display[AMOLED 屏幕]
```

Codex Monitor 是独立的第三方程序，它从本地记录推断活动会话，并通过 App Server 获取可用的账号用量快照。桥接程序读取其本地 HTTP 接口和 Hook 事件记录，通过 USB 将精简的 JSON 数据发送给设备。ESP32 解析数据并更新界面。Hook 和监控程序无法保证覆盖所有审批或会话，具体限制见下文。

## 文件结构

```text
.
├── main/
│   ├── main.c                         # ESP32 显示、USB 接收与 JSON 解析
│   ├── CMakeLists.txt                 # 固件组件配置
│   └── idf_component.yml              # ESP-IDF 组件依赖
├── host/
│   ├── bridge.py                      # Mac 端快照与事件桥接
│   ├── hook-probe.sh                  # 记录 Hook 事件元数据
│   ├── test_approval.py               # 审批事件处理测试
│   └── （本机 Hook 和 launchd 配置不上传）
├── CMakeLists.txt                     # ESP-IDF 工程入口
├── sdkconfig.defaults                 # ESP32-S3 与显示默认配置
├── dependencies.lock                  # ESP-IDF 组件依赖锁定
├── README.md                          # 中文说明
└── README-en.md                       # 英文说明
```

本机还可能包含 `build/`、`managed_components/`、`sdkconfig`、日志、Hook 事件记录以及 `vendor-codex-monitor/`、`vendor-desktop-observer/` 等下载或生成的内容；它们不属于上面的核心源码。`.gitignore` 排除这些内容及含本机绝对路径的 Hook 和 launchd 配置，其他用户需要按自己的安装位置配置它们。

## 组件与技术

| 组件 | 用途 |
| --- | --- |
| ESP32-S3-Touch-AMOLED-2.16 | ESP32-S3 开发板及 480 × 480 AMOLED 显示屏 |
| ESP-IDF、FreeRTOS、CMake | 固件构建、任务调度和设备驱动 |
| Waveshare BSP、LVGL 9 | 初始化屏幕并绘制仪表盘 |
| USB Serial/JTAG、cJSON | 接收 USB 串口数据并解析 JSON |
| Python 3、pyserial | Mac 端读取快照与 Hook 记录，向设备发送数据 |
| Codex Monitor、Codex App Server | 提供活动会话与账号用量信息 |
| Codex Hooks、shell、jq | 记录权限请求与轮次结束等事件的最小元数据 |
| macOS launchd | 可选地在登录后启动并维持后台服务 |

## 构建和烧录

在 VS Code 中以 ESP-IDF 项目打开本目录，选择 ESP32-S3 和开发板的 USB 串口，然后使用 ESP-IDF 构建和烧录。项目使用 Waveshare 官方 BSP 和 LVGL 组件，ESP-IDF 会在首次构建时下载这些组件。

## 在 Mac 上运行桥接程序

先启动本地 Codex Monitor（默认地址 `http://127.0.0.1:4201`），并在运行桥接程序的 Python 环境中安装 `pyserial`，然后运行：

```sh
python3 host/bridge.py --port /dev/cu.usbmodem1101
```

重新连接开发板后串口名可能改变，请选择当前的 `/dev/cu.*` 设备。桥接程序每次读取和发送后等待 1 秒；实际间隔还包括处理耗时。屏幕显示活动会话数量及其中最早开始的当前轮次时间。Codex Monitor 的活动筛选有时间限制，且不提供可靠的审批数量。

本机已安装 `com.codex-monitor.server` 和 `com.codex-monitor.bridge` 用户登录服务，登录后自动启动。烧录或打开串口监视器前，需要先停止桥接服务；完成后重新启动。服务配置位于 `host/`，串口名改变时需要更新已安装的桥接服务配置。通过 USB 发送的数据包括百分比、窗口长度、活动数量、时间及审批提示状态，凭据保留在 Mac 上。若设备超过 30 秒没有收到更新，屏幕会显示 `HOST DISCONNECTED`。

```sh
launchctl bootout gui/$(id -u)/com.codex-monitor.bridge
launchctl bootstrap gui/$(id -u) ~/Library/LaunchAgents/com.codex-monitor.bridge.plist
```

## 数据范围

Codex Monitor 从本地会话记录推断活动状态；没有本地记录的会话可能无法识别，超过其活动窗口的长任务也可能被遗漏。已信任的用户级 Hook 可观察到部分权限请求，但不保证覆盖所有审批类型。为避免并发工具导致误清除，`CHECK CODEX` 会持续到对应轮次结束或中断；处理审批后可能仍显示，异常退出时也可能残留。`Unknown` 不代表没有待审批。用量可用性取决于账号和认证方式。。
