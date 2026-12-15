# daheng_camera

大恒（Daheng Imaging）Galaxy 系列工业相机的 **连续采集** 示例工程：
用 **yaml 文件** 描述相机参数，程序启动时读取 yaml 并把参数下发到相机，
然后通过 SDK 回调连续收图，按配置把图像存成 BMP / RAW，并实时统计帧率。

> 对应培训任务要求：项目目录名 `daheng_camera`，包含头文件、源文件、yaml 配置与 CMakeLists；
> 不提交编译产物（见 `.gitignore`）。

---

## 1. 功能

| 功能 | 说明 |
| --- | --- |
| yaml 驱动参数 | 曝光、增益、白平衡、帧率、分辨率/ROI、像素格式、触发方式、翻转，全部写在 `config/camera.yaml` 里 |
| 参数只改关心的项 | yaml 里**没写**的参数不会下发，相机保持自己的当前值 |
| 连续采集 | `GXRegisterCaptureCallback` 回调收图，回调里只做「拷贝 + 入队」，不阻塞采集 |
| 生产者/消费者解耦 | 有界帧队列 + 独立存盘线程，存盘慢时丢弃最旧的帧，不会拖慢帧率、也不会吃爆内存 |
| 存图 | BMP（Bayer 自动双线性去马赛克，不依赖 OpenCV）/ RAW（原始像素） |
| 参数回读 | `--dump-config` 把相机**实际生效**的参数写回 yaml（读取 → 修改 → 落盘的完整往返） |
| 设备枚举 | `--list` 打印所有相机的厂商 / 型号 / 序列号，多相机时可用序列号选设备 |
| 软触发 | `trigger_mode: software` 时程序按设定帧率自动发软触发命令 |
| 安全退出 | Ctrl+C 停止采集，等 SDK 回调退出后再关设备，不会崩在退出瞬间 |

## 2. 目录结构

```
daheng_camera/
├── CMakeLists.txt              # 构建脚本
├── README.md
├── .gitignore                  # 忽略 build/、output/、*.bmp 等产物
├── config/
│   └── camera.yaml             # 相机参数配置（程序运行时读取）
├── cmake/
│   └── FindDahengGalaxy.cmake  # 查找大恒 SDK（GxIAPI.h / GxIAPI 库）
├── include/
│   ├── camera_config.h         # yaml 配置结构体：load / validate / dump
│   ├── daheng_camera.h         # 相机封装类（打开、参数下发、回调、启停）
│   ├── frame.h                 # 一帧图像的数据结构 + 像素格式枚举
│   ├── frame_queue.h           # 线程安全有界帧队列（生产者/消费者）
│   ├── frame_saver.h           # 存盘线程
│   ├── galaxy_api.h            # 包含 GxIAPI.h，并处理 MinGW/g++ 的头文件兼容
│   ├── image_io.h              # BMP / RAW 写文件
│   └── log.h                   # 线程安全日志
└── src/
    ├── main.cpp                # 命令行入口、采集主循环、统计
    ├── camera_config.cpp       # yaml-cpp 读取与写回
    ├── daheng_camera.cpp       # 唯一直接调用 GxIAPI 的文件
    ├── frame_saver.cpp         # 存盘线程实现
    └── image_io.cpp            # BMP / RAW 写文件实现
```

## 3. 环境要求

* 大恒 Galaxy 系列相机（USB3 / GigE 均可）+ 已安装 **Galaxy 相机驱动 / SDK**
  （官网 <https://www.daheng-imaging.com> → 下载中心 → Galaxy 系列，安装时勾选「SDK」）
* CMake ≥ 3.16，支持 C++17 的编译器
* yaml-cpp（见下面的安装方式，二选一）

### Windows

* **推荐：MSYS2 + MinGW g++**（本工程已用 Galaxy SDK V2.6 实测通过）
  `pacman -S mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-yaml-cpp`
* 或者 Visual Studio 2019 / 2022（勾选「使用 C++ 的桌面开发」），yaml-cpp 用 vcpkg：
  `vcpkg install yaml-cpp`，配置时加 `-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake`

### Ubuntu 22.04

```bash
sudo apt update
sudo apt install -y build-essential cmake libyaml-cpp-dev
```

## 4. 编译

先确认 SDK 装在哪（**不同版本目录名差异较大，以实际为准**）：

