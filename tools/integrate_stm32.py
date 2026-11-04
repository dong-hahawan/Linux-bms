#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""将自编应用接入唯一的 CubeMX 主工程；仅修改 USER CODE 和 Keil 扩展配置。"""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT / "firmware/stm32_bms"

BLOCKS = {
    "Includes": '\n#include "bms_app.h"\n',
    "PV": """
/* 主循环独占应用对象；调试器可观察最近一次应用结果。 */
static bms_app_t g_bms_app;
static volatile bms_app_result_t g_bms_app_result;
""",
    "PFP": """
/**
 * bms_uart_write() - 在有限时间内发送一条应用文本。
 * @context: 已初始化的 UART_HandleTypeDef 指针，不转移所有权。
 * @data: 调用期间有效的只读发送缓冲；本函数不会保留指针。
 * @length: 待发送字节数，范围为 1..BMS_APP_LINE_CAPACITY-1。
 * 返回：0 为整条发送成功，-1 为参数错误或 HAL 超时/发送失败。
 * 上下文：主循环，HAL tick 中断必须能够运行；禁止 ISR/关中断区调用。
 * 限制：HAL 失败可能已在线上发送部分字节；每条最多等待约 100 ms。
 * 基本用法：config.write = bms_uart_write; config.context = &huart2。
 */
static int bms_uart_write(void *context, const uint8_t *data, size_t length);
""",
    "0": """
static int bms_uart_write(void *context, const uint8_t *data, size_t length)
{
  UART_HandleTypeDef *uart = (UART_HandleTypeDef *)context;

  if (uart == NULL || data == NULL || length == 0U ||
      length >= BMS_APP_LINE_CAPACITY)
  {
    return -1;
  }

  return HAL_UART_Transmit(uart, data, (uint16_t)length, 100U) == HAL_OK ? 0 : -1;
}
""",
    "2": """
  bms_app_config_t app_config = {bms_uart_write, &huart2, 1000U};

  g_bms_app_result = bms_app_init(&g_bms_app, &app_config, HAL_GetTick());
  if (g_bms_app_result == BMS_APP_E_ARGUMENT)
  {
    Error_Handler();
  }
  /* 启动文本发送失败时对象仍已初始化，后续按周期继续尝试。 */
""",
    "3": """
    g_bms_app_result = bms_app_tick(&g_bms_app, HAL_GetTick());
    HAL_Delay(1U);
  }
  """
}


def user_blocks(text: str) -> dict[str, str]:
    """读取 CubeMX 用户区。
    参数：text 为一个生成的 C/H 文件文本。
    返回：标签到完整用户区正文的映射；重复标签会报错。
    限制：按 CubeMX 标准标记读取，不读取或修改标记外的内容。
    用法：before = user_blocks(main_path.read_text(encoding="utf-8"))。
    """
    result: dict[str, str] = {}
    for match in re.finditer(r"/\* USER CODE BEGIN (.*?) \*/(.*?)/\* USER CODE END \1 \*/",
                             text, flags=re.S):
        label, body = match.groups()
        if label in result:
            raise ValueError(f"重复的 USER CODE 标签：{label}")
        result[label] = body
    return result


def generated_skeleton(text: str) -> str:
    """去除用户区正文，留下生成区域和边界标记。
    参数：text 为 C/H 原文。返回：用于比较的生成骨架。
    限制：用于保护生成区域；不更改源文件。
    用法：assert generated_skeleton(before) == generated_skeleton(after)。
    """
    return re.sub(r"(/\* USER CODE BEGIN (.*?) \*/).*?(/\* USER CODE END \2 \*/)",
                  r"\1\3", text, flags=re.S)


