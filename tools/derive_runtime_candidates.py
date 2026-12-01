#!/usr/bin/env python3
"""Derive review-only runtime signature candidates from a SoH PE.

This tool never changes the target executable and never writes candidates into
runtime code. Its JSON output is an investigation aid: every candidate starts
with reviewed=false and must be manually verified in a disassembler before it
can be copied into the external bridge.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

from capstone import Cs, CS_ARCH_X86, CS_MODE_64
from capstone.x86 import X86_OP_IMM, X86_OP_MEM, X86_REG_RIP
import pefile

ANCHORS = (
    b"OnGameStateMainStart",
    b"gGameState == nullptr",
    b"input->cur.stick_x",
    b"input->cur.stick_y",
    b"input_button_a",
    b"input_button_b",
    b"input_button_r",
)


def section_by_prefix(pe: pefile.PE, prefix: bytes):
    for section in pe.sections:
        if section.Name.rstrip(b"\0").startswith(prefix):
            return section
    raise ValueError(f"PE section not found: {prefix!r}")


def ascii_anchors(pe: pefile.PE, section) -> list[dict]:
    data = section.get_data()
    base = pe.OPTIONAL_HEADER.ImageBase + section.VirtualAddress
    result = []
    for needle in ANCHORS:
        start = 0
        while True:
            offset = data.find(needle, start)
            if offset < 0:
                break
            result.append(
                {
                    "text": needle.decode("ascii"),
                    "va": base + offset,
                    "rva": section.VirtualAddress + offset,
                }
            )
            start = offset + 1
    return result


def xrefs(pe: pefile.PE, text_section, anchors: list[dict]) -> list[dict]:
    text = text_section.get_data()
    text_va = pe.OPTIONAL_HEADER.ImageBase + text_section.VirtualAddress
    wanted = {item["va"]: item for item in anchors}
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True
    result = []
    for ins in md.disasm(text, text_va):
        for operand in ins.operands:
            target = None
            kind = None
            if operand.type == X86_OP_MEM and operand.mem.base == X86_REG_RIP:
                target = ins.address + ins.size + operand.mem.disp
                kind = "rip_relative_memory"
            elif operand.type == X86_OP_IMM and operand.imm in wanted:
                target = operand.imm
                kind = "immediate"
            if target in wanted:
                anchor = wanted[target]
                result.append(
                    {
                        "anchor": anchor["text"],
                        "anchor_va": target,
                        "instruction_va": ins.address,
                        "instruction_rva": ins.address - pe.OPTIONAL_HEADER.ImageBase,
                        "instruction": f"{ins.mnemonic} {ins.op_str}".strip(),
                        "reference_kind": kind,
                        "reviewed": False,
                        "runtime_enabled": False,
                        "reason": "candidate_requires_function_boundary_and_semantic_review",
                    }
                )
    return result


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("pe", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    pe = pefile.PE(str(args.pe), fast_load=False)
    if pe.FILE_HEADER.Machine != 0x8664:
        raise SystemExit("only Windows x64 PE files are supported")
    text = section_by_prefix(pe, b".text")
    rdata = section_by_prefix(pe, b".rdata")
    anchors = ascii_anchors(pe, rdata)
    candidates = xrefs(pe, text, anchors)
    payload = {
        "tool": "derive_runtime_candidates",
        "schema": 1,
        "input_file": args.pe.name,
        "pe_timestamp": f"0x{pe.FILE_HEADER.TimeDateStamp:08x}",
        "image_size": pe.OPTIONAL_HEADER.SizeOfImage,
        "architecture": "windows-x64",
        "policy": "offline_candidates_only; no_hooks; no_input_mutation",
        "anchors": anchors,
        "candidates": candidates,
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(payload, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(f"anchors={len(anchors)} candidates={len(candidates)} output={args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