* **Galaxy SDK V2.6（Windows 当前版本）**，默认装在 `C:\Program Files\Daheng Imaging\GalaxySDK`，内部结构：

  ```
  GalaxySDK\
  ├── APIDll\Win64\GxIAPI.dll              ← 运行期 DLL
  ├── GenICam\bin\Win64_x64\*.dll          ← GxIAPI.dll 依赖的 GenICam 库
  ├── GenTL\Win64\*.cti                    ← 传输层插件（路径由环境变量 GENICAM_GENTL64_PATH 指定）
  └── Development\VC SDK\
      ├── inc\GxIAPI.h                     ← 头文件
      └── lib\x64\GxIAPI.lib               ← 链接库
  ```

  所以 `-DDahengGalaxy_ROOT` 填 **`C:/Program Files/Daheng Imaging/GalaxySDK`** 即可，
  `cmake/FindDahengGalaxy.cmake` 会自动往 `Development/VC SDK` 等子目录里找。
* 旧版本（V2.0 左右）：`C:\Program Files\Daheng Imaging\Galaxy SDKS\Galaxy_camera_sdk`（`inc\`、`lib\x64\`）
* Linux 常见：`/opt/Galaxy_SDK`（应有 `inc/GxIAPI.h`、`lib/libgxiapi.so`）

> ⚠️ **装完驱动要重新打开终端**。安装器会把 `GENICAM_GENTL64_PATH`（指向 `GenTL\Win64`）写进系统环境变量，
> 已经开着的终端拿不到它，运行时会报 `Failed to get GenTL path`、`GXInitLib 失败`。

### Windows：MSYS2 + MinGW（实测可用）

在「MSYS2 UCRT64」终端里：

```bash
cd /c/Users/dubox/Documents/deepseek-harness/default-workspace/daheng_camera
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DDahengGalaxy_ROOT="C:/Program Files/Daheng Imaging/GalaxySDK"
cmake --build build
./build/daheng_camera.exe --list
```

### Windows：Visual Studio

```bat
cd daheng_camera
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 ^
      -DDahengGalaxy_ROOT="C:/Program Files/Daheng Imaging/GalaxySDK"
cmake --build build --config Release
build\Release\daheng_camera.exe --list
```

### Ubuntu 22.04（Linux 推荐环境）

```bash
sudo apt update
sudo apt install -y build-essential cmake libyaml-cpp-dev
# 从大恒官网下载 Galaxy Linux SDK（x86_64），解压到比如 /opt/Galaxy_SDK
#   SDK 里应有 inc/GxIAPI.h 和 lib/libgxiapi.so
#   按 SDK 自带说明装 udev 规则（否则普通用户没权限打开相机），并把自己加进 video 组后重登

cd daheng_camera
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDahengGalaxy_ROOT=/opt/Galaxy_SDK
cmake --build build -j
./build/daheng_camera --list
./build/daheng_camera -n 100
./build/daheng_camera -n 20 --dump-config config/actual.yaml
```

* 程序查找 SDK 的默认路径包括 `/opt/Galaxy_SDK`、`/opt/Galaxy_camera_sdk`、`/usr/local/Galaxy_SDK`，
  也可以用 `-DDahengGalaxy_ROOT=...` 或环境变量 `GALAXY_SDK_ROOT` 指定。
* CMake 会把 SDK 的 `lib` 目录写进可执行文件的 RPATH，所以**不用**再手动 `export LD_LIBRARY_PATH`。
* 如果 `--list` 报权限错误 / 找不到设备：确认已按 SDK 说明安装 udev 规则，且当前用户在 `video` 组
  （`sudo usermod -aG video $USER` 后重新登录）。
* 采集参数全部从 `config/camera.yaml` 读取，**帧率、曝光时间、白平衡 R/G/B** 在 Windows/Linux 上用法完全一样。

> 没装 SDK 时 CMake 会直接报错并提示怎么指定路径（`-DDahengGalaxy_ROOT=...` 或环境变量 `GALAXY_SDK_ROOT`）。

**编译完成后 `build/` 目录是自包含的**：CMake 会自动把 `GxIAPI.dll`、GenICam 的 13 个运行库、
`libyaml-cpp.dll` 和 `config/camera.yaml` 拷到 exe 旁边，所以不配 PATH、直接双击
`daheng_camera.exe` 也能运行（`.dll` 已被 `.gitignore` 忽略，不会进仓库）。

### 关于 SDK 接口版本（重要）

大恒 Galaxy SDK 有两代 C 接口，本工程按 **`GxIAPILegacy.h` 里那套经典接口** 编写
（`GXInitLib`、`GXOpenDeviceByIndex`、`GXSetInt(h, GX_INT_WIDTH, …)`、`GXRegisterCaptureCallback`），
V2.6 的 `GxIAPI.h` 会自动包含它，所以两代都能用。

另外 `include/galaxy_api.h` 做了一件小事：SDK 的 `GXDef.h` 里有一句
`enum GX_AUTO_CONNECTION_STATUS_ENTRY;`（不带底层类型的前置声明），MSVC 能过、GCC/Clang 在 C++ 下会报错，
这个头文件在 include 官方头文件前先做了一次标准写法的预声明，因此 **MSYS2 的 g++ 也能直接编译**。
用 g++ 时不要为了省事把 `galaxy_api.h` 换回 `#include <GxIAPI.h>`。

