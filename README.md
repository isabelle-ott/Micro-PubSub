# Micro-PubSub

Micro-PubSub 是一个实验性的嵌入式发布/订阅中间件项目，面向运行 FreeRTOS 的 STM32F407 和 Linux SoC。仓库包含可移植的消息与主题层、MCU 端集成、Linux 端传输代码、OTA 基础组件以及主机测试。

为兼容现有构建脚本，固件的 CMake 目标名称仍保留为 `FreeRTOS_TETS`。

## 目录结构

| 路径 | 用途 |
| --- | --- |
| `common/` | 可移植的协议、主题目录和公共 API |
| `middleware/` | 静态内存池、主题树和支持 QoS 的发送队列 |
| `app/` | FreeRTOS 集成、路由、传输、保留消息、OTA 和日志 |
| `soc/` | Linux 端发布/订阅、SPI/GPIO 链路代码和 OTA 发送工具 |
| `bootloader/`、`boot_shared/` | STM32 Bootloader 和共享 Boot Flag 格式 |
| `Core/`、`Drivers/`、`FATFS/`、`Middlewares/` | STM32Cube 生成的平台代码和随仓库提供的依赖 |
| `test/host/` | 可在主机上构建运行的单元测试和集成测试 |
| `test/src/` | 可选的板级测试代码 |

## 环境要求

运行主机测试需要：

- Linux 开发环境，以及提供 `linux/spi/spidev.h` 的 Linux 用户态内核头文件
- CMake 3.16 或更高版本
- GCC、Clang 等支持 C11 的编译器

构建 STM32 固件需要：

- CMake 3.22 或更高版本
- Ninja
- GNU Arm Embedded 工具链，包括 `arm-none-eabi-gcc` 等工具

可选的硬件操作还需要 OpenOCD 和串口终端。需要重新生成板级配置时，可以使用 STM32CubeMX 打开 `FreeRTOS_TETS.ioc`。

## 运行主机测试

主机测试无需访问 SPI/GPIO 硬件，用于验证可移植中间件、协议、OTA、Boot Flag 和 Linux 端逻辑：

```sh
cmake -S test/host -B build-host-tests
cmake --build build-host-tests --parallel
ctest --test-dir build-host-tests --output-on-failure
```

构建过程还会生成 `build-host-tests/soc_ota_send_app`。该程序默认使用 SPI/GPIO 硬件传输并尝试访问本机 `spidev` 设备；没有硬件时不要直接运行，必须显式添加 `--loopback` 才会进入无硬件回环模式。其回环传输逻辑已由测试覆盖。

## 构建 STM32 固件

仓库中的预设使用 Ninja 执行 Debug 交叉编译：

```sh
cmake --preset Debug
cmake --build --preset Debug --parallel
```

主要输出文件为 `build/Debug/FreeRTOS_TETS.elf`。

还可以使用只负责编译的 Make 目标构建 Bootloader 和 App A 布局：

```sh
make bootloader-build
make app-a-build
```

Makefile 中还包含烧录 MCU、擦除 Boot Flag 扇区和打开串口设备的目标。执行前必须核对相关命令和 Flash 内存布局；普通构建和主机测试不需要运行这些硬件操作。

## 板级测试

默认固件不会包含板级测试源码。可以使用以下命令构建单独的板级测试固件：

```sh
cmake -S . -B build-board-tests -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DMPS_ENABLE_BOARD_TESTS=ON
cmake --build build-board-tests --parallel
```

实际运行板级测试需要目标开发板、正确的 SPI/GPIO 连线，以及示波器、逻辑分析仪或串口日志等外部观测手段。

## 配置与安全说明

- 构建和测试本项目不需要任何凭据。
- Flash 地址和 OTA 功能开关通过 `CMakeLists.txt` 中的 CMake 缓存变量配置。启用 Flash 存储 OTA 或提交 Boot Flag 前，必须根据目标 MCU 的内存布局进行核对。
- Linux 硬件传输默认使用本机 `spidev` 设备，需要在目标 SoC 上明确配置 GPIO 和 SPI。
- 主机测试不能验证电气时序、DMA 行为、Flash 擦写、复位与回滚流程，以及开发板长时间运行稳定性。

## 许可证

CMSIS、STM32 HAL 和 FreeRTOS 等第三方源码的许可证文件已保留在各自源码目录中。当前源码副本没有覆盖 Micro-PubSub 原创代码的顶层许可证；项目所有者添加许可证之前，原创代码适用默认版权限制。
