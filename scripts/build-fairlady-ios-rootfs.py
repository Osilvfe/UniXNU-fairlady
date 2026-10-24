#!/usr/bin/env python3
"""Build the full iOS 16.7.16 (20H392, iPhone X) RootFS image for OnePlus 15T (fairlady, SM8850).

Extracts and decodes:
  - Window 0: 'OS' (Root filesystem APFS, decoded from UDIF/LZFSE DMG 087-86698-044.dmg)
  - Window 1: 'SystemOS' (Cryptex1 system APFS container 087-86593-047.dmg)
from the official Apple iPhone X restore IPSW via HTTP range requests.
Wraps both in a validated SHNGROOT manifest ready to flash onto /dev/sda16 (unixnu, 64 GiB).
"""
import ctypes
import hashlib
import io
import json
import os
from pathlib import Path
import plistlib
import struct
import subprocess
import sys
import time
import requests
import zipfile

IPSW_URL = "https://updates.cdn-apple.com/2025FallFCS/fullrestores/122-77006/1158E502-D76D-4226-AA06-ED5E30CD1111/iPhone10,3,iPhone10,6_16.7.16_20H392_Restore.ipsw"
DEVICE_CLASS = "d22ap"
BUILD_ID = "20H392"
VERSION = "16.7.16"

ROOT = Path(__file__).resolve().parents[2]
FAIRLADY = Path(__file__).resolve().parents[1]
LIBLZFSE_SO = Path("/tmp/lzfse/liblzfse.so")
MIB = 1 << 20
CHUNK_NET = 32 * MIB


def ensure_lzfse():
    if LIBLZFSE_SO.is_file():
        return
    print("Building liblzfse.so in /tmp/lzfse...")
    subprocess.run(["git", "clone", "--depth=1", "https://github.com/lzfse/lzfse.git", "/tmp/lzfse"], check=True)
    subprocess.run(["cc", "-shared", "-fPIC", "-O3", "-I/tmp/lzfse/src",
                    "/tmp/lzfse/src/lzfse_decode.c", "/tmp/lzfse/src/lzfse_decode_base.c",
                    "/tmp/lzfse/src/lzvn_decode_base.c", "/tmp/lzfse/src/lzfse_fse.c",
                    "-o", str(LIBLZFSE_SO)], check=True)
    print("liblzfse.so built successfully.")


class RangeFile(io.RawIOBase):
    def __init__(self, url, block=CHUNK_NET):
        self.url = url
        self.block = block
        self.position = 0
        self.cache = {}
        self.session = requests.Session()
        r = self.session.head(url, timeout=30)
        self.size = int(r.headers["Content-Length"])
        print(f"Connected to Apple CDN (size: {self.size / (1024**3):.2f} GiB)")

    def readable(self):
        return True

    def seekable(self):
        return True

    def tell(self):
        return self.position

    def seek(self, offset, whence=0):
        if whence == 0:
            self.position = offset
        elif whence == 1:
            self.position += offset
        elif whence == 2:
            self.position = self.size + offset
        return self.position

    def _block(self, idx):
        if idx not in self.cache:
            if len(self.cache) >= 4:
                self.cache.pop(next(iter(self.cache)))
            start = idx * self.block
            end = min(start + self.block, self.size) - 1
            for attempt in range(5):
                try:
                    resp = self.session.get(self.url, headers={"Range": f"bytes={start}-{end}"}, timeout=60)
                    data = resp.content
                    if len(data) == end - start + 1:
                        self.cache[idx] = data
                        break
                except Exception as e:
                    if attempt == 4:
                        raise
                    time.sleep(1 + attempt)
        return self.cache[idx]

    def readinto(self, b):
        want = min(len(b), self.size - self.position)
        done = 0
        while done < want:
            idx, inside = divmod(self.position, self.block)
            data = self._block(idx)[inside:inside + want - done]
            b[done:done + len(data)] = data
            done += len(data)
            self.position += len(data)
        return done


