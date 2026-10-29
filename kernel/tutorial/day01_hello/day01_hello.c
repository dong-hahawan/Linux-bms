// SPDX-License-Identifier: GPL-2.0-only
/*
 * Day 01：最小外置内核模块。
 *
 * 目标：验证当前目标板的内核模块构建、加载和卸载链路。
 * 本模块只打印日志，不申请 GPIO、不访问寄存器、不接入 SPI，
 * 也不创建工作项或用户态接口。
 */

#define pr_fmt(fmt) "day01_hello: " fmt

#include <linux/init.h>
#include <linux/module.h>
#include <linux/printk.h>

/**
 * day01_hello_init() - 加载 Day 01 模块并记录可识别的日志。
 *
 * 参数：无；void 表示该函数不接收参数。
 * 返回：0，表示此次模块初始化成功。
 * 调用上下文：模块加载的进程上下文；本实现只调用内核日志接口。
 * 前提与限制：必须由匹配目标内核构建产物的 Kbuild 编译，
 *   不能把 PC 用户态编译或其他内核版本的编译等同于目标板验证。
 * 基本用法：module_init() 注册本函数；用户在目标板确认环境后，
 *   手动执行 insmod day01_hello.ko，由内核调用，不能由应用直接调用。
 * 资源所有权：本例不分配长期资源，初始化失败回滚将在后续驱动阶段学习。
 */
static int __init day01_hello_init(void)
{
	pr_info("loaded; version=0.1.0; purpose=kernel_module_baseline\n");
	return 0;
}

/**
 * day01_hello_exit() - 卸载 Day 01 模块并记录退出日志。
 *
 * 参数：无。
 * 返回：无。
 * 调用上下文：正常模块卸载的进程上下文。
 * 前提与限制：依赖目标内核允许模块卸载；不使用强制卸载。
 * 基本用法：module_exit() 注册本函数；用户手动执行
 *   rmmod day01_hello，内核在卸载模块时调用。
 * 资源所有权：本例没有 IRQ、工作项、缓冲或设备节点需要清理。
 *   后续增加任何资源时，必须同时增加对应的退出与失败路径。
 */
static void __exit day01_hello_exit(void)
{
	pr_info("unloaded; baseline cleanup complete\n");
}

module_init(day01_hello_init);
module_exit(day01_hello_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Linux-bms learning project");
MODULE_DESCRIPTION("Day 01 external kernel module baseline");
MODULE_VERSION("0.1.0");
