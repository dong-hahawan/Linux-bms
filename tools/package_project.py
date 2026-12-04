#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""从当前干净 Git 版本生成与唯一主工程一致的完整源码包。"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import struct
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
PREFIX = "Linux_BMS_Day05_CubeMX_Main"


def sha256(data: bytes) -> str:
    """计算完整性摘要。
    参数：data 为任意字节。返回：SHA256 十六进制字符串。
    限制：不代表硬件验证或身份认证。
    用法：sha256(path.read_bytes())。
    """
    return hashlib.sha256(data).hexdigest()


def git_output(*args: str) -> bytes:
    """读取当前仓库的 Git 元数据。
    参数：args 为明确的只读 Git 子命令参数。
    返回：命令标准输出字节；失败传播异常。
    限制：不提交、不推送，也不修改仓库配置。
    用法：git_output("rev-parse", "HEAD")。
    """
    return subprocess.check_output(["git", *args], cwd=ROOT)


def image_check(binary: bytes, text: str, axf: bytes) -> dict[str, int]:
    """检查固件向量、HEX 内容与实际编译器标记。
    参数：binary 为 BIN；text 为 HEX；axf 为同一构建的 AXF。
    返回：BIN 字节数、初始栈与复位入口。
    限制：文件检查不执行硬件指令，也不触发烧录。
    用法：image_check(bin_data, hex_text, axf_data)。
    """
    if not 8 <= len(binary) <= 0x40000:
        raise ValueError("BIN 不在 STM32F401RC Flash 容量内")
    sp, reset = struct.unpack_from("<II", binary)
    if not (0x20000000 < sp <= 0x20010000 and sp % 8 == 0):
        raise ValueError("初始栈不在 64 KiB SRAM 内")
    if not (reset & 1 and 0x08000000 <= (reset & ~1) < 0x08000000 + len(binary)):
        raise ValueError("复位入口不是有效 Flash Thumb 地址")
    if axf[:6] != b"\x7fELF\x01\x01" or struct.unpack_from("<H", axf, 18)[0] != 40:
        raise ValueError("AXF 不是 ELF32 little-endian ARM 文件")
    for tool in (b"armclang", b"armasm", b"armlink"):
        if b"Component: ARM Compiler 6.16 Tool: " + tool not in axf:
            raise ValueError("AXF 编译器标记不匹配")
    memory: dict[int, int] = {}
    base = 0
    eof = False
    for line in text.splitlines():
        if not line.startswith(":") or eof:
            raise ValueError("HEX 行格式异常")
        row = bytes.fromhex(line[1:])
        if len(row) < 5 or len(row) != row[0] + 5 or sum(row) % 256:
            raise ValueError("HEX 校验和/长度错误")
        length, offset, kind = row[0], int.from_bytes(row[1:3], "big"), row[3]
        data = row[4:4 + length]
        if kind == 0:
            for index, byte in enumerate(data):
                address = base + offset + index
                if address in memory:
                    raise ValueError("HEX 数据地址重复")
                memory[address] = byte
        elif kind == 1:
            eof = True
        elif kind == 4 and length == 2:
            base = int.from_bytes(data, "big") << 16
        elif kind == 5 and length == 4:
            pass
        else:
            raise ValueError("HEX 记录类型/长度不支持")
    if not eof or len(memory) != len(binary):
        raise ValueError("HEX/BIN 大小不一致")
    if bytes(memory[0x08000000 + index] for index in range(len(binary))) != binary:
        raise ValueError("HEX/BIN 字节不一致")
    return {"BinaryBytes": len(binary), "InitialMSP": sp, "ResetVector": reset}


def main() -> int:
    """打包当前 Git 跟踪的源码及本次构建产物。
    参数：--output 指定 ZIP，默认位于 outputs。
    返回：0 成功；代码未提交或校验失败时异常退出。
    限制：不含 .git、完整 SDK、备份或编译器；不会从历史参考工程取源码。
    用法：提交当前代码后执行 python tools/package_project.py。
    """
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", default=str(ROOT / "outputs" / (PREFIX + ".zip")))
    args = parser.parse_args()
    revision = git_output("rev-parse", "HEAD").decode().strip()
    if git_output("status", "--porcelain", "--untracked-files=normal").strip():
        raise RuntimeError("源码有未提交变化，先提交再打包")
    subprocess.run([sys.executable, str(ROOT / "tools/verify_stm32.py")], cwd=ROOT, check=True)
    names = [name.decode("utf-8") for name in git_output("ls-files", "-z").split(b"\0") if name]
    files = {name: (ROOT / name).read_bytes() for name in names}
    if any(name.startswith(("backups/", ".build-tools/", "firmware/day01_uart/", "third_party/")) for name in files):
        raise ValueError("Git 中仍含旧参考工程或完整本机依赖")
    for suffix in (".axf", ".hex", ".bin", ".map"):
        files["prebuilt/stm32_bms" + suffix] = (ROOT / "build/current" / ("stm32_bms" + suffix)).read_bytes()
    host_elf = ROOT / "build/current/spi_probe.arm-linux-musleabihf"
    if host_elf.is_file():
        files["prebuilt/spi_probe.arm-linux-musleabihf"] = host_elf.read_bytes()
    image = image_check(files["prebuilt/stm32_bms.bin"],
                        files["prebuilt/stm32_bms.hex"].decode("ascii"),
                        files["prebuilt/stm32_bms.axf"])
    files["SOURCE_REVISION.txt"] = (revision + "\n").encode("ascii")
    hashes = {name: sha256(data) for name, data in sorted(files.items())}
    files["archive-files.sha256"] = "".join(f"{value}  {name}\n" for name, value in hashes.items()).encode("utf-8")
    destination = Path(args.output).resolve()
    destination.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(destination, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as package:
        for name, data in sorted(files.items()):
            info = zipfile.ZipInfo(PREFIX + "/" + name)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = ((0o755 if name.endswith((".sh", ".arm-linux-musleabihf")) else 0o644) | 0o100000) << 16
            package.writestr(info, data)
    with zipfile.ZipFile(destination) as package:
        if package.testzip() is not None:
            raise ValueError("ZIP CRC 失败")
        for name in package.namelist():
            member = PurePosixPath(name)
            if member.is_absolute() or ".." in member.parts or member.parts[0] != PREFIX:
                raise ValueError("ZIP 成员路径异常")
        for name, data in files.items():
            if package.read(PREFIX + "/" + name) != data:
                raise ValueError("ZIP 文件与当前源码不同：" + name)
    report = {"SourceRevision": revision, "Archive": destination.name,
              "ArchiveBytes": destination.stat().st_size,
              "ArchiveSHA256": sha256(destination.read_bytes()),
              "Members": len(files), "ZIPCRC": "passed",
              "CurrentSourceComparison": "passed", "Image": image,
              "HardwareTest": "not_run", "LinuxModuleBuild": "not_run",
              "Files": hashes}
    destination.with_suffix(".verification.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({key: value for key, value in report.items() if key != "Files"},
                     ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