def stream_decode_dmg(zf, dmg_name, target_file, lib):
    print(f"\n[1/3] Extracting & Decoding RootFS '{dmg_name}'...")
    info = zf.getinfo(dmg_name)
    with zf.open(dmg_name) as f:
        # Read trailer
        f.seek(info.file_size - 512)
        trailer = f.read(512)
        assert trailer[:4] == b"koly", "Invalid DMG trailer"
        xml_offset, xml_length = struct.unpack(">QQ", trailer[0xd8:0xe8])

        f.seek(xml_offset)
        xml_data = f.read(xml_length)
        pl = plistlib.loads(xml_data)

        # Collect all chunk descriptors in order
        all_chunks = []
        for part in pl["resource-fork"]["blkx"]:
            data = part["Data"]
            magic, version, first_sec, sec_cnt, data_off, buf_needed, blk_desc = struct.unpack(">4sIQQQII", data[:40])
            chunk_count = struct.unpack(">I", data[200:204])[0]
            for i in range(chunk_count):
                ctype, comment, out_sec, count, in_off, in_len = struct.unpack(">IIQQQQ", data[204+40*i : 204+40*(i+1)])
                if ctype != 0xffffffff:
                    all_chunks.append((first_sec + out_sec, count, ctype, in_off, in_len))

        all_chunks.sort(key=lambda c: c[0])
        total_sectors = max(sec_start + sec_cnt for sec_start, sec_cnt, _, _, _ in all_chunks)
        expected_bytes = total_sectors * 512
        print(f"  DMG uncompressed: {total_sectors} sectors ({expected_bytes / (1024**3):.2f} GiB), {len(all_chunks)} chunks")

        # Stream and decode
        hasher = hashlib.sha256()
        written_bytes = 0
        t0 = time.time()
        last_log = t0

        # Memory buffer for lzfse
        max_sec = max(c[1] for c in all_chunks)
        out_buf = ctypes.create_string_buffer(max_sec * 512)
        zero_buf = bytes(64 * 1024)

        for idx, (sec_start, sec_cnt, ctype, in_off, in_len) in enumerate(all_chunks):
            chunk_bytes = sec_cnt * 512
            if ctype == 0x80000007:  # LZFSE
                f.seek(in_off)
                comp = f.read(in_len)
                res = lib.lzfse_decode_buffer(out_buf, chunk_bytes, comp, len(comp), None)
                assert res == chunk_bytes, f"LZFSE decode mismatch: got {res}, expected {chunk_bytes}"
                data_slice = out_buf.raw[:chunk_bytes]
                target_file.write(data_slice)
                hasher.update(data_slice)
            elif ctype == 0x1:  # RAW
                f.seek(in_off)
                raw = f.read(in_len)
                assert len(raw) == chunk_bytes
                target_file.write(raw)
                hasher.update(raw)
            elif ctype == 0x2:  # ZERO
                remaining = chunk_bytes
                while remaining > 0:
                    w = min(remaining, len(zero_buf))
                    target_file.write(zero_buf[:w])
                    hasher.update(zero_buf[:w])
                    remaining -= w
            else:
                raise ValueError(f"Unsupported chunk type {ctype:#x}")

            written_bytes += chunk_bytes
            now = time.time()
            if now - last_log >= 5.0 or idx == len(all_chunks) - 1:
                speed = (written_bytes / (1024 * 1024)) / (now - t0)
                pct = (written_bytes / expected_bytes) * 100
                rem_sec = (expected_bytes - written_bytes) / (speed * 1024 * 1024) if speed > 0 else 0
                print(f"  [{pct:5.1f}%] Decoded {written_bytes / (1024**3):.2f}/{expected_bytes / (1024**3):.2f} GiB ({speed:.1f} MB/s, ETA: {rem_sec:.0f}s)")
                last_log = now

        assert written_bytes == expected_bytes, f"Size mismatch: wrote {written_bytes}, expected {expected_bytes}"
        os_digest = hasher.digest()
        print(f"  OS Window complete: {written_bytes} bytes, SHA256: {os_digest.hex()}")
        return written_bytes, os_digest


def stream_copy_systemos(zf, dmg_name, target_file):
    print(f"\n[2/3] Extracting & Streaming Cryptex '{dmg_name}'...")
    info = zf.getinfo(dmg_name)
    total_bytes = info.file_size
    hasher = hashlib.sha256()
    written_bytes = 0
    t0 = time.time()
    last_log = t0

    with zf.open(dmg_name) as f:
        # Check NXSB header
        hdr = f.read(64)
        assert hdr[32:36] == b"NXSB", f"Cryptex is not an APFS container (magic: {hdr[32:36]})"
        target_file.write(hdr)
        hasher.update(hdr)
        written_bytes += len(hdr)

        while chunk := f.read(16 * MIB):
            target_file.write(chunk)
            hasher.update(chunk)
            written_bytes += len(chunk)
            now = time.time()
            if now - last_log >= 5.0:
                speed = (written_bytes / (1024 * 1024)) / (now - t0)
                pct = (written_bytes / total_bytes) * 100
                rem_sec = (total_bytes - written_bytes) / (speed * 1024 * 1024) if speed > 0 else 0
                print(f"  [{pct:5.1f}%] Streamed {written_bytes / (1024**3):.2f}/{total_bytes / (1024**3):.2f} GiB ({speed:.1f} MB/s, ETA: {rem_sec:.0f}s)")
                last_log = now

    assert written_bytes == total_bytes, f"Size mismatch: wrote {written_bytes}, expected {total_bytes}"
    systemos_digest = hasher.digest()
    print(f"  SystemOS Window complete: {written_bytes} bytes, SHA256: {systemos_digest.hex()}")
    return written_bytes, systemos_digest


