# Day 01：最小 Linux 外置内核模块

本例只验证“内核构建环境 → .ko → 目标板加载/卸载”。没有 SPI、GPIO、设备树匹配、字符设备或工作项。它是后续驱动的平台预检，不单独包装为简历项目。

用户已确定采用 i.MX6ULL；具体厂商板卡与内核版本仍未确认。SoC 型号不自动决定开发板接线、内核版本、设备树或交叉工具链前缀。

## 文件

| 文件 | 用途 |
| --- | --- |
| day01_hello.c | 两个带中文接口说明的加载/卸载函数 |
| Kbuild | 由目标内核编译 day01_hello.ko |
| Makefile | 显式 KDIR、配置检查、构建和清理入口 |
| check-kbuild.sh | Makefile 使用的只读构建产物检查与帮助 |
| ../../../tools/linux/day01_preflight.sh | 项目根目录下的只读环境预检脚本 |

上表脚本的实际仓库路径是 tools/linux/day01_preflight.sh；从本目录返回项目根目录需三层（../../..），请优先在项目根目录执行文中预检命令。

## 开始前一次核对

1. 获得具体板卡的已验证镜像、串口登录和刷回办法。
2. 获得与运行目标镜像匹配的内核构建目录、配置、源码版本和工具链；KDIR 可指内核源码目录或独立输出目录，但必须含所需生成产物。
3. 配置 CONFIG_MODULES=y 和 CONFIG_MODULE_UNLOAD=y。实际启动内核是否使用该配置，须通过板卡资料、/proc/config.gz（若有）或镜像构建记录交叉核对。
4. 若 CONFIG_MODVERSIONS=y，取得匹配构建产生的 Module.symvers。modules_prepare 本身不生成它。
5. 若平台强制模块签名，按现有可信签名流程执行；本例不修改启动安全或签名策略。
6. 在 Linux 原生文件系统内构建；目录建议不含空格。Windows 生成的 .exe 或 PC 上的语法检查不能替代内核模块构建。

## 先运行只读预检

在项目根目录执行，先把示例路径替换为真实值：

~~~sh
sh tools/linux/day01_preflight.sh --help
sh tools/linux/day01_preflight.sh --kdir /actual/kernel-build --arch arm --cross-prefix /actual/toolchain/bin/prefix-
~~~

上面的 arm 与 prefix- 只是交叉构建形式示意。对实际 i.MX6ULL Linux 目标通常采用 ARCH=arm，但工具链前缀必须取自供应商 SDK，不能由 uname -m 猜测。原生目标板构建可不传 --arch/--cross-prefix。

脚本只读取目录、配置、uname 与工具路径；不编译、不加载、不写系统文件。返回 0 只代表脚本列出的检查项通过，不证明镜像/源码确实匹配。请保存完整输出并与平台版本记录对照。

## 构建

进入 kernel/tutorial/day01_hello 目录，在 Linux 中执行。原生构建形式：

~~~sh
make help
make check KDIR=/actual/kernel-build
make KDIR=/actual/kernel-build
~~~

交叉构建形式：

~~~sh
make KDIR=/actual/kernel-build ARCH=arm CROSS_COMPILE=/actual/toolchain/bin/prefix-
~~~

KDIR 必须显式指定，不默认使用构建主机的 /lib/modules/$(uname -r)/build，避免在 x86 虚拟机上编出错误架构的模块。ARCH 和 CROSS_COMPILE 未设置时按原生构建交给 Kbuild 处理。

预期生成 day01_hello.ko。构建失败时，保存完整命令、错误和目标版本；不要用强制加载绕过版本或符号错误。Makefile 没有 modules_install、sudo、insmod 或 rmmod 自动目标。

## 目标板手动验收

将 .ko 复制到目标板后，先记录：

~~~sh
uname -a
modinfo ./day01_hello.ko
~~~

检查 modinfo 的 vermagic、依赖和架构相关信息；vermagic 看起来一致仍不保证所有符号、配置和签名匹配。可用 file/readelf 辅助查看 .ko 架构。不要在 x86 虚拟机上加载面向 ARM 交叉编译的 .ko。

在目标板具备相应权限的 shell 中，逐条手动执行：

~~~sh
insmod ./day01_hello.ko
dmesg | tail -n 20
lsmod
rmmod day01_hello
dmesg | tail -n 20
~~~

预期日志包含：

~~~text
day01_hello: loaded; version=0.1.0; purpose=kernel_module_baseline
day01_hello: unloaded; baseline cleanup complete
~~~

本日先完成一次并记录；Day 02 再以三次加载/卸载作为基线验收目标。日志无法读取时记录权限限制并按板卡既有管理方式获取，不把“看不到日志”直接解释为模块没有加载。

内核若不允许卸载，不能将强制卸载当作通过；解决平台配置或登记阻塞。模块只打印日志，没有自编长期对象，因此卸载不涉及后续驱动的复杂并发收束。

## 常见失败

| 现象 | 优先核对 |
| --- | --- |
| KDIR 为空/缺少生成头文件 | 指定真实且准备完整的目标内核构建目录 |
| Exec format error / invalid module format | .ko 架构、内核 release、配置、符号版本，查看实际 dmesg |
| Unknown symbol | 匹配的 Module.symvers、目标内核导出符号及依赖 |
| Required key not available / 签名拒绝 | 目标平台既有可信签名流程 |
| 卸载不支持 | 实际启动内核的 CONFIG_MODULE_UNLOAD 与权限 |
| 编译成功但目标板无变化 | 模块是否复制正确、实际 insmod 返回值、日志权限与版本 |

## 实际验证边界

本包可在当前 Windows 环境做源文件检查、shell 语法检查与 Makefile 参数/拒绝路径检查。**没有目标板、匹配内核构建树和 ARM 工具链时，不能声称已编出可加载的 ARM .ko，更不能声称已在板上加载。**

正式验收记录至少包含：具体板卡、运行内核、镜像/源码版本、KDIR、配置、工具链、完整构建命令、insmod/rmmod 返回、日志和日期。请在项目 docs 的 Day 01 记录中保存，状态按“已构建 / 已在目标板验证”分别登记。

## 官方依据

- [Linux 外置模块构建](https://docs.kernel.org/kbuild/modules.html)：Kbuild、M/KDIR、Module.symvers 与生成 .ko。
- [Linux 模块入口/退出](https://docs.kernel.org/driver-api/basics.html#driver-entry-and-exit-points)：module_init / module_exit 的调用关系。

查阅日期：2026-10-29；实际 API 和构建环境以目标板冻结版本为准。
