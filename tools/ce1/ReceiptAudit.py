"""Independent streaming readback of ReceiptLoad's ordered million-record fixture."""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import zlib


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def audit(folder):
    manifest = (folder / "dedup.manifest").read_bytes()
    body, signature = manifest.rsplit(b"crc ", 1)
    require(zlib.crc32(body) == int(signature, 16), "manifest CRC")
    lines = body.decode("ascii").splitlines()
    require(lines[0] == "DEDUP_MANIFEST v1", "manifest version")
    total = segments = 0
    hashed = hashlib.sha256()
    for line in lines[2:]:
        if line.startswith("superseded "):
            continue
        tag, name, count, end, begin = line.split()
        require(tag == "segment" and re.fullmatch(r"seg-\d{8,20}\.dedup", name), "name")
        p = folder / name
        n = int(count)
        require(0 < n <= 1_000_000 - total and p.resolve().parent == folder.resolve(), "scope")
        require(int(end) == int(begin) == 16 + 52*n, "layout")
        boundary = int(end) + 8*n
        require(p.stat().st_size == boundary + 28, "size")
        with p.open("rb") as f, p.open("rb") as offsets:
            require(struct.unpack("<8sII", f.read(16)) == (b"WSDEDUP\0", 1, n), "header")
            offsets.seek(int(end))
            for i in range(n):
                total += 1
                key = str(10_000_000+total).encode("ascii")
                require(struct.unpack("<Q", offsets.read(8))[0] == f.tell(), ("offset", total))
                expected = struct.pack("<I8sI14sQI10s", 8, key, 14, b"digest"+key, total, 10, b"id"+key)
                actual = f.read(52)
                require(actual == expected, ("record", total))
                hashed.update(actual)
            require(f.tell() == int(end), "data extent")
            f.seek(0)
            crc = 0
            while f.tell() < boundary:
                data = f.read(min(65536, boundary-f.tell()))
                require(data, "unexpected EOF")
                crc = zlib.crc32(data, crc)
            require(struct.unpack("<QQI8s", f.read(28)) == (int(end), int(end), crc, b"WSDEDEND"), "trailer")
        segments += 1
    require(total == 1_000_000, "incomplete readback")
    print(f"PASS records={total} active_segments={segments} body_sha256={hashed.hexdigest()}")
    print(f"manifest_sha256={hashlib.sha256(manifest).hexdigest()}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("store", type=Path)
    audit(parser.parse_args().store)