还有一处容易踩的坑：`cmake/FindDahengGalaxy.cmake` 里必须用 **`SHARED IMPORTED`**（链接用 `GxIAPI.lib`、
运行用 `GxIAPI.dll`）。如果写成 `UNKNOWN IMPORTED` 只给 `IMPORTED_IMPLIB`，CMake 会直接去链 `.dll`，
MinGW 生成的程序一启动就崩：`Mingw-w64 runtime failure: 32 bit pseudo relocation ... out of range`。

> Windows 控制台里 CMake 自己的中文提示（`复制 ...`）可能显示成乱码，那是 CMake 按 GBK 输出、
> 终端按 UTF-8 解码造成的，只影响构建日志显示；程序运行时的中文日志是正常的。

## 5. 运行

```bash
./daheng_camera --list                 # 先确认能枚举到相机，记下序列号
./daheng_camera                        # 用默认 config/camera.yaml 采集
./daheng_camera -n 200                 # 采 200 帧后自动停
./daheng_camera -d 5                   # 采 5 秒
./daheng_camera -o data/capture        # 换保存目录
./daheng_camera --no-save              # 只跑采集、不落盘
./daheng_camera --dump-config config/actual.yaml   # 把相机实际参数导出成 yaml
```

命令行参数会覆盖 yaml 中对应的项，其余仍以 yaml 为准：

```
-c, --config <文件>      配置文件路径（默认 config/camera.yaml）
-l, --list               列出当前连接的相机后退出
-n, --frames <N>         采集 N 帧后停止
-d, --duration <秒>      采集指定时长后停止
-o, --out <目录>         图像保存目录
    --no-save            只采集不存盘
    --dump-config <文件> 采集结束后把相机实际生效的参数写回 yaml
-h, --help
```

采集过程中每秒钟打印一行统计，结束时打印汇总（下面是一段示例输出，实际数值随相机和 yaml 配置变化）：

```
[15:45:55] INFO  已采集 30 帧 | 实时 29.8 fps | 平均 29.8 fps | 丢帧 0 | 存盘 3
[15:45:56] INFO  已采集到设定的 40 帧，停止采集
[15:45:56] INFO  ================= 采集结束 =================
[15:45:56] INFO  设备        : <相机型号> SN:<序列号>
[15:45:56] INFO  总帧数      : 40 帧，用时 1.38 s，平均 29.1 fps
[15:45:56] INFO  丢帧        : 0 帧（队列满时丢最旧的帧）
[15:45:56] INFO  存盘        : 成功 4 张，失败 0 张 -> output
```

保存的图像默认在 `output/` 下，命名 `frame_000001.bmp`：

```
daheng_camera/output/
├── frame_000001.bmp
├── frame_000011.bmp
...
```

## 6. yaml 参数说明

配置文件：`config/camera.yaml`。**写了就下发，没写就保持相机当前值**。

最常调的三个参数（都在 yaml 里改，改完重跑程序生效）：

```yaml
camera:
  frame_rate_enable: true
  frame_rate: 30.0            # 帧率（fps）
  exposure_auto: off
  exposure_time_us: 20000.0   # 曝光时间（微秒）
  white_balance_auto: off
  balance_ratio_red: 1.7266   # 白平衡 R 通道增益
  balance_ratio_green: 1.0    # 白平衡 G 通道增益
  balance_ratio_blue: 2.5781  # 白平衡 B 通道增益
```

> `white_balance_auto` 为 `once` / `continuous` 时交给相机自动算白平衡，
> 上面三个 `balance_ratio_*` 只在 `off`（手动）时生效；三者均已实测可在 Windows 与 Linux 上通过 yaml 调整。

