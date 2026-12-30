"""EM2 PC .pak / .bsq extractor (exact 24-byte entry layout).

Header (0x20 bytes, LE):
  0x00: "PAK "
  0x04: u32 version (2)
  0x08: u32 flags (0)
  0x0C: u32 header_size (0x20)
  0x10: u32 data_off (relative to 0x00)

At 0x20:
  u32 count
  count * 24-byte entries:
    u32 uncomp_size
    u32 comp_size
    u32 aligned_size
    u32 dir_off
    char[4] tag (reversed FourCC in LE: '\0QSB' = BSQ, '\0FIN' = NIF, '\0XKH' = HKX, '\0\0\0\0' = Lua)
    u32 name_off
"""
import json
import os
import re
import struct
import zlib
from pathlib import Path

PAK_DIR = Path(os.getenv("EM2DX_GAME", ".")) / "packfiles"
OUT_JSON = Path(__file__).resolve().parents[1] / "docs/gremlin_bsq_dump.json"

COLORS = ("blue", "green", "red", "yellow", "purple", "orange", "grey", "gray", "white", "black", "pink", "teal")


def read_cstr(d: bytes, off: int) -> str:
    if off < 0 or off >= len(d):
        return ""
    end = d.find(b"\x00", off, min(len(d), off + 512))
    if end == -1:
        return ""
    return d[off:end].decode("ascii", errors="replace")


def iter_pak_entries(data: bytes):
    if len(data) < 0x24 or data[:4] != b"PAK ":
        return
    ver, flags, hdr_size, data_off = struct.unpack_from("<4I", data, 4)
    count = struct.unpack_from("<I", data, 0x20)[0]
    str_base = 0x24 + count * 24
    # In EM2 PC PAKs, entries store string offsets relative to str_base (verified on globalscripts.pak).
    cur_off = data_off
    for i in range(count):
        pos = 0x24 + i * 24
        if pos + 24 > len(data):
            break
        uncomp, comp, aligned, dir_off, tag_raw, name_off = struct.unpack_from("<4I4sI", data, pos)
        dir_name = read_cstr(data, str_base + dir_off)
        file_name = read_cstr(data, str_base + name_off)
        tag = tag_raw.rstrip(b"\x00")[::-1].decode("ascii", errors="replace")
        raw = data[cur_off : cur_off + comp] if cur_off + comp <= len(data) else b""
        if comp != uncomp and raw:
            try:
                payload = zlib.decompress(raw)
            except zlib.error:
                payload = raw
        else:
            payload = raw
        cur_off += aligned
        yield i, tag, dir_name, file_name, uncomp, payload


def main() -> int:
    total_paks = 0
    total_bsqs = 0
    gremlin_speakers = {}
    gremlin_bsqs = []

    for pak in sorted(PAK_DIR.glob("*.pak")):
        total_paks += 1
        data = pak.read_bytes()
        for i, tag, dir_name, file_name, uncomp, payload in iter_pak_entries(data):
            if tag.upper() != "BSQ" and not file_name.lower().endswith(".bsq"):
                continue
            total_bsqs += 1
            strings = [m.group().decode("ascii", errors="ignore") for m in re.finditer(rb"[\x20-\x7e]{3,}", payload)]
            if not strings:
                continue
            # Check header strings for gremlin color/name clues
            joined_l = (file_name + " " + " ".join(strings[:30])).lower()
            if "gremlin" in joined_l or any(c + "gremlin" in joined_l.replace(" ", "") for c in COLORS):
                # Also collect unique plausible speaker names from first 25 strings
                gremlin_bsqs.append({
                    "pak": pak.name,
                    "dir": dir_name,
                    "file": file_name,
                    "size": uncomp,
                    "head": strings[:25],
                })
                for s in strings[:20]:
                    sl = s.lower()
                    if "gremlin" in sl:
                        gremlin_speakers[s] = gremlin_speakers.get(s, 0) + 1

    out = {
        "total_paks": total_paks,
        "total_bsqs": total_bsqs,
        "gremlin_bsq_count": len(gremlin_bsqs),
        "gremlin_header_tokens": dict(sorted(gremlin_speakers.items(), key=lambda kv: -kv[1])[:80]),
        "gremlin_bsqs": gremlin_bsqs,
    }
    OUT_JSON.parent.mkdir(parents=True, exist_ok=True)
    OUT_JSON.write_text(json.dumps(out, indent=2), encoding="utf-8")
    print(f"Scanned {total_paks} paks, {total_bsqs} BSQs, gremlin_bsqs={len(gremlin_bsqs)}")
    for k, v in list(out["gremlin_header_tokens"].items())[:25]:
        print(f"  {v:3d}x  {k}")
    print(f"Saved -> {OUT_JSON}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
