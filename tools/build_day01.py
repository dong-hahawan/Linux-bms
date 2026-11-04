#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""历史命令兼容入口：构建当前 checkout，输出 build/current；Day 01 请切换对应 Git 标签。"""
from build import main

if __name__ == "__main__":
    raise SystemExit(main())
