<!-- Copyright 2021 The Lynx Authors. All rights reserved.
Licensed under the Apache License Version 2.0 that can be found in the
LICENSE file in the root directory of this source tree. -->

# Skity 原生 Dawn 后端实施和验收

## 交付边界

首轮用 macOS 原生 C++ 宿主和 Metal 做对照，后续按目标平台分别放行。
路径为 HW Renderer → WebGPU → Dawn。保留 `SKITY_DAWN_BACKEND=OFF` 默认值，
`SKITY_DAWN` 只包围原生依赖、平台和同步差异。共享的 WebGPU 实现也要跑
Emscripten 视觉回归。其他独立渲染器的移植不在本次范围内。

宿主创建 instance、adapter、device、queue 和窗口。宿主可以自行呈现纹理，
或把 WGPUSurface 的配置和呈现交给 Skity。Skity 持有渲染所需引用。
同一个 context 及其资源由同一条渲染线程操作。先支持设备默认队列、单层
2D RGBA8/BGRA8 目标、预乘 alpha、1x 和 4x MSAA。按纹理 usage 决定能否读取、
复制和采样。跨设备纹理、跨 API 导入和外部同步需要宿主协议和真机验证。

## 实施顺序

1. **建立基线。** 给 golden-shape、golden-text 增加 dawn 入口。使用真实 adapter，
   离屏渲染后通过 Skity 回读，沿用现有参考图和误差阈值。无设备、初始化失败、
   校验错误或选中零个用例均作为失败报告。先跑矩形、图片、路径、文字，
   再跑全套。差异按像素位置、通道和对应 Metal 结果分类。禁止用新图掩盖差异。
   在统一 runner 下接入硬件 benchmark，同一构建、同一分辨率和 AA 对比两端。
2. **补齐渲染语义。** 验证设备限制、尺寸、格式和 usage。实现纹理区域拷贝，
   根层和离屏层覆盖高级混合。无法读取目标时使用可读中间目标或显式拒绝。
   多 pass 保留颜色和模板，验证 4x 局部续绘、透明背景、裁剪和 SaveLayer。
   逐级生成 mip，覆盖非方形、奇数尺寸和缩小采样。同步回归浏览器。
3. **故障和生命周期。** 设备创建时安装错误和丢失回调，回调只记录状态，
   由渲染线程停帧、释放旧资源、重建设备和缓存。窗口过期重新配置，超时跳帧，
   丢失重建，最小化暂停。限定重试，失败通知宿主回退。回读设置期限，验证
   销毁后回调、提交失败、连续 resize、后台切换和资源回收。异步回读要定义
   取消和完成语义，不允许回调访问已释放的上下文或输出内存。
4. **性能和内存。** 先量化 Tiger、CanvasMark、文字、图片及多层混合。
   分开记录冷启动、稳态 CPU 编码、含 GPU 完成的帧耗时和峰值内存。根据热点
   优化上传行对齐、临时分配、布局与 bind group、动态偏移、pipeline 预热和
   帧资源复用。资源复用须等 GPU 完成，限制在途帧，设备重建后失效旧缓存。
   每项优化复跑同一批画面和性能用例，保留原始 JSON。
5. **交付和灰度。** 固定可复现的 SDK 版本和校验值，测试宏关闭、仅 Dawn、
   与其他后端共存及安装包消费者。若部署统一库，补足 C ABI 和包装层的
   context、surface、texture、引用释放。宿主按设备能力选择后端，保留远程关闭
   开关。记录适配器、版本、首帧、掉帧、错误类型、重建和回退次数。先内部试用，
   再按设备族分批放量。黑屏、崩溃、资源持续增长或回退异常时关闭开关，
   重新创建原生后端并从业务场景重绘，禁止复用旧设备资源。