| yaml 字段 | 含义 | 对应 SDK 特性 |
| --- | --- | --- |
| `camera.index` | 设备序号（从 1 开始） | `GXOpenDeviceByIndex` |
| `camera.serial` | 序列号，填了就优先按序列号选设备 | `GX_STRING_DEVICE_SERIAL_NUMBER` |
| `camera.pixel_format` | `Mono8 Mono16 BayerRG8 BayerGR8 BayerGB8 BayerBG8 RGB8 BGR8` | `GX_ENUM_PIXEL_FORMAT` |
| `camera.width/height` | 分辨率 | `GX_INT_WIDTH/HEIGHT` |
| `camera.offset_x/offset_y` | ROI 偏移 | `GX_INT_OFFSET_X/Y` |
| `camera.acquisition_mode` | `continuous` 连续 / `single` 单帧 | `GX_ENUM_ACQUISITION_MODE` |
| `camera.trigger_mode` | `off` 内部触发 / `software` 软触发 | `GX_ENUM_TRIGGER_MODE` + `GX_ENUM_TRIGGER_SOURCE` |
| `camera.frame_rate_enable` | 是否启用固定帧率 | `GX_ENUM_ACQUISITION_FRAME_RATE_MODE` |
| `camera.frame_rate` | 帧率 fps | `GX_FLOAT_ACQUISITION_FRAME_RATE` |
| `camera.exposure_auto` | `off` 手动 / `once` 单次自动 / `continuous` 连续自动 | `GX_ENUM_EXPOSURE_AUTO` |
| `camera.exposure_time_us` | 曝光时间（微秒） | `GX_FLOAT_EXPOSURE_TIME` |
| `camera.gain_auto` / `gain_db` | 增益自动 / 增益值（dB） | `GX_ENUM_GAIN_AUTO` / `GX_FLOAT_GAIN` |
| `camera.white_balance_auto` | 白平衡自动模式 | `GX_ENUM_BALANCE_WHITE_AUTO` |
| `camera.balance_ratio_red/green/blue` | 三通道白平衡增益 | `GX_ENUM_BALANCE_RATIO_SELECTOR` + `GX_FLOAT_BALANCE_RATIO` |
| `camera.reverse_x/reverse_y` | 图像翻转 | `GX_BOOL_REVERSE_X/Y` |
| `acquire.frame_count` | 采集多少帧后停（0 = 不限） | — |
| `acquire.duration_s` | 采集多少秒后停（0 = 不限） | — |
| `acquire.timeout_ms` | 枚举设备超时 | `GXUpdateDeviceList` |
| `acquire.queue_size` | 帧队列长度（存盘跟不上时丢最旧帧） | — |
| `output.dir` | 保存目录 | — |
| `output.format` | `bmp` / `raw` / `none` | — |
| `output.save_interval` | 每 N 帧存一张 | — |
| `output.max_saved` | 最多存几张（0 = 不限） | — |
| `output.print_fps` | 是否每秒打印帧率 | — |

改 yaml 不需要重新编译，重新运行程序即可。

## 7. 关键设计说明

1. **回调里不做重活**：大恒 SDK 的图像回调在 SDK 自己的线程里跑，必须尽快返回。
   本工程在回调里只 `memcpy` 一帧到 `Frame`，然后入队；解码 / 存盘交给 `FrameSaver` 线程。
2. **队列满丢旧帧**：实时采集关心的是「最新画面」，所以队列满时丢最旧的帧而不是阻塞采集，
   丢了多少帧会统计在最后的「丢帧」一栏里。
3. **参数失败只告警**：某一项参数相机不支持（比如黑白相机设白平衡、宽高不是步进倍数），
   程序打印告警后继续，不会中断采集；下发完成后会 `GXGetInt/GXGetEnum` 把**相机实际值**读回来，
   后续解码全部基于真实值，避免「配置和实际不一致导致花屏」。
4. **自己写 BMP**：只用大恒 SDK，不引入 OpenCV/OpenCV-contrib，任何机器装完 SDK 就能编译。
   Bayer 用双线性去马赛克；`Mono16` 取高字节显示。
5. **退出安全**：`stop()` 先停采集并等回调计数归零，再关设备、反初始化 SDK。

### 已知限制

* 存图只支持 `Mono8`、`Mono16`、四种 `Bayer*8`、`RGB8`、`BGR8`；其它格式（`Bayer10/12`、`Mono12` 等）能采到计数但存盘会报「不支持的像素格式」，需要在 `pixel_format` 里换成上述之一。
* `Mono16` 转 8bit 取高字节、按大端处理；若你的机型是小端，图会异常，按 `src/image_io.cpp` 里的注释改一行。
* 白平衡三通道增益只下发不读取（`--dump-config` 里保留的是 yaml 配置值）。
* 单相机程序；触发只支持 `off`（内部触发）和 `software`（软触发），不支持硬触发/IO。
* 没有实时预览窗口，图像直接存盘；参数超出范围不会自动裁剪，由相机拒绝并打印告警。

