#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""检查单一主工程、生成边界、库完整性与 Keil 可移植路径。"""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import re
import xml.etree.ElementTree as ET

from integrate_stm32 import PROJECT, ROOT, generated_skeleton


def digest(path: Path) -> str:
    """计算一个实际文件的 SHA256。
    参数：path 为文件路径。返回：小写十六进制摘要。
    限制：仅只读，不从网络补齐缺失文件。
    用法：digest(PROJECT / "stm32_bms.ioc")。
    """
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> int:
    """验证工程契约并输出小型报告。
    参数：无，默认检查当前仓库。
    返回：0 通过；路径、摘要或生成骨架错误时抛出异常并非零退出。
    限制：不执行 MCU 烧录或 Linux 模块加载；构建由 build.py 负责。
    用法：python tools/verify_stm32.py。
    """
    firmware = ROOT / "firmware"
    iocs = list(firmware.rglob("*.ioc"))
    projects = list(firmware.rglob("*.uvprojx"))
    if iocs != [PROJECT / "stm32_bms.ioc"] or projects != [PROJECT / "MDK-ARM/stm32_bms.uvprojx"]:
        raise ValueError("firmware 下不止一个主 .ioc/.uvprojx")
    mains = list(firmware.rglob("main.c"))
    if mains != [PROJECT / "Core/Src/main.c"]:
        raise ValueError("MCU 有效源码中不止一个 main.c")
    config = dict(line.split("=", 1) for line in iocs[0].read_text(encoding="utf-8-sig").splitlines()
                  if "=" in line and not line.startswith("#"))
    expected = {"Mcu.CPN": "STM32F401RCT6", "MxCube.Version": "6.18.1",
                "ProjectManager.KeepUserCode": "true", "ProjectManager.LastFirmware": "false",
                "ProjectManager.FirmwarePackage": "STM32Cube FW_F4 V1.28.3",
                "USART2.BaudRate": "115200", "PA2.Signal": "USART2_TX",
                "PA3.Signal": "USART2_RX", "PA13.Signal": "SYS_JTMS-SWDIO",
                "PA14.Signal": "SYS_JTCK-SWCLK", "RCC.SYSCLKFreq_VALUE": "16000000",
                "PA0-WKUP.Signal": "ADCx_IN0", "SH.ADCx_IN0.0": "ADC1_IN0,IN0",
                "ADC1.ClockPrescaler": "ADC_CLOCK_SYNC_PCLK_DIV4",
                "ADC1.Resolution": "ADC_RESOLUTION_12B", "ADC1.ContinuousConvMode": "DISABLE",
                "ADC1.ExternalTrigConv": "ADC_SOFTWARE_START",
                "ADC1.SamplingTime-0\\#ChannelRegularConversion": "ADC_SAMPLETIME_480CYCLES",
                "ProjectManager.StackSize": "0x1000",
                "SPI2.Mode": "SPI_MODE_SLAVE", "SPI2.NSS": "SPI_NSS_HARD_INPUT",
                "SPI2.CLKPolarity": "SPI_POLARITY_LOW", "SPI2.CLKPhase": "SPI_PHASE_1EDGE",
                "PB12.Signal": "SPI2_NSS", "PB13.Signal": "SPI2_SCK",
                "PB14.Signal": "SPI2_MISO", "PB15.Signal": "SPI2_MOSI",
                "PB0.GPIO_Label": "REQ_READY", "PB1.GPIO_Label": "RESP_READY",
                "PB12.GPIO_Label": "BMS_NSS", "PB12.GPIO_PuPd": "GPIO_PULLUP"}
    for key, value in expected.items():
        if config.get(key) != value:
            raise ValueError(f".ioc 配置异常：{key}={config.get(key)!r}")
    if config.get("ProjectManager.CustomerFirmwarePackage"):
        raise ValueError(".ioc 仍绑定本机固件仓库")
    if re.search(r"[A-Za-z]:[\\/]", iocs[0].read_text(encoding="utf-8-sig")):
        raise ValueError(".ioc 包含电脑绝对路径")
    tree = ET.parse(projects[0])
    names: set[str] = set()
    for node in tree.findall(".//FilePath"):
        raw = node.text or ""
        if re.search(r"[A-Za-z]:", raw):
            raise ValueError("Keil 源文件含绝对路径：" + raw)
        source = (projects[0].parent / raw.replace("\\", "/")).resolve()
        if not source.is_file() or not source.is_relative_to(PROJECT.resolve()):
            raise ValueError("Keil 源文件不在项目内或不存在：" + raw)
        key = str(source).lower()
        if key in names:
            raise ValueError("Keil 源文件重复：" + raw)
        names.add(key)
    for node in tree.findall(".//Cads/VariousControls/IncludePath"):
        for raw in (node.text or "").split(";"):
            if not raw:
                continue
            path = (projects[0].parent / raw.replace("\\", "/")).resolve()
            if re.search(r"[A-Za-z]:", raw) or not path.is_dir() or not path.is_relative_to(PROJECT.resolve()):
                raise ValueError("Keil include 不是项目内相对路径：" + raw)
    manifest = json.loads((ROOT / "docs/stm32-driver-manifest.json").read_text(encoding="utf-8"))
    actual_drivers = {p.relative_to(PROJECT).as_posix() for p in (PROJECT / "Drivers").rglob("*") if p.is_file()}
    if actual_drivers != {item["Path"] for item in manifest["Files"]}:
        raise ValueError("实际 Drivers 文件集合与来源清单不一致")
    for item in manifest["Files"]:
        path = PROJECT / item["Path"]
        if path.stat().st_size != item["Bytes"] or digest(path) != item["SHA256"]:
            raise ValueError("Driver 摘要不符：" + item["Path"])
    skeletons = json.loads((ROOT / "docs/cubemx-generated-skeletons.json").read_text(encoding="utf-8"))
    for relative, expected_hash in skeletons.items():
        text = (PROJECT / relative).read_text(encoding="utf-8-sig")
        actual = hashlib.sha256(generated_skeleton(text).encode()).hexdigest()
        if actual != expected_hash:
            raise ValueError("CubeMX 生成区域出现未记录修改：" + relative)
    report = {"SingleMCUProject": True, "SingleMCUMain": True,
              "KeilSources": len(names), "ProjectRelativePaths": True,
              "CopiedDriverFiles": len(manifest["Files"]),
              "GeneratedSkeletons": len(skeletons), "IOCConfiguration": "passed",
              "HardwareValidation": "not_run", "LinuxModuleBuild": "not_run"}
    output = ROOT / "build/current/project-verification.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