6. **平台验收。** Android 用 ANativeWindow 和 Vulkan，iOS 用 CAMetalLayer。
   各自验证编译、签名包、旋转、后台恢复、内存警告、低端设备与驱动差异。
   涉及视频时单独验收 AHardwareBuffer 或 CVPixelBuffer 的格式、同步及生命周期。
   Windows 和 Linux 分别验证原生窗口、驱动和打包。未测平台不得沿用 macOS 结果。

## 发布门槛

- 必需用例在真实硬件执行，无跳过、崩溃、校验错误、丢图或未解释的视觉差异。
  对平台限定的跳过单独列明原因。保留失败 JSON、diff 和最小复现。
- 在目标硬件上做冷启动、持续绘制、频繁切换和故障恢复。建议各跑至少
  30 分钟，记录帧时间 P50/P95/P99、峰值与稳态内存、在途帧数。暂按同机
  Metal 做对照，最终帧预算、允许回归比例和包体预算由业务确认。
- 用目标 SDK 构建真实宿主，演练设备重建和运行时回退。每个发布平台都要
  记录设备、系统、驱动、SDK、构建参数、用例数和异常。缺证据时保持默认关闭。

## 已实现的接入方式

### 构建与分发

- `SKITY_DAWN_BACKEND=ON` 选择原生 WebGPU 实现，要求开启硬件渲染。
  CMake 向消费者传播 `SKITY_DAWN=1`。关闭后不查找 Dawn、不下载 SDK、
  不编译原生队列、回读和 presenter。浏览器继续走 Emscripten。
