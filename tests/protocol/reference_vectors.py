#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""独立于项目 C 代码，用 Python 标准库产生/检查冻结的 v3 黄金帧。"""
from __future__ import annotations
import argparse
import binascii
import json
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent


def frame(kind: int, sequence: int, session: int, payload: bytes = b'', status: int = 0) -> bytes:
    """按文档固定偏移建立独立参考帧，不调用项目 C 编解码器。
    参数：kind 为消息字节；sequence/session 为无符号 32 位；payload <=106；status 为 u16。
    返回：恰好 128 字节，包含小端 CRC 与零填充；无效范围由 struct 报错。
    限制：参考模型仅供测试，不作为 MCU 或 SPI 传输实现。
    用法：frame(1, 0x01020304, 0x11223344) 生成 HELLO 请求。
    """
    if len(payload) > 106:
        raise ValueError('参考 payload 过长')
    # struct.pack 的 < 固定小端/标准尺寸，禁止使用本机隐式对齐。
    body = struct.pack('<2sBBHHIII', b'BM', 3, kind, status, len(payload), sequence, session, 0) + payload
    # crc_hqx 使用 0x1021 多项式；传入 0xffff 初值，与本项目的非反射 CRC 参数一致。
    crc = binascii.crc_hqx(body, 0xffff)
    return (body + struct.pack('<H', crc)).ljust(128, b'\0')


def expected() -> dict[str, bytes]:
    """列出全部冻结用例。无参数，返回名称到 128 字节帧的映射。
    限制：常量直接取自字节表，不从 C 宏或应用输出反推；由 main 调用。
    """
    session = 0x11223344
    assert binascii.crc_hqx(b'123456789', 0xffff) == 0x29b1
    return {
        'hello_request': frame(1, 0x01020304, session),
        'hello_response': frame(0x81, 0x01020304, session, struct.pack('<IIHBBI', 0x300, 1, 128, 1, 0, 100)),
        'snapshot_request': frame(2, 0xffffffff, session),
        'snapshot_response': frame(0x82, 0xffffffff, session,
            struct.pack('<BBhIIIIHHII', 1, 1, 0, 1, 0xffffffff, 25, 1650, 2048, 0, 3300, 0xffffffd7)),
        'snapshot_failure_response': frame(0x82, 0, session,
            struct.pack('<BBhIIIIHHII', 1, 1, -4, 0, 0, 0, 0, 0, 0, 3300, 0)),
        'status_request': frame(3, 0, session),
        'status_response': frame(0x83, 0, session, struct.pack('<8I', 3, 0, 0, 3, 7, 2, 21, 0xffffffff)),
        'unknown_request': frame(0x7e, 0x01020304, session),
        'unknown_response': frame(0xff, 0x01020304, session, bytes([0x7e, 0, 4, 0]), 4),
        'maximum_payload': frame(0x7f, 0x89abcdef, 0x10203040, bytes(range(106))),
    }


def main() -> int:
    """检查或显式更新黄金数据。
    参数：--write 在协议版本/字节表已经评审后使用；默认仅逐字节检查现有文件。
    返回：0 匹配；不匹配抛出异常。不会调用 C、修改固件或触碰硬件。
    用法：python tests/protocol/reference_vectors.py；修改协议须先更新文档再 --write。
    """
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--write', action='store_true')
    args = parser.parse_args()
    vectors = expected()
    header = '/* SPDX-License-Identifier: MIT */\n/* 冻结黄金帧：独立 Python struct/crc_hqx，禁止由待测 C 编码器生成。 */\n#ifndef TEST_GOLDEN_V3_H\n#define TEST_GOLDEN_V3_H\n#include <stdint.h>\n'
    for name, data in vectors.items():
        header += f'static const uint8_t golden_{name}[128] = {{\n'
        header += '\n'.join('    ' + ', '.join(f'0x{b:02x}' for b in data[i:i+16]) + ',' for i in range(0, 128, 16))
        header += '\n};\n'
    header += '#endif\n'
    contents = {'golden_v3.h': header,
                'golden_v3.json': json.dumps({name: data.hex(' ') for name, data in vectors.items()}, indent=2) + '\n'}
    for name, text in contents.items():
        path = HERE / name
        if args.write:
            path.write_text(text, encoding='utf-8')
        elif path.read_text(encoding='utf-8') != text:
            raise ValueError('黄金帧不匹配：' + str(path))
    print(f'Independent Python vectors: {len(vectors)} frozen frames verified.')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
