# CubeMX 主工程依赖

主工程 Drivers 由真实 CubeMX 生成过程从 STM32CubeF4 V1.28.3 复制，编译使用这些项目内文件。

| 来源 | 固定版本/提交 |
| --- | --- |
| ST STM32CubeF4 | v1.28.3 / 94cae6e83f00e276a11957e7833c01ac3d0bd7af |
| 该版本 HAL 子模块 | b6f0ed3829f3829eb358a2e7417d80bba1a42db7，HAL 1.8.5 |
| 该版本 CMSIS Device 子模块 | 3c77349ce04c8af401454cc51f85ea9a50e34fc1 |
| CMSIS Core | CubeF4 仓库中随该版本提供的 Drivers/CMSIS |

GitHub 的 CubeF4 ZIP 不包含子模块实体；本次按官方仓库引用补齐上述生成所需子模块，未将旧参考工程的精选依赖当成完整 CubeF4 包。未使用受限中间件。

精确下载位置、压缩包摘要和项目中每个 Drivers 文件的摘要保存在 stm32-driver-manifest.json；所有 Drivers 文件已逐项与该官方源码核对。Day 02 增加 ADC，当前复制并核验 82 个驱动/许可文件，软件包版本不变。

许可证保留在：
- firmware/stm32_bms/LICENSE.md：CubeF4 组件许可索引。
- Drivers/STM32F4xx_HAL_Driver/LICENSE.md：BSD-3-Clause。
- Drivers/CMSIS/LICENSE.txt：Apache-2.0。
- Drivers/CMSIS/Device/ST/STM32F4xx/LICENSE.md：Apache-2.0。

Core 生成代码保留 ST 原始声明；App 与 USER CODE 的自编部分按仓库 MIT 许可。完整 SDK、编译器与本机缓存不上传；生成日志和骨架校验记录用于说明真实生成过程。
