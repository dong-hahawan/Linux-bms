# Day 02｜匹配目标内核的模块构建与三次加载/卸载

当前已选 i.MX6ULL SoC，具体开发板、镜像、内核 release、KDIR 和工具链均未定。本次没有生成 .ko，也没有登录板卡运行模块；G0 尚未通过。

## 1. 先记录平台

在目标板保存 uname -a、uname -r 和供应商镜像/BSP 版本。在实际 Linux 构建环境记录内核源码提交、.config、构建输出目录和交叉工具链版本，补入 platform-lock.md。

外置模块使用目标内核 Kbuild。需要匹配的配置、头文件和构建产物；CONFIG_MODVERSIONS=y 时，modules_prepare 本身不会生成 Module.symvers。[Linux 官方外置模块文档](https://docs.kernel.org/kbuild/modules.html)

不要直接使用 Windows/Git Bash 或构建主机的任意内核头文件来宣称 i.MX6ULL 模块可用。供应商 BSP 的实际构建方式优先；不要求为了本示例从零移植整板。

## 2. 在 Linux 构建

以下路径/前缀是占位示意，必须换成供应商匹配目录。仓库建议放在 Linux 原生文件系统的无空格路径：

~~~sh
sh tools/linux/day01_preflight.sh --kdir /actual/target-kernel-build --arch arm --cross-prefix /actual/sdk/bin/arm-prefix-
make -C kernel/tutorial/day01_hello KDIR=/actual/target-kernel-build ARCH=arm CROSS_COMPILE=/actual/sdk/bin/arm-prefix-
modinfo kernel/tutorial/day01_hello/day01_hello.ko
~~~

CONFIG_MODULES=y、CONFIG_MODULE_UNLOAD=y 是本日加载/卸载的前提；版本符号和签名按目标内核要求处理，不使用强制加载/卸载选项绕过错误。预检通过不等于构建成功；vermagic 的 release 一致也不能独自证明源码/配置/符号完全匹配。

保留构建命令、实际完整输出、工具链版本及 .ko 哈希。原有模块只打印 loaded/unloaded，不申请 GPIO，不访问电池或 SPI。

## 3. 在真实目标板运行

将 .ko 和本仓库的 tools/linux/day02_module_cycle.sh 放在目标板，确认以 root 身份执行、安装了 kmod 工具且能读 dmesg；然后手动运行：

~~~sh
sh tools/linux/day02_module_cycle.sh --module /actual/day01_hello.ko --output /actual/evidence/day02-run1 --cycles 3
~~~

脚本仅接受 day01_hello，拒绝启动时已经加载的同名模块，要求新证据目录，核对 release；逐次执行 insmod/rmmod、检查 /sys/module 状态并保存日志。失败时停止，并尝试清理本次成功加载的模块，不覆盖已有证据、不自动提权。

实际板上若只有不支持 modinfo -F 的 BusyBox 工具，可安装 BSP 对应 kmod，或按 kernel/tutorial/day01_hello/README.md 手动重复 3 次并保留证据。本次尚未验证该 BSP 的工具兼容性。

## 4. 验收记录

- [ ] 明确板型、镜像、内核、KDIR、SDK 和源码/配置对应关系。
- [ ] 保存真实 .ko 编译成功输出和文件哈希。
- [ ] cycles.csv 中三次 loaded/unloaded 均成功。
- [ ] 人工核对每次对应的 loaded/unloaded 日志；没有新增 warning/oops。
- [ ] MCU 下载/UART、测量输入、SPI/GPIO 引出和恢复条件也已核对，才判断 G0。

本机 Windows 只执行 shell 语法、帮助与参数拒绝检查；本页所有目标板勾选仍为空。