def install_application() -> None:
    """首次将应用接入已有 CubeMX main.c。
    参数：无，使用固定主工程路径。
    返回：无；用户区有未识别内容或缺失标记时抛出异常。
    限制：不是生成器，不创建 main/时钟/GPIO；仅操作现有 USER CODE。
    用法：python tools/integrate_stm32.py --install-user-code。
    """
    path = PROJECT / "Core/Src/main.c"
    before = path.read_text(encoding="utf-8-sig")
    after = before
    existing = user_blocks(before)
    for label, replacement in BLOCKS.items():
        if label not in existing:
            raise ValueError(f"CubeMX main.c 缺少用户区：{label}")
        body = existing[label]
        original_while_end = label == "3" and body.strip() == "}"
        if body.strip() and body.strip() != replacement.strip() and not original_while_end:
            raise ValueError(f"用户区 {label} 已有自编代码；先人工合并，不自动覆盖")
        pattern = r"(/\* USER CODE BEGIN " + re.escape(label) + r" \*/).*?(/\* USER CODE END " + re.escape(label) + r" \*/)"
        after, count = re.subn(pattern, lambda match: match[1] + replacement + match[2],
                              after, flags=re.S)
        if count != 1:
            raise ValueError(f"用户区匹配数量异常：{label}")
    if generated_skeleton(before) != generated_skeleton(after):
        raise ValueError("生成区域发生变化，拒绝写入")
    path.write_text(after, encoding="utf-8", newline="\n")


def set_text(parent: ET.Element, name: str, value: str) -> None:
    """更新或追加一个工程 XML 字段。
    参数：parent 为所属节点；name 为字段名；value 为文本。
    返回：无；仅更新内存中的 XML。
    限制：调用者负责选定正确 Target，不能用此函数改生成的 C/H。
    用法：set_text(target, "uAC6", "1")。
    """
    node = parent.find(name)
    if node is None:
        node = ET.SubElement(parent, name)
    node.text = value