def extract_trust_caches(zf, manifest, out_dir):
    print(f"\n[3/3] Updating Trust Caches in {out_dir}...")
    identity = next(b for b in manifest["BuildIdentities"]
                    if b["Info"]["DeviceClass"] == DEVICE_CLASS and b["Info"]["RestoreBehavior"] == "Erase")
    m = identity["Manifest"]
    stc_path = m["StaticTrustCache"]["Info"]["Path"]
    sys_tc_path = m["Cryptex1,SystemTrustCache"]["Info"]["Path"]

    stc_data = zf.read(stc_path)
    sys_tc_data = zf.read(sys_tc_path)

    (out_dir / "StaticTrustCache.img4").write_bytes(stc_data)
    (out_dir / "SystemTrustCache.img4").write_bytes(sys_tc_data)
    print(f"  Saved StaticTrustCache ({len(stc_data)} bytes) and SystemTrustCache ({len(sys_tc_data)} bytes)")


def main():
    ensure_lzfse()
    lib = ctypes.CDLL(str(LIBLZFSE_SO))
    lib.lzfse_decode_buffer.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_void_p]
    lib.lzfse_decode_buffer.restype = ctypes.c_size_t

    rf = RangeFile(IPSW_URL)
    zf = zipfile.ZipFile(rf)
    manifest = plistlib.loads(zf.read("BuildManifest.plist"))
    print(f"IPSW Product: {manifest['ProductVersion']} (Build {manifest['ProductBuildVersion']})")

    identity = next(b for b in manifest["BuildIdentities"]
                    if b["Info"]["DeviceClass"] == DEVICE_CLASS and b["Info"]["RestoreBehavior"] == "Erase")
    m = identity["Manifest"]
    os_dmg_name = m["OS"]["Info"]["Path"]
    systemos_dmg_name = m["Cryptex1,SystemOS"]["Info"]["Path"]
    print(f"Target Components: OS={os_dmg_name}, SystemOS={systemos_dmg_name}")

    out_dir = ROOT / "out/dual_sys"
    out_dir.mkdir(parents=True, exist_ok=True)
    out_image = out_dir / "unixnu-root-full.img"
    report_file = out_dir / "unixnu-root-full.json"

    print(f"Building {out_image}...")
    with open(out_image, "wb+") as f:
        # Reserve 1 MiB for SHNGROOT header
        f.seek(MIB)

        # Window 0: OS
        os_offset = MIB
        os_size, os_sha = stream_decode_dmg(zf, os_dmg_name, f, lib)

        # Pad OS to 1 MiB alignment
        os_end = os_offset + os_size
        os_pad = (os_end + MIB - 1) // MIB * MIB - os_end
        if os_pad > 0:
            f.write(bytes(os_pad))

        # Window 1: SystemOS
        systemos_offset = os_end + os_pad
        systemos_size, systemos_sha = stream_copy_systemos(zf, systemos_dmg_name, f)

        # Pad SystemOS to 1 MiB alignment
        sys_end = systemos_offset + systemos_size
        sys_pad = (sys_end + MIB - 1) // MIB * MIB - sys_end
        if sys_pad > 0:
            f.write(bytes(sys_pad))

        total_size = sys_end + sys_pad
        print(f"\nFinal image size: {total_size} bytes ({total_size / (1024**3):.2f} GiB)")

        # Construct SHNGROOT header
        header = bytearray(4096)
        header[0:8] = b"SHNGROOT"
        struct.pack_into("<IIQ", header, 8, 1, 2, total_size)

        # Entry 0: OS
        struct.pack_into("<32sQQII32s40s", header, 24 + 128 * 0,
                         b"OS", os_offset, os_size, 512, 1, os_sha, bytes(40))

        # Entry 1: SystemOS
        struct.pack_into("<32sQQII32s40s", header, 24 + 128 * 1,
                         b"SystemOS", systemos_offset, systemos_size, 512, 1, systemos_sha, bytes(40))

        # Manifest checksum at 4064
        header[4064:4096] = hashlib.sha256(bytes(header[:4064])).digest()

        # Write header at offset 0
        f.seek(0)
        f.write(header)

    # Trust caches
    seeds_dir = ROOT / "files/fairlady/seeds"
    extract_trust_caches(zf, manifest, seeds_dir)

    # Generate JSON report
    report = {
        "device": "OnePlus 15T (fairlady)",
        "ipsw": "iPhone10,3,iPhone10,6_16.7.16_20H392_Restore.ipsw",
        "product_version": VERSION,
        "build_version": BUILD_ID,
        "target_partition": "/dev/block/sda16 (unixnu, 64 GiB)",
        "image_bytes": total_size,
        "image_gib": round(total_size / (1024**3), 2),
        "windows": [
            {"name": "OS", "offset": os_offset, "size": os_size, "sha256": os_sha.hex()},
            {"name": "SystemOS", "offset": systemos_offset, "size": systemos_size, "sha256": systemos_sha.hex()},
        ],
        "flash_command": f"fastboot flash unixnu {out_image}",
        "dd_command": f"dd if={out_image} of=/dev/block/by-name/unixnu bs=8M status=progress"
    }
    report_file.write_text(json.dumps(report, indent=2) + "\n")
    print("\n" + "=" * 60)
    print("SUCCESS: Full iPhone iOS 16.7.16 root image generated!")
    print(f"Output: {out_image}")
    print(f"Report: {report_file}")
    print(f"Flash command: {report['flash_command']}")
    print("=" * 60)


if __name__ == "__main__":
    main()
