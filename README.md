# IMX6ULL Pro DHT11 温湿度监测终端

基于百问网 IMX6ULL Pro 和 DHT11 的嵌入式 Linux 项目。内核驱动通过 `/dev/mydht11` 提供温湿度数据，C 采集程序将读数追加到 CSV，并通过 MQTT QoS 1 发布到 Ubuntu 上的 Mosquitto Broker。

~~~text
DHT11 → 字符设备 /dev/mydht11 → dht11_monitor → data.csv
                                              └→ Mosquitto Broker → 订阅端
~~~

已在板上验证真实温湿度数据的在线上传。运行时每轮采集后休眠 2 秒，上传等待会增加采样间隔。成功读数按阈值标记为 `normal` 或 `warning`，读取失败时只向 CSV 写入 `read_error`。

## 目录结构

| 路径 | 用途 |
| --- | --- |
| [apps/main.c](apps/main.c) | 采集循环、状态判断和 MQTT 消息格式化 |
| [apps/sensor.c](apps/sensor.c) | 读取字符设备 |
| [apps/store.c](apps/store.c) | 追加 CSV 记录 |
| [apps/uploader.c](apps/uploader.c) | 连接 Broker、发布消息并按消息 ID 等待确认 |
| [apps/config.h](apps/config.h) | MQTT Broker 地址、端口和 Topic 配置 |
| [apps/mqtt_test.c](apps/mqtt_test.c) | 独立发布固定消息，验证 MQTT 链路 |
| [senor/dht11_drv.c](senor/dht11_drv.c) | DHT11 字符设备驱动 |
| [tests/dht11_test.c](tests/dht11_test.c) | 独立测试设备节点 |
| [Makefile](Makefile) 和 [Makefile.build](Makefile.build) | 用户态采集程序的构建入口和递归规则 |

## 准备环境

- 百问网 IMX6ULL Pro、DHT11，板端内核为 Linux 4.9.88，根文件系统包含 `libmosquitto.so.1`。
- Ubuntu 构建环境准备百问网 SDK，使用 Buildroot 输出目录里的 ARM 交叉编译器及 sysroot。sysroot 内需要 `mosquitto.h` 和 `libmosquitto`。
- 开发板能访问 Ubuntu Broker 的 IPv4 地址和 TCP 端口。下面的部署命令使用 ADB。

## 构建与部署

在 Ubuntu 的项目根目录设置工具链路径并编译采集程序。

~~~bash
SDK_ROOT="$HOME/100ask_imx6ull-sdk"
SDK_OUTPUT="$SDK_ROOT/Buildroot_2020.02.x/output"
CROSS="$SDK_OUTPUT/host/bin/arm-buildroot-linux-gnueabihf-"

make -B CROSS_COMPILE="$CROSS"
file dht11_monitor
~~~

`file` 应显示产物是 32 位 ARM ELF。若只想验证 MQTT，可单独执行 `make -C apps -f Makefile.mqtt SDK_OUTPUT="$SDK_OUTPUT"`，生成 `apps/mqtt_test`。

如果板上已有 `/dev/mydht11`，可以直接部署采集程序。首次部署驱动时，先准备与板上运行内核匹配、已配置并构建过的内核源码。板载设备树需要包含 `compatible = "100ask,dht11"` 的节点，并将 `gpios` 指向实际连接 DATA 的 GPIO。本项目联调使用 `GPIO4_IO19`。

~~~bash
make -C "$SDK_ROOT/Linux-4.9.88" M="$PWD/senor" ARCH=arm CROSS_COMPILE="$CROSS" modules
adb push senor/dht11_drv.ko /tmp/dht11_drv.ko
adb shell 'insmod /tmp/dht11_drv.ko && ls -l /dev/mydht11'
~~~

## 上板验证

在 [apps/config.h](apps/config.h) 中核对 MQTT 地址、端口、Topic、设备节点路径和 CSV 路径。当前 Broker 地址为 `192.168.137.146`，端口为 `18883`，Topic 为 `imx6ull/dht11`，设备节点为 `/dev/mydht11`，CSV 路径为 `data.csv`。修改后重新构建。

在 Ubuntu 的两个终端分别启动 Broker 和订阅。若已有 Broker 在板子可访问的地址上监听 `18883`，直接启动订阅即可。

~~~bash
mosquitto -v -p 18883
~~~

~~~bash
mosquitto_sub -h 127.0.0.1 -p 18883 -t imx6ull/dht11 -q 1 -v
~~~

将程序推到板上，从 `/tmp` 启动，让 CSV 也写在这个目录。

~~~bash
adb push dht11_monitor /tmp/dht11_monitor
adb shell 'cd /tmp && chmod +x dht11_monitor && ./dht11_monitor'
~~~

板端应打印 `Connected to broker` 和带 `mid` 的发布确认。另开终端执行 `adb shell 'tail -n 5 /tmp/data.csv'`，按时间戳核对至少两条收到的消息。CSV 列顺序为序号、时间戳、湿度、温度、状态。MQTT 消息包含 `timestamp`、`temperature`、`humidity` 和 `status`。

**当前格式问题**　在 [apps/main.c](apps/main.c) 中，`%2d` 会给单个小数数字补空格，例如生成 `26. 7`。订阅终端能收到这段文本，但 JSON 解析会失败。验证解析前，将 MQTT 的温湿度格式改为与 CSV 一致的 `%d.%d`。

## 后续计划

- 让 Broker 在启动时不可达或运行中断线时，采集程序都能继续写入 CSV。
- 实现重连、离线记录补传和进程重启后的恢复，用可跨重启识别的记录 ID 验证去重。
- 将 Broker 地址、端口和主题从宏迁移到运行时配置。