def integrate_keil() -> None:
    """同步 App 源文件、Include Paths 和固定 ARM Compiler 6 配置。
    参数：无。返回：无；工程不是唯一 Target 或缺失必要节点时失败。
    限制：工程配置允许修改；源文件采用相对路径，设备/时钟仍由 .ioc 管理。
    用法：python tools/integrate_stm32.py。
    """
    path = PROJECT / "MDK-ARM/stm32_bms.uvprojx"
    tree = ET.parse(path)
    set_text(tree.getroot(), "SchemaVersion", "2.1")
    xsi = "http://www.w3.org/2001/XMLSchema-instance"
    ET.register_namespace("xsi", xsi)
    tree.getroot().attrib.pop("noNamespaceSchemaLocation", None)
    tree.getroot().set("{" + xsi + "}noNamespaceSchemaLocation", "project_projx.xsd")
    rte = tree.getroot().find("RTE")
    if rte is not None:
        # CMSIS 已由 CubeMX 复制进 Drivers，不依赖另一台电脑的旧 RTE Pack。
        tree.getroot().remove(rte)
    targets = tree.findall("./Targets/Target")
    if len(targets) != 1:
        raise ValueError("主工程必须恰好一个 Keil Target")
    target = targets[0]
    set_text(target, "uAC6", "1")
    set_text(target, "pCCUsed", "6160000::V6.16::ARMCLANG")
    # Keil 读取编译器字段有顺序要求，保持在 TargetOption 前。
    compiler_nodes = [target.find("pCCUsed"), target.find("uAC6")]
    for node in compiler_nodes:
        target.remove(node)
    position = list(target).index(target.find("TargetOption"))
    for offset, node in enumerate(compiler_nodes):
        target.insert(position + offset, node)
    common = target.find("./TargetOption/TargetCommonOption")
    if common is not None:
        cpu = common.findtext("Cpu") or ""
        set_text(common, "Cpu", re.sub(r"CLOCK\(\d+\)", "CLOCK(16000000)", cpu))
    cads = target.find("./TargetOption/TargetArmAds/Cads")
    if cads is None:
        raise ValueError("缺少 Keil C 编译配置")
    set_text(cads, "v6Lang", "3")
    set_text(cads, "v6LangP", "3")
    controls = cads.find("VariousControls")
    if controls is None:
        controls = ET.SubElement(cads, "VariousControls")
    set_text(controls, "MiscControls",
             "-std=c11 -Wno-everything -Wall -Wextra -Wno-unused-parameter")
    include_node = controls.find("IncludePath")
    includes = [item for item in (include_node.text or "").split(";") if item] if include_node is not None else []
    app_include = "..\\App\\Inc"
    if app_include.lower() not in [item.lower() for item in includes]:
        includes.append(app_include)
    # Keil/CubeMX 可能混用斜线；规范后去重，保留用户增加的其他路径。
    includes = list(dict.fromkeys(item.replace("/", "\\") for item in includes))
    set_text(controls, "IncludePath", ";".join(includes))
    groups = target.find("Groups")
    if groups is None:
        raise ValueError("缺少 Keil 源文件组")
    seen_sources: set[str] = set()
    for group in groups.findall("Group"):
        group_files = group.find("Files")
        if group_files is None:
            continue
        for item in list(group_files):
            raw = (item.findtext("FilePath") or "").replace("\\", "/")
            absolute = re.search(r"[A-Za-z]:/.*", raw)
            source_path = Path(absolute.group(0)) if absolute else path.parent / raw
            source_path = source_path.resolve()
            if not source_path.is_file() or not source_path.is_relative_to(PROJECT.resolve()):
                raise ValueError(f"工程引用不是主工程内的真实源文件：{raw}")
            key = str(source_path).lower()
            if key in seen_sources:
                group_files.remove(item)
                continue
            seen_sources.add(key)
            relative = os.path.relpath(source_path, path.parent.resolve()).replace("/", "\\")
            set_text(item, "FilePath", relative)
    app_group = None
    for group in groups.findall("Group"):
        if group.findtext("GroupName") == "App":
            app_group = group
            break
    if app_group is None:
        app_group = ET.SubElement(groups, "Group")
        set_text(app_group, "GroupName", "App")
    files = app_group.find("Files")
    if files is None:
        files = ET.SubElement(app_group, "Files")
    # 本模块目录是自编源文件唯一来源，后续新增 .c 会自动加入。
    desired = list(sorted((PROJECT / "App/Src").glob("*.c")))
    for old in list(files):
        files.remove(old)
    for source in desired:
        item = ET.SubElement(files, "File")
        set_text(item, "FileName", source.name)
        set_text(item, "FileType", "1")
        set_text(item, "FilePath", "..\\App\\Src\\" + source.name)
    ET.indent(tree, space="  ")
    tree.write(path, encoding="utf-8", xml_declaration=True)


def portable_ioc() -> None:
    """移除本机固件仓库路径，并固定所用 CubeF4 版本。
    参数：无。返回：无。
    限制：编译使用项目内 Drivers；重新生成时由工具参数提供实际软件包路径。
    用法：在每次 CubeMX 生成后调用 portable_ioc()。
    """
    path = PROJECT / "stm32_bms.ioc"
    lines = path.read_text(encoding="utf-8-sig").splitlines()
    updates = {"ProjectManager.CustomerFirmwarePackage": "",
               "ProjectManager.DefaultFWLocation": "true",
               "ProjectManager.LastFirmware": "false",
               "ProjectManager.KeepUserCode": "true"}
    result = []
    for line in lines:
        key = line.split("=", 1)[0]
        result.append(key + "=" + updates.pop(key) if key in updates else line)
    result += [key + "=" + value for key, value in updates.items()]
    path.write_text("\n".join(result) + "\n", encoding="utf-8")


def main() -> int:
    """运行一次工程集成。
    参数：--install-user-code 只在首次生成后使用。
    返回：0 成功，配置/文件错误由异常导致非零退出。
    限制：没有 CubeMX 生成文件时会失败；不会伪造或替代 CubeMX 生成。
    用法：python tools/integrate_stm32.py --install-user-code。
    """
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install-user-code", action="store_true")
    args = parser.parse_args()
    if args.install_user_code:
        install_application()
    integrate_keil()
    portable_ioc()
    print("主工程集成完成：USER CODE / App / Keil 相对路径。")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
