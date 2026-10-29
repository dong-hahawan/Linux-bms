# 第三方来源与许可

唯一 MCU 主工程 firmware/stm32_bms 由 STM32CubeMX 6.18.1-RC2 配合 STM32CubeF4 V1.28.3 实际生成，所需 HAL/CMSIS 源码复制到项目内 Drivers。

版本、提交、文件清单和摘要见 docs/stm32-driver-manifest.json；许可位置见 docs/day01-dependencies.md。原厂源文件版权和许可完整保留，没有将自编应用替换成原厂代码或反向声称手工工程由 CubeMX 生成。

完整生成软件包来自 [ST STM32CubeF4 官方仓库](https://github.com/STMicroelectronics/STM32CubeF4/tree/v1.28.3)，按其固定子模块引用取得 HAL/CMSIS Device；官方说明指出 GitHub ZIP 需另补子模块。

自编 App、USER CODE、PC 测试和 Python 工具为 MIT；Linux 教学模块及 shell 工具为 GPL-2.0-only。编译器及商业 IDE 本体不在源码包中。

接口依据：
- [CubeMX 官方 CLI](https://dev.st.com/stm32cube-docs/stm32cubemx/6.18.1/en/docs/markup/CubeMX_CLI.html)
- [STM32F401RC 数据手册](https://www.st.com/resource/en/datasheet/stm32f401rc.pdf)
- [Linux 外置模块构建](https://docs.kernel.org/kbuild/modules.html)

这些资料核对工具/API；项目的应用文本、调度策略和日程是本仓库设计。
