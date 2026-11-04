#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""用真正的 CubeMX 重生成唯一主工程，并检查 USER CODE 未丢失。"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

from integrate_stm32 import PROJECT, ROOT, generated_skeleton, integrate_keil, portable_ioc, user_blocks


def ascii_alias(target: Path, label: str) -> Path:
    """为带中文的本机路径建立指向同一目录的 ASCII 入口。
    参数：target 为实际目录；label 为固定用途名称。
    返回：指向 target 的路径；不是第二份源码副本。
    限制：仅创建受本工具命名的目录联接，不覆盖既有目标、不删除目录。
    用法：alias = ascii_alias(ROOT, "work")。
    """
    resolved = target.resolve()
    if str(resolved).isascii() and not any(char.isspace() for char in str(resolved)):
        return resolved
    key = hashlib.sha256(str(resolved).encode()).hexdigest()[:10]
    alias = Path(resolved.anchor) / "CodexBuild" / ("bms-" + label + "-" + key)
    alias.parent.mkdir(parents=True, exist_ok=True)
    if alias.exists():
        if alias.resolve() != resolved:
            raise RuntimeError(f"工作入口已指向其他目录：{alias}")
        return alias
    env = os.environ.copy()
    env["BMS_CUBE_LINK"] = str(alias)
    env["BMS_CUBE_TARGET"] = str(resolved)
    subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
                    "$ErrorActionPreference='Stop'; New-Item -ItemType Junction "
                    "-Path $env:BMS_CUBE_LINK -Target $env:BMS_CUBE_TARGET | Out-Null"],
                   env=env, check=True)
    if alias.resolve() != resolved:
        raise RuntimeError("目录联接核对失败")
    return alias


def core_snapshot() -> dict[str, dict[str, str]]:
    """读取当前 Core 的用户区和生成骨架摘要。
    参数：无。返回：相对文件路径到用户区/骨架记录。
    限制：不写入生成代码，换行由文本读取统一。
    用法：before = core_snapshot()。
    """
    result = {}
    for path in sorted((PROJECT / "Core").rglob("*")):
        if path.is_file() and path.suffix.lower() in (".c", ".h"):
            text = path.read_text(encoding="utf-8-sig")
            result[path.relative_to(PROJECT).as_posix()] = {
                "users": user_blocks(text),
                "skeleton": hashlib.sha256(generated_skeleton(text).encode()).hexdigest()
            }
    return result


