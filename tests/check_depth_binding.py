"""Feed every original PS and the built depthColor to the standalone Win32 test.

In a Win32 developer prompt at the repository root, run
    cl /std:c++20 /EHsc /DNOMINMAX tests/depth_binding_test.cpp
    python tests/check_depth_binding.py path/to/shaders.pak depth_binding_test.exe
"""
import csv
import re
import struct
import subprocess
import sys
from pathlib import Path

archive = Path(sys.argv[1]).read_bytes()
runner = Path(sys.argv[2]).resolve()
source = Path("build-x86/src/core/fragment_bytecode.inc").read_text()
entry = source.split('entry=="depthColor"')[1].split("};")[0]
kernel = b"".join(struct.pack("<I", int(x)) for x in re.findall(r"(\d+)u", entry))


def u32(offset):
    return struct.unpack_from("<I", archive, offset)[0]


offset = 32 + u32(16)
names = 36 + 24 * u32(32)
effects = {}
for index in range(u32(32)):
    row = 36 + 24 * index
    label = names + u32(row + 20)
    name = archive[label:archive.index(b"\0", label)].decode("ascii")
    effects[name] = offset
    offset += u32(row + 8)

with open("build-x64/shader-audit.csv", newline="") as manifest:
    programs = [s for s in csv.DictReader(manifest) if s["stage"] == "PS"]
payload = bytearray(struct.pack("<II", len(programs), len(kernel)) + kernel)
for program in programs:
    name = program["effect"]
    start = effects[name] + int(program["offset"])
    size = int(program["bytes"])
    payload += struct.pack("<II", int(name == "zprepass.fxo"), size)
    payload += archive[start:start + size]
subprocess.run([runner], input=payload, check=True)
