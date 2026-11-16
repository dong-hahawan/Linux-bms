#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""同步唯一 CubeMX 主工程的 Keil 文件与相对路径；不注入或改写用户源码。"""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT / "firmware/stm32_bms"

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
        if group.findtext("GroupName") == "App":
            continue  # App 分组由下方目录清单整体重建，允许已提交的模块删除。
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
    参数：无；只同步当前工程的文件列表和配置。
    返回：0 成功，配置/文件错误由异常导致非零退出。
    限制：没有 CubeMX 生成文件时会失败；不会伪造或替代 CubeMX 生成。
    用法：python tools/integrate_stm32.py。
    """
    parser = argparse.ArgumentParser(description=__doc__)
    parser.parse_args()
    integrate_keil()
    portable_ioc()
    print("主工程集成完成：App 文件列表 / Keil 相对路径；用户源码不改写。")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
