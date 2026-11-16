#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""构建主机工具：本机无硬件自检，以及可选的 ARM Linux 静态交叉编译。"""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
from build import ROOT, PROJECT


def main() -> int:
    """构建并验证工具。
    参数：--arm 额外执行真实 ARM Linux 交叉编译；--zig 显式给可用 Zig 路径。
    返回：0 成功，编译或软件自检失败抛出异常；不下载运行环境、不访问 SPI/GPIO。
    限制：ARM ELF 仅验证可构建，不代表匹配具体 BSP 或已在 i.MX6ULL 运行。
    用法：python tools/build_spi_probe.py --arm --zig D:/tools/zig/zig.exe。
    """
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--arm',action='store_true')
    parser.add_argument('--zig',type=Path)
    args=parser.parse_args()
    out=ROOT/'build/current';out.mkdir(parents=True,exist_ok=True)
    sources=[ROOT/'host/spi_probe/spi_probe.c',PROJECT/'App/Src/bms_protocol.c',PROJECT/'App/Src/bms_service.c']
    flags=['-std=c11','-Wall','-Wextra','-Werror','-Wpedantic','-O2','-I',str(PROJECT/'App/Inc')]
    native=out/'spi_probe_selftest.exe'
    subprocess.run(['D:/mingw/mingw64/bin/gcc.exe',*flags,*map(str,sources),'-o',str(native)],check=True)
    for option in ('--help','--selftest'):
        subprocess.run([str(native),option],check=True)
    for argv in ([],['--count','0'],['--speed','9999'],['--session','0'],['--bad','x']):
        if subprocess.run([str(native),*argv],capture_output=True).returncode!=2:
            raise ValueError('主机工具未拒绝无效参数：'+str(argv))
    report={'NativeSelftest':'passed (RAM only)','InvalidArguments':'5 cases passed','LinuxHardware':'not_run'}
    if args.arm:
        location=ROOT/'.build-tools/zig-location.json'
        zig=args.zig or Path(json.loads(location.read_text())['Executable'])
        target=out/'spi_probe.arm-linux-musleabihf'
        env=os.environ.copy()
        env['ZIG_LOCAL_CACHE_DIR']=str(ROOT/'.build-tools/zig-local-cache')
        env['ZIG_GLOBAL_CACHE_DIR']=str(ROOT/'.build-tools/zig-global-cache')
        subprocess.run([str(zig),'cc','-target','arm-linux-musleabihf','-mcpu=cortex_a7','-static',
                        *flags,*map(str,sources),'-o',str(target)],env=env,check=True)
        elf=target.read_bytes()
        if elf[:6]!=b'\x7fELF\x01\x01' or struct.unpack_from('<H',elf,18)[0]!=40:
            raise ValueError('交叉编译产物不是 ELF32 little-endian ARM')
        report.update({'ARMLinuxBuild':'passed','Target':'arm-linux-musleabihf / cortex_a7 / static',
                       'ELFBytes':len(elf),'ZigVersion':subprocess.check_output([str(zig),'version'],text=True).strip()})
    (out/'spi-probe-verification.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(report,indent=2))
    return 0


if __name__=='__main__':
    raise SystemExit(main())