def main() -> int:
    """运行实际生成、保留校验与 Keil 同步。
    参数：--cubemx-dir 为安装目录，--fw-root 为完整对应 CubeF4 源码目录。
    返回：0 成功；工具、版本或用户代码保留失败时非零退出。
    限制：需要实际安装，不静默安装 CubeMX/编译器；生成后不自动烧录。
    用法：python tools/regenerate_stm32.py --fw-root D:/SDK/STM32Cube_FW_F4_V1.28.3。
    """
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cubemx-dir", default="D:/STM32CubeMX")
    parser.add_argument("--fw-root", default=str(ROOT / ".build-tools/STM32Cube_FW_F4_V1.28.3"))
    parser.add_argument("--expect-stable", action="store_true",
                        help="同一配置再生成时要求生成骨架也完全一致")
    args = parser.parse_args()
    if os.name != "nt":
        raise RuntimeError("本项目重生成脚本当前固定 Windows CubeMX/Keil 流程")
    cube = Path(args.cubemx_dir).resolve()
    java = cube / "jre/bin/java.exe"
    executable = cube / "STM32CubeMX.exe"
    fw = Path(args.fw_root).resolve()
    for path in (java, executable, fw / "package.xml",
                 fw / "Drivers/STM32F4xx_HAL_Driver/Inc/stm32f4xx_hal.h",
                 fw / "Drivers/CMSIS/Device/ST/STM32F4xx/Include/stm32f401xc.h"):
        if not path.is_file():
            raise FileNotFoundError(f"尚未准备生成环境：{path}")
    if "FW.F4.1.28.3" not in (fw / "package.xml").read_text(encoding="latin-1"):
        raise RuntimeError("CubeF4 版本与固定的 V1.28.3 不符")
    lock_path = ROOT / "docs/toolchain-lock.json"
    if lock_path.exists():
        lock = json.loads(lock_path.read_text(encoding="utf-8"))
        expected = lock.get("CubeMXSHA256")
        if expected and hashlib.sha256(executable.read_bytes()).hexdigest() != expected:
            raise RuntimeError("CubeMX 程序摘要与固定版本不符，请核对两台电脑安装版本。")
    before = core_snapshot()
    app_before = {path.relative_to(PROJECT).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
                  for path in (PROJECT / "App").rglob("*") if path.is_file()}
    alias = ascii_alias(ROOT, "work")
    fw_alias = ascii_alias(fw, "fw")
    project_alias = alias / "firmware/stm32_bms"
    evidence = ROOT / "build/cubemx"
    evidence.mkdir(parents=True, exist_ok=True)
    script_file = evidence / "regenerate-main.script"
    # 工程位置由加载的 .ioc 确定，避免 CLI project path 的版本兼容差异。
    commands = [
        "config load " + str(project_alias / "stm32_bms.ioc"),
        "project name stm32_bms",
        'project toolchain "MDK-ARM V5"',
        "project setCustomFWPath " + str(fw_alias),
        "project couplefilesbyip 1",
        "SetStructure Advanced",
        'SetCopyLibrary "copy only"',
        "project generate",
        "config save",
        "exit"
    ]
    script_file.write_text("\n".join(commands) + "\n", encoding="ascii")
    command = [str(java), "--add-exports=java.desktop/sun.awt=ALL-UNNAMED",
               "--add-opens=java.desktop/java.awt=ALL-UNNAMED",
               "-Djavax.net.ssl.trustStoreType=WINDOWS-ROOT", "-Dfile.encoding=UTF8",
               "-jar", str(executable), "-q", str(alias / "build/cubemx/regenerate-main.script")]
    log_path = evidence / "regenerate-main.log"
    print("启动本机 CubeMX；日志：" + str(log_path), flush=True)
    with log_path.open("w", encoding="utf-8") as output:
        result = subprocess.run(command, cwd=project_alias, stdout=output,
                                stderr=subprocess.STDOUT)
    if result.returncode != 0:
        raise RuntimeError(f"CubeMX 退出码 {result.returncode}，见日志")
    log = log_path.read_text(encoding="utf-8", errors="replace")
    if "\nKO" in log or "NumberFormatException" in log or "Generated code:" not in log:
        raise RuntimeError("CubeMX 日志没有证实完整生成成功")
    # 此处先检查，绝不先重新注入用户代码来掩盖生成器丢代码。
    after = core_snapshot()
    checked = 0
    for relative, record in before.items():
        for label, body in record["users"].items():
            if relative not in after or label not in after[relative]["users"]:
                raise RuntimeError(f"生成后丢失用户区：{relative}:{label}")
            if after[relative]["users"][label].strip() != body.strip():
                raise RuntimeError(f"生成后用户代码改变：{relative}:{label}")
            checked += 1
    for relative, digest in app_before.items():
        if hashlib.sha256((PROJECT / relative).read_bytes()).hexdigest() != digest:
            raise RuntimeError("生成器修改了自编应用：" + relative)
    changed = [relative for relative in before
               if relative not in after or before[relative]["skeleton"] != after[relative]["skeleton"]]
    if args.expect_stable and changed:
        raise RuntimeError("同配置再生成出现骨架变化：" + ", ".join(changed))
    keil_path = PROJECT / "MDK-ARM/stm32_bms.uvprojx"
    raw_keil = keil_path.read_text(encoding="utf-8-sig")
    preserved_by_cube = all(path.name in raw_keil for path in (PROJECT / "App/Src").glob("*.c"))
    integrate_keil()
    portable_ioc()
    report = {"CubeMXExecuted": True, "UserBlocksChecked": checked,
              "AllUserCodePreservedBeforeIntegration": True,
              "AppFilesPreserved": len(app_before),
              "GeneratedSkeletonChanged": changed,
              "AppKeilEntryPreservedByCubeMX": preserved_by_cube,
              "KeilIntegrationUpdated": True, "Firmware": "STM32Cube FW_F4 V1.28.3",
              "HardwareTest": "not_run"}
    (evidence / "regeneration-verification.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    skeletons = {relative: record["skeleton"] for relative, record in after.items()}
    (ROOT / "docs/cubemx-generated-skeletons.json").write_text(
        json.dumps(skeletons, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