- `SKITY_DAWN_FETCH=ON` 可选。锁定
  [v20261223.164059](https://github.com/google/dawn/releases/tag/v20261223.164059)
  的 `5f44e9a4bbf8a56a2829486be47347f532fe0df6`。各平台包和头文件的 SHA-256
  见 [SkityDawn.cmake](../cmake/SkityDawn.cmake)。内部镜像应核对相同的哈希。
  使用现有 SDK 时关闭下载，提供 `dawn::webgpu_dawn` 或 `Dawn_DIR`。
- 进程内所有 WebGPU 句柄必须来自同一个运行库。固定版本的 macOS、Linux 和
  Android 构建把 `libskity_dawn` 与 `libskity` 一同分发。统一库 iOS 包内嵌
  Dawn，向调用方传播 `SKITY_DAWN_PRIVATE_RUNTIME`。C 调用方用
  `SKITY_WEBGPU_PROC(CreateInstance)` 等入口并检查函数指针，禁止另链一份静态库。
  外部 SDK 模式下由宿主保证单一运行库。安装前缀可移动，使用 `find_package(skity CONFIG REQUIRED)`。

### 宿主契约

1. 创建硬件 adapter 和 device 时设置丢失及未捕获错误回调。回调只安全地记录状态，
   销毁、回退和业务重绘在渲染线程执行。进程内每个 context 使用该设备的默认队列。
   C++ 入口为 [WebContextCreate](../include/skity/gpu/gpu_context_web.hpp)，
   C 入口为 [skity_context_create_webgpu](../module/capi/include/skity/c/skity_webgpu.h)。
   统一库对外使用 C ABI，独立 C 示例见 [consumer.c](../test/dawn_sdk/consumer.c)。
2. 离屏绘制用 `GPUSurfaceDescriptorWEB` 或 C 的 `skity_surface_create_info_webgpu`
   扩展。传入单采样 RenderAttachment 纹理。逻辑宽高乘 content_scale 后取整
   要与物理尺寸匹配，或用物理尺寸除以 scale 后向上取整来覆盖边缘。渲染时可指定
   4× MSAA。读取需要 CopySrc，包装为采样图像需要 TextureBinding。目标无法
   CopySrc 时使用中间纹理完成目标色读取，外部纹理本身仍无法直接回读。
   第一次绘制应清屏，`LockCanvas(false)` 仅用于同一持久 surface 的后续帧。
3. 窗口使用 `GPUPresenterDescriptorWEB` 或 `skity_presenter_create_info_webgpu`。
   传入物理像素大小和适配当前 adapter 的 WGPUSurface。一个 surface 同时只能
   交给一个 presenter 配置。依次取帧、LockCanvas、绘制、Canvas::Flush、
   GPUSurface::Flush、Present。每一步检查返回结果。未呈现帧可销毁，下一次会重配。
   resize 后丢弃旧帧，C++ 重建 presenter，C 调用 `skity_presenter_resize`。
   参见 [C 窗口用例](../test/dawn_sdk/presenter.c) 和 [原生窗口](../example/common/dawn/window_dawn.cc)。
4. 上传和渲染共用命令编码器。无法创建附件、绑定失败或检测到非法拷贝时，
   当前命令缓冲区拒绝提交，避免显示只录制了一部分的结果。重复提交也会失败。
   已单独执行的 queue write 不提供回滚。设备失效后拒绝新画布和新资源。
   三个在途帧槽限制积压，等待队列与同步回读各有 5 秒期限。同步回读适合验证，
   业务主线程上应避免阻塞等待。
5. `WebReadPixelsAsync` 与 `skity_webgpu_read_pixels_async` 使用物理像素坐标。
   future.id 为 0 表示拒绝且没有回调。已接收的请求由宿主处理 instance 事件
   或等待 future 完成，成功交付像素，映射失败或取消返回空值。回调可能晚于
   context 销毁，必须保持 userdata 有效。C 调用方负责销毁返回的 pixmap。
   当前未提供主动取消单个请求的句柄。宿主应限制并发请求并按设备代次丢弃过期结果。
6. 先停取帧，释放未呈现帧、纹理和 presenter，再销毁 context、设备和窗口。
   异步回调不得直接持有业务对象的裸指针。重新创建设备时重新上传图像、
   字形图集和管线。跨设备传递纹理或跨 API 共享信号量未纳入本轮支持范围。

## 可复现的验收步骤

按 [构建指南](BUILD_AND_RUN.md) 同步 dev 和 module 依赖。以下命令在仓库根目录运行。
每次调用 runner 会覆盖同目录的 `agent_test_report.json`，应在下一次运行前保存
该文件、`gtest_report_*.json` 和失败图像。手动工作流
[dawn.yml](../.github/workflows/dawn.yml) 会归档测试证据，本轮只运行本机验证。

### macOS 同机对照

```bash
cmake -B out/dawn -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release \
  -DSKITY_TEST=ON -DSKITY_EXAMPLE=ON -DSKITY_GOLDEN_GUI=OFF \
  -DSKITY_MTL_BACKEND=ON -DSKITY_VK_BACKEND=ON -DSKITY_GL_BACKEND=ON \
  -DSKITY_DAWN_BACKEND=ON -DSKITY_DAWN_FETCH=ON -DWGX_SPIRV_BACKEND=ON \
  -DSKITY_TEST_BENCH=ON -DSKITY_TEST_GOLDEN=ON -DSKITY_CODEC_MODULE=ON -DSKITY_IO_MODULE=ON
python3 tools/test-runner.py --suite=unit --build-dir=out/dawn --backend=dawn --no-configure \
  --filter='WebGPU.*:Dawn*.*:ShaderWriter.*'
for backend in dawn metal; do
  for suite in golden-shape golden-text; do
    python3 tools/test-runner.py --suite="$suite" --backend="$backend" --build-dir=out/dawn --no-configure || exit 1
    cp out/dawn/agent_test_report.json "out/dawn/$backend-$suite.json"
  done
done
python3 tools/test-runner.py --suite=hw-bench --backend=dawn --build-dir=out/dawn --no-configure \
  --benchmark-min-time=0.5 \
  --filter='^(Tiger_1000|Flutter_01|CanvasMark_.*|GlyphGrid|ImageGrid|BlendLayers)_(Dawn|Metal)_(NoAA|MSAA|CoverageAA)$'
SKITY_DAWN_SOAK_SECONDS=1800 python3 tools/test-runner.py --suite=unit --backend=dawn \
  --build-dir=out/dawn --run-only --filter=DawnTest.ResizeAndSubmit
python3 tools/test-runner.py --suite=dawn-sdk --build-dir=out/dawn-sdk
```

全量单测另建 Debug 目录，移除 `--filter`。仅 Dawn 时关闭 GL、Metal 和 Vulkan，
再用关闭 Dawn 的独立目录运行默认后端。本次 macOS 内存诊断在 Debug 下给
`CMAKE_C_FLAGS` 和 `CMAKE_CXX_FLAGS` 均传入 `-fsanitize=address -fno-omit-frame-pointer`。
浏览器回归在载入 Emscripten 和 Playwright 环境后运行
`python3 tools/test-runner.py --suite=web-harness --build-dir=out/web`。

### iOS 和 Android 安装给独立项目

```bash
common=(-DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release
  -DSKITY_DAWN_BACKEND=ON -DSKITY_DAWN_FETCH=ON -DSKITY_UNIFIED_LIB=ON
  -DSKITY_BUILD_INSTALL=ON -DSKITY_GL_BACKEND=OFF -DSKITY_MTL_BACKEND=OFF
  -DSKITY_VK_BACKEND=OFF -DSKITY_IO_MODULE=OFF -DSKITY_CODEC_MODULE=OFF)
for sdk in iphoneos iphonesimulator; do
  cmake -B "out/$sdk" -G Ninja "${common[@]}" -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_SYSROOT="$sdk" -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DSKITY_CT_FONT=ON || exit 1
done
python3 tools/test-runner.py --suite=dawn-sdk --no-configure --build-dir=out/iphoneos
python3 tools/test-runner.py --suite=dawn-sdk --no-configure --build-dir=out/iphonesimulator \
  --dawn-simulator "$BOOTED_SIMULATOR_UDID"
cmake -B out/android -G Ninja "${common[@]}" \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_shared
python3 tools/test-runner.py --suite=dawn-sdk --no-configure --build-dir=out/android
```

模拟器参数使用已启动设备的 UDID。移动端本次使用核对哈希后预解压的同版 SDK
和头文件，可用 `FETCHCONTENT_SOURCE_DIR_SKITY_DAWN_SDK` 和
`FETCHCONTENT_SOURCE_DIR_SKITY_DAWN_HEADERS` 指向对应目录。独立项目只消费安装产物。
报告中的 `native_run`、`simulator_run`、`cross_link` 分别对应本机运行、
模拟器运行、交叉链接。Android 真机宿主可从渲染线程调用
`TestAndroidWindow(ANativeWindow*)`，窗口需要在测试期间保持有效。

## 本机验收记录

2026-12-26 在 Apple M5 Max、macOS 26.4.1、arm64 上，以原生 Metal 作为对照。
基线为 `03b05139ca9907d85b3d1044d3e9a9e2f7158fc4`。以下数字按用例计数，
不同构建会重复运行相同用例，不累加为总覆盖量。

| 配置 | 通过 | 跳过 | 失败 | 说明 |
| --- | ---: | ---: | ---: | --- |
| 默认关闭 Dawn | 1245 | 3 | 0 | GL、Metal、Vulkan |
| 仅 Dawn | 1177 | 0 | 0 | 外部 Dawn SDK |
| 四后端 Debug | 1264 | 3 | 0 | 带原生窗口用例 |
| 四后端 Release | 1262 | 3 | 2 | 两项 Arena 测试见下文 |
| Release 专项 | 48 | 0 | 0 | WebGPU、Dawn、ShaderWriter |
| ASan 专项 | 19 | 0 | 0 | WebGPU、Dawn |
| 统一库单测 | 34 | 0 | 0 | 含 C ABI 绘制、回读和释放 |
| Dawn 图形 / 文字 | 258 / 8 | 51 / 5 | 0 | 未更换基准图，未调整容差 |
| Metal 图形 / 文字 | 284 / 8 | 25 / 5 | 0 | 同一 Release 构建 |
| GL 图形 / 文字 | 308 / 11 | 1 / 2 | 0 | 本机测试环境 |
| Vulkan 图形 / 文字 | 273 / 8 | 36 / 5 | 0 | 本机测试环境 |
| 浏览器 WebGPU | 18 | 0 | 0 | Emscripten 和 Chromium |

单独将本次补丁应用于基线，在无其他本地功能改动的检出中重跑 Release 专项、
Dawn 图形和文字，结果一致。三项 Vulkan 跳过分别需要 dualSrcBlend、校验层和
portability subset。两项 Release 失败为 `Arena.AllocateZeroByte` 和
`Arena.NotAlignedToPowersOfTwo`，均要求触发 `DEBUG_CHECK` 终止进程。
关闭 Dawn 的 Release 构建也能复现，Debug 通过。没有改动这两项测试。

Dawn 图形的跳过包含 26 个强制 framebuffer fetch 用例、15 个要求原生高级混合的
用例和 10 个 GL 专项。目标颜色读取走纹理复制路径。文字跳过 3 个 GL 和 2 个
软件用例。上述跳过不代表相应硬件特性已经支持。窗口用例覆盖 resize、放弃帧、
过期帧、非整数缩放、主动销毁设备、重建和连续失败后切换到 Metal 再绘制。
主动销毁模拟设备丢失，仍需真实驱动重置和系统后台切换演练。

| 安装目标 | 独立消费者 | 安装目录中的动态库大小 |
| --- | --- | --- |
| macOS arm64 | 成功运行、校验像素、CAMetalLayer 呈现 | Skity 2.57 MiB，Dawn 8.52 MiB |
| iOS 26.5 模拟器 arm64 | 成功运行、校验像素、CAMetalLayer 呈现 | 合并后 10.17 MiB |
| iOS arm64 | 已交叉链接，最低目标版本 15.0 | 合并后 10.10 MiB |
| Android arm64-v8a | 已交叉链接，NDK 28.2.13676358，API 26 | Skity 21.17 MiB，Dawn 13.98 MiB |

大小为本次 Release 安装文件的字节数除以 1,048,576，未做应用商店切片或压缩。
统计不含宿主依赖和签名，不能据此推算线上安装包净增量。需在目标包分别计量
关闭和开启 Dawn 的产物，特别检查 Android 的符号剥离和共享 C++ 运行库。

### 帧耗时

Release 下 7 个场景分别运行 NoAA、4× MSAA、CoverageAA，Dawn 和 Metal 共 42 组。
每组 Google Benchmark 最短计时时间 0.5 秒。表中为 4× MSAA，单位为毫秒，
每格顺序为 Dawn / Metal。计时从获取画布到等待 GPU 完成，排除上下文创建与
窗口显示。首帧为该轮新建 context 的第一帧，系统驱动可能已有缓存，后续分位数
排除首帧。这组串行测试不等同于应用的屏幕刷新率。

| 场景 | 首帧 | P50 | P95 | P99 |
| --- | ---: | ---: | ---: | ---: |
| 字形网格 | 11.04 / 10.45 | 2.97 / 1.22 | 3.04 / 1.26 | 3.08 / 1.30 |
| 图片网格 | 23.77 / 6.89 | 2.11 / 0.49 | 2.52 / 0.53 | 2.58 / 0.55 |
| 八层混合 | 16.56 / 9.16 | 4.37 / 0.94 | 4.65 / 0.98 | 4.80 / 1.01 |
| CanvasMark Paths | 14.46 / 8.69 | 3.34 / 1.96 | 3.51 / 2.01 | 3.56 / 2.04 |
| CanvasMark Suits | 25.97 / 15.15 | 9.08 / 5.44 | 9.61 / 5.57 | 10.30 / 5.70 |
| Tiger 1000 | 21.94 / 9.31 | 2.94 / 1.76 | 3.10 / 1.80 | 3.16 / 1.83 |
| Flutter 01 | 18.42 / 13.05 | 3.36 / 1.73 | 3.49 / 1.78 | 3.69 / 1.80 |

上一轮 CanvasMark Suits 4× MSAA 出现过 P95 18.58、P99 43.30 毫秒。
将该用例单独运行三次，每次最短计时 2 秒，Dawn P95 为 9.21、9.25、9.37 毫秒，
Metal 为 5.58、5.57、5.55 毫秒。波动原因未确定。首帧、MSAA 图像和多层混合
仍是性能风险。优先检查首帧管线创建、离屏附件和多次 resolve 的开销。
使用 `--benchmark-precompile` 可单独测量默认管线预热，评估时把预热时间计入启动成本。

### 连续绘制

`DawnTest.ResizeAndSubmit` 每 30 帧切换目标尺寸与 1× / 4× 采样，绘制 Multiply
混合并回读中心点。分辨率在 257×193 到 449×193 之间。指定运行时长时每帧至少
间隔约 16.7 毫秒，提交计时不含限速和周期回读。内存为进程物理占用采样，
包含测试框架及耗时记录，无法单独反映 GPU 显存。长测与其他本机任务有重叠。

| 构建 | 时长 | 帧数 | 提交 P50 / P95 / P99（毫秒） | 热身 / 峰值 / 末次（MiB） |
| --- | ---: | ---: | --- | --- |
| 初版 | 30 分钟 | 79,840 | 0.289 / 0.489 / 0.596 | 361.34 / 366.03 / 359.47 |
| 优化后的共享运行库 | 30 分钟 | 78,715 | 0.280 / 0.487 / 0.597 | 361.63 / 364.89 / 360.50 |
| 加入提交失败保护后的最终构建 | 3 分钟 | 8,236 | 0.317 / 0.508 / 0.600 | 356.44 / 357.66 / 356.05 |
| 同一最终构建 | 30 分钟 | 82,507 | 0.314 / 0.511 / 0.610 | 361.59 / 367.30 / 362.14 |

四轮均通过像素校验。最终版四后端 Release 长测完成 2,750 次中心点回读，
末次占用比热身采样高 0.55 MiB。测试自身会保存每帧计时，单次进程采样差值无法
证明有无泄漏。签名发布包仍需在真实窗口和目标设备上测试并做泄漏检测。

### 灰度和回退

1. 维持构建开关默认关闭。验收包同时包含现有原生后端与 Dawn，先限定设备和
   应用版本。宿主在创建 context 前检查远端开关、设备能力和上次启动结果。
   显式强制 Dawn 的验证任务必须在缺设备或初始化失败时报告失败。
2. 示例程序的 `dawn-auto` 演示可恢复策略。窗口最小化暂停取帧，过期重配，
   暂时失败限次重试。丢失或持续失败后最多重建一次 context，仍失败时尝试
   第一个已编译的备选后端，顺序为 Metal、GL、Vulkan、软件。仅构建 Dawn
   的安装包没有其他硬件后端。生产宿主需接入自己的策略、日志和关闭开关。
3. 按设备族记录系统、驱动、Dawn 版本、目标尺寸、AA、初始化耗时、首帧、
   帧分位数、设备丢失、校验失败和回退后第一帧结果。远程关闭时停止取帧，
   丢弃旧设备资源，切回已验收后端并重放业务内容。本次只在示例中演练本地回退。
4. 发布前在签名的真实宿主中完成目标设备矩阵，分别测试旋转、前后台、低内存、
   长时复杂场景和连续故障恢复。上线前确认帧耗时、首帧、内存和包体预算，
   禁止将交叉链接或模拟器通过等同于真机验收。Windows 和 Linux 尚未在目标机
   验证。若业务涉及视频纹理或外部同步，还需单独实现和验证对应的共享路径。
