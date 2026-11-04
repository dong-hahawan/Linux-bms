#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""将 CubeMX 复制的库逐字节与固定 SDK 核对后更新来源清单。"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
from integrate_stm32 import PROJECT, ROOT


def main() -> int:
    """更新精选库清单。
    参数：--fw-root 是完整且已按 toolchain-lock 固定的 CubeF4 目录。
    返回：0 成功；版本/源文件/摘要不符则异常退出，不接受自动修改过的库。
    限制：仅核对本地固定源码，不从网络获取或替代真实 CubeMX 生成。
    用法：生成后运行 python tools/update_driver_manifest.py。
    """
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--fw-root', type=Path, default=ROOT / '.build-tools/STM32Cube_FW_F4_V1.28.3')
    args = parser.parse_args()
    if 'FW.F4.1.28.3' not in (args.fw_root / 'package.xml').read_text(encoding='latin-1'):
        raise ValueError('软件包版本不是固定的 V1.28.3')
    path = ROOT / 'docs/stm32-driver-manifest.json'
    manifest = json.loads(path.read_text(encoding='utf-8'))
    entries = []
    for copied in sorted((PROJECT / 'Drivers').rglob('*')):
        if not copied.is_file():
            continue
        relative = copied.relative_to(PROJECT).as_posix()
        data = copied.read_bytes()
        if (args.fw_root / relative).read_bytes() != data:
            raise ValueError('库文件与固定 SDK 不符：' + relative)
        entries.append({'Path': relative, 'Bytes': len(data), 'SHA256': hashlib.sha256(data).hexdigest()})
    manifest['Files'] = entries
    path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(f'已核对并记录 {len(entries)} 个项目内库/许可文件。')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
