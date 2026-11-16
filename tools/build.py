#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""构建唯一的 CubeMX 主工程，并运行不依赖硬件的应用测试。"""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT / "firmware/stm32_bms"


def run(command: list[str], cwd: Path = ROOT) -> None:
    """执行显式参数列表。
    参数：command 为程序和参数；cwd 为工作目录。
    返回：无；程序失败抛出异常。
    限制：不通过 shell 拼接命令，不下载/烧录设备。
    用法：run([cc, "--version"])。
    """
    print("+ " + subprocess.list2cmdline(command), flush=True)
    subprocess.run(command, cwd=cwd, check=True)


def host_build(args: argparse.Namespace, output: Path) -> None:
    """严格编译并运行主工程 App 模块的软件测试。
    参数：args.cc 指定 GCC；output 为产物目录。
    返回：无；编译或断言失败即报错。
    限制：假端口测试不代表 HAL/硬件测量通过。
    用法：python tools/build.py --host。
    """
    cc = args.cc or shutil.which("gcc")
    if not cc and Path("D:/mingw/mingw64/bin/gcc.exe").is_file():
        cc = "D:/mingw/mingw64/bin/gcc.exe"
    if not cc:
        raise FileNotFoundError("找不到主机 GCC，请用 --cc 指定。")
    run([cc, "--version"])
    # 用 Python 标准库独立检查冻结向量，不能让待测 C 实现自行更新预期值。
    run([sys.executable, str(ROOT / "tests/protocol/reference_vectors.py")])
    suites = [
        ("protocol", [PROJECT / "App/Src/bms_protocol.c", PROJECT / "App/Src/bms_service.c",
                      ROOT / "tests/protocol/test_protocol.c"], []),
        ("spi_link", [PROJECT / "App/Src/bms_spi_link.c", PROJECT / "App/Src/bms_runtime.c",
                      PROJECT / "App/Src/bms_protocol.c", PROJECT / "App/Src/bms_service.c",
                      PROJECT / "App/Src/bms_measurement.c", PROJECT / "App/Src/bms_adc_port.c",
                      ROOT / "tests/spi_link/test_spi_link.c"],
         ["-I", str(ROOT / "tests/spi_link/fake_hal"), "-I", str(ROOT / "tests/adc_port/fake_hal")]),
        ("measurement", [PROJECT / "App/Src/bms_measurement.c", ROOT / "tests/measurement/test_measurement.c"], []),
        ("adc_port", [PROJECT / "App/Src/bms_adc_port.c", ROOT / "tests/adc_port/test_adc_port.c"],
         ["-I", str(ROOT / "tests/adc_port/fake_hal")]),
    ]
    for name, sources, extra in suites:
        target = output / ("test_" + name + (".exe" if os.name == "nt" else ""))
        run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wpedantic",
             "-Wconversion", "-Wshadow", "-Wstrict-prototypes", "-Wmissing-prototypes",
             "-O2", *extra, "-I", str(PROJECT / "App/Inc"),
             *[str(path) for path in sources], "-o", str(target)])
        run([str(target)])


def firmware_build(args: argparse.Namespace, output: Path) -> None:
    """通过实际 .uvprojx 完整重建 MCU 主工程。
    参数：args.keil 为现有 UV4 路径，args.arm_tool_dir 用于导出 BIN。
    返回：无；任何编译错误、缺输出或工具版本不符均报错。
    限制：只构建，不连接下载器；不把成功构建等同于烧录/串口验收。
    用法：python tools/build.py --firmware --keil D:/keil5/UV4/UV4.exe。
    """
    if os.name != "nt":
        raise RuntimeError("此固定工程使用 Windows Keil；Linux 上可运行 --host 测试。")
    keil = Path(args.keil).resolve()
    if not keil.is_file():
        raise FileNotFoundError(f"Keil 不存在：{keil}")
    project_file = PROJECT / "MDK-ARM/stm32_bms.uvprojx"
    log_path = output / "keil-build.log"
    log_path.write_text("", encoding="utf-8")
    command = [str(keil), "-r", str(project_file), "-j0", "-o", str(log_path)]
    print("+ " + subprocess.list2cmdline(command), flush=True)
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 0
    result = subprocess.run(command, cwd=project_file.parent, startupinfo=startup,
                            creationflags=subprocess.CREATE_NO_WINDOW)
    log = log_path.read_text(encoding="utf-8", errors="replace")
    print(log, flush=True)
    summary = re.search(r"(\d+) Error\(s\), (\d+) Warning\(s\)", log)
    if result.returncode != 0 or summary is None or summary[1] != "0":
        raise RuntimeError(f"Keil 构建失败，退出码 {result.returncode}；见 {log_path}")
    tree = ET.parse(project_file)
    common = tree.find(".//TargetCommonOption")
    if common is None:
        raise ValueError("Keil 工程缺少输出配置")
    name = common.findtext("OutputName") or "stm32_bms"
    output_dir = project_file.parent / (common.findtext("OutputDirectory") or "").replace("\\", "/")
    for suffix in (".axf", ".hex"):
        source = output_dir / (name + suffix)
        if not source.is_file():
            raise FileNotFoundError(f"Keil 未生成预期产物：{source}")
        shutil.copy2(source, output / ("stm32_bms" + suffix))
    # CubeMX 旧 Keil 模板可能保留 V5 日志标题；检查真实镜像 producer。
    image = (output / "stm32_bms.axf").read_bytes()
    for tool in (b"armclang", b"armasm", b"armlink"):
        marker = b"Component: ARM Compiler 6.16 Tool: " + tool
        if marker not in image:
            raise RuntimeError("镜像未证实使用固定 ARM Compiler 6.16：" + tool.decode())
    print("AXF producer 已确认：armclang / armasm / armlink 均为 ARM Compiler 6.16。")
    maps = list(project_file.parent.rglob(name + ".map"))
    if not maps:
        raise FileNotFoundError("Keil 未生成 map，不能核查内存布局")
    shutil.copy2(maps[0], output / "stm32_bms.map")
    exporter = Path(args.arm_tool_dir) / "fromelf.exe"
    if not exporter.is_file():
        raise FileNotFoundError(f"fromelf 不存在：{exporter}")
    run([str(exporter), "--bin", "--output", str(output / "stm32_bms.bin"),
         str(output / "stm32_bms.axf")])
    print("CubeMX 主工程真实构建完成；尚未连接板卡或烧录。")


def main() -> int:
    """解析构建模式并返回整体退出码。
    参数：--host/--firmware/--all 选择步骤，路径参数只作用于当前构建。
    返回：0 成功，1 构建失败，参数错误由 argparse 返回 2。
    限制：不修改全局 PATH，不安装工具、不加载 Linux 模块。
    用法：python tools/build.py --all。
    """
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--host", action="store_true")
    mode.add_argument("--firmware", action="store_true")
    mode.add_argument("--all", action="store_true")
    parser.add_argument("--cc")
    parser.add_argument("--keil", default="D:/keil5/UV4/UV4.exe")
    parser.add_argument("--arm-tool-dir", default="D:/keil5/ARM/ARMCLANG/bin")
    parser.add_argument("--output", default=str(ROOT / "build/current"))
    args = parser.parse_args()
    output = Path(args.output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    try:
        if args.host or args.all:
            host_build(args, output)
        if args.firmware or args.all:
            firmware_build(args, output)
    except (OSError, RuntimeError, ValueError, subprocess.CalledProcessError) as error:
        print(f"构建失败：{error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