## 8. 常见问题

| 现象 | 原因 / 处理 |
| --- | --- |
| `GXInit 失败` / `Failed to get GenTL path` | 装完驱动没有重开终端，`GENICAM_GENTL64_PATH` 没生效。关掉终端重开即可（或手动 `set GENICAM_GENTL64_PATH=C:\Program Files\Daheng Imaging\GalaxySDK\GenTL\Win64`） |
| 程序启动即退出，返回 `0xC0000135` | 找不到 `GxIAPI.dll` 或它依赖的 GenICam 库：把 `GalaxySDK\APIDll\Win64` 和 `GalaxySDK\GenICam\bin\Win64_x64` 加进 PATH |
| `没有发现大恒相机设备` | 线没接好 / 没上电 / GigE 相机 IP 没配；先用 **GalaxyView** 确认能打开相机 |
| 打开设备失败或采不到图 | 相机被 GalaxyView 或其它程序占用，先关掉 |
| `设置 xxx 失败 ... 沿用相机当前值` | 该参数不被当前型号支持，或取值越界（宽高要是最小步进的整数倍），按告警改 yaml |
| 图像偏色 / 花屏 | `pixel_format` 与实际不符（黑白机设成 Bayer），或 Mono16 需要调字节序（见 `src/image_io.cpp` 注释） |
| 帧率上不去 | 曝光太长（`exposure_time_us` 过大）、带宽不足、或存盘太慢（调大 `save_interval` / 减小 `max_saved`） |
| 编译报 `enum GX_AUTO_CONNECTION_STATUS_ENTRY ... without previous declaration` | 直接用 g++ 并 `#include <GxIAPI.h>` 导致的 SDK 头文件问题；本工程用 `galaxy_api.h` 已处理 |
| 编译报 `无法打开 GxIAPI.h` | 没指定 SDK 路径，加 `-DDahengGalaxy_ROOT=...` |
| 链接报 `undefined reference to GXInitLib` | 库没链上：确认 `GxIAPI.lib` 路径正确（`Development/VC SDK/lib/x64`） |
| Ubuntu 运行报 `cannot open shared object file` | 没配 `LD_LIBRARY_PATH` 或没 `ldconfig`，见第 4 节 |

> 不同 Galaxy SDK 版本的接口细节可能略有差异。所有 SDK 调用都集中在 `src/daheng_camera.cpp` 一个文件里，
> 若个别枚举 / 结构体字段名与本工程不同，只需改这一个文件（文件里对每处调用都有中文注释）。

## 9. 提交到 git

```bash
cd daheng_camera
git init
git add .
git commit -m "大恒相机连续采集：yaml 配置参数 + 回调收图 + BMP/RAW 存盘"
git remote add origin <你的仓库地址>
git push -u origin master
```

`.gitignore` 已忽略 `build/`、`output/`、`*.bmp`、`*.exe`、`*.obj` 等编译与运行产物，
`git status` 里不会出现编译文件。

## 10. 实机验证记录

在实验室相机上跑通的记录（`config/camera.yaml` 的默认值就是按这台相机定的）：

| 项目 | 值 |
| --- | --- |
| 型号 / 序列号 | Daheng Imavision **MER-230-168U3C** / `NE0170100018` |
| 接口 | USB3（插笔电蓝色 USB3 口直连） |
| 像素格式 | `BayerRG8`（彩色） |
| 最大分辨率 | 1920 × 1200（宽度步进 8，高度步进 2） |
| 曝光范围 / 增益范围 | 20 ~ 1000000 us / 0 ~ 24 dB |
| 白平衡 | 手动 R/G/B = 1.7266 / 1.0 / 2.5781（由自动白平衡一次后读得），yaml 可调 |
| 图像翻转 | 不支持（`ReverseX/Y` 节点为“未实现”），yaml 里已注释掉 |
| 采集实测 | `-n 100`：100 帧 / 3.57 s / 平均 **28.0 fps** / 丢帧 **0** / 存 5 张 1920×1200 BMP |
| 参数回读 | `--dump-config config/actual.yaml` 正常，实际值见该文件 |

说明：1920×1200 的 BMP 每张 6.9 MB，所以默认 `save_interval: 20`、`queue_size: 32`；
想多存几张就调小 `save_interval`，队列不够大时丢帧数会体现在统计里。
