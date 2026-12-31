#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Offline FAT16/FAT32 + Dhara NFTL NAND image builder & PyNuWriter flasher.

Packs a host directory (default: ./root) into a standard FAT16/FAT32 volume
(with VFAT UTF-16LE Long Filenames and subdirectories), encodes all allocated
sectors into a synced Dhara NFTL journal image matching RT-Thread's
dhara_rt_blk / dhara_rt_mtd layout, self-verifies round-trip recovery, and
optionally programs Raw NAND or SPI-NAND via PyNuWriter.
"""

from __future__ import annotations

import argparse
import datetime
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

DHARA_HEADER_SIZE = 16
DHARA_COOKIE_SIZE = 4
DHARA_META_SIZE = 132
DHARA_MAX_RETRIES = 8
DHARA_PAGE_NONE = 0xFFFFFFFF
DHARA_SECTOR_NONE = 0xFFFFFFFF
DHARA_RADIX_DEPTH = 32


@dataclass(frozen=True)
class NandPreset:
    name: str
    pynuwriter_media: str
    mount_point: str
    mtd_name: str
    blk_name: str
    start_block: int
    num_blocks: int
    page_size: int
    pages_per_block: int
    sector_size: int
    gc_ratio: int
    bad_allowance_pct: int

    @property
    def block_size(self) -> int:
        return self.page_size * self.pages_per_block

    @property
    def start_offset_bytes(self) -> int:
        return self.start_block * self.block_size

    @property
    def partition_bytes(self) -> int:
        return self.num_blocks * self.block_size

    @property
    def log2_page_size(self) -> int:
        return int(math.log2(self.page_size))

    @property
    def log2_ppb(self) -> int:
        return int(math.log2(self.pages_per_block))


PRESETS: Dict[str, NandPreset] = {
    # NuMaker-HMI-MA35D1 Raw NAND (W29N08GV 1 GB: 8192 blocks total, rawnd1 = 64..8191)
    "rawnand": NandPreset(
        name="rawnand",
        pynuwriter_media="nand",
        mount_point="/rawnand",
        mtd_name="rawnd1",
        blk_name="blk_rawnd1",
        start_block=64,
        num_blocks=8128,
        page_size=2048,
        pages_per_block=64,
        sector_size=512,
        gc_ratio=4,
        bad_allowance_pct=5,
    ),
    # NuMaker-HMI-MA35D1 Quad SPI-NAND (512 MB default: 4096 blocks total, nand1 = 64..4095)
    "spinand": NandPreset(
        name="spinand",
        pynuwriter_media="spinand",
        mount_point="/spinand",
        mtd_name="nand1",
        blk_name="blk_nand1",
        start_block=64,
        num_blocks=4032,
        page_size=2048,
        pages_per_block=64,
        sector_size=512,
        gc_ratio=4,
        bad_allowance_pct=5,
    ),
}


@dataclass(frozen=True)
class BlockPreset:
    name: str
    pynuwriter_media: str
    info_sectors_key: str
    mount_point: str
    blk_name: str
    default_label: str
    reserved_start_bytes: int = 0x2000000  # 32 MB reserved for IBR header (0x400) + DDR + rtthread.bin
    sector_size: int = 512

    @property
    def part_start_lba(self) -> int:
        return self.reserved_start_bytes // self.sector_size


BLOCK_PRESETS: Dict[str, BlockPreset] = {
    # NuMaker-HMI-MA35D1 MicroSD slot (SDH0 -> sd0p0 -> /sd0)
    "sd": BlockPreset(
        name="sd",
        pynuwriter_media="sd",
        info_sectors_key="sd_blocks",
        mount_point="/sd0",
        blk_name="sd0p0",
        default_label="NVT_SD",
    ),
    # NuMaker-HMI-MA35D1 Onboard 16 GB eMMC (SDH1 -> sd1p0 -> /sd1)
    "emmc": BlockPreset(
        name="emmc",
        pynuwriter_media="emmc",
        info_sectors_key="emmc_blocks",
        mount_point="/sd1",
        blk_name="sd1p0",
        default_label="NVT_EMMC",
    ),
}


# ---------------------------------------------------------------------------
# Dhara NFTL Encoder & Round-Trip Verifier (Bit-Exact Match with dhara/*.c)
# ---------------------------------------------------------------------------

def choose_ppc(log2_page_size: int, max_log2_ppb: int) -> int:
    max_meta = (1 << log2_page_size) - DHARA_HEADER_SIZE - DHARA_COOKIE_SIZE
    total_meta = DHARA_META_SIZE
    ppc = 1
    while ppc < max_log2_ppb:
        total_meta = (total_meta << 1) + DHARA_META_SIZE
        if total_meta > max_meta:
            break
        ppc += 1
    return ppc


def dhara_fixed_capacity(
    num_blocks: int,
    log2_page_size: int,
    log2_ppb: int,
    gc_ratio: int,
    bad_allowance_pct: int,
) -> int:
    log2_ppc = choose_ppc(log2_page_size, log2_ppb)
    if bad_allowance_pct == 0:
        bad = num_blocks >> 6
    else:
        bad = (num_blocks * bad_allowance_pct + 99) // 100
    if bad + 1 >= num_blocks:
        return 0
    good_blocks = num_blocks - bad - 1
    journal_cap = good_blocks << (log2_ppb - log2_ppc)
    journal_cap = (journal_cap << log2_ppc) - journal_cap
    reserve = journal_cap // (gc_ratio + 1)
    safety_margin = DHARA_MAX_RETRIES << log2_ppb
    if reserve + safety_margin >= journal_cap:
        return 0
    return journal_cap - reserve - safety_margin


class DharaImageBuilder:
    """Sequential Dhara map + journal image generator matching dhara/*.c."""

    def __init__(
        self,
        log2_page_size: int,
        log2_ppb: int,
        num_blocks: int,
        gc_ratio: int,
        bad_blocks: Optional[Set[int]] = None,
    ) -> None:
        self.log2_page_size = log2_page_size
        self.page_size = 1 << log2_page_size
        self.log2_ppb = log2_ppb
        self.ppb = 1 << log2_ppb
        self.num_blocks = num_blocks
        self.gc_ratio = gc_ratio if gc_ratio > 0 else 1
        self.log2_ppc = choose_ppc(log2_page_size, log2_ppb)
        self.ppc = 1 << self.log2_ppc
        self.bad_blocks: Set[int] = set(bad_blocks) if bad_blocks else set()

        self.epoch = 0
        self.bb_last = num_blocks >> 6
        self.bb_current = 0
        self.head = 0
        self.tail = 0
        self.tail_sync = 0
        self.root = DHARA_PAGE_NONE
        self.count = 0
        self.dirty = False

        self.page_buf = bytearray(b"\xff" * self.page_size)
        self.pages: Dict[int, bytes] = {}

    @staticmethod
    def _d_bit(depth: int) -> int:
        return 1 << (DHARA_RADIX_DEPTH - depth - 1)

    @staticmethod
    def _align_eq(a: int, b: int, n: int) -> bool:
        return (a >> n) == (b >> n)

    def _next_upage(self, p: int) -> int:
        p += 1
        if ((p + 1) & (self.ppc - 1)) == 0:
            p += 1
        if p >= (self.num_blocks << self.log2_ppb):
            p = 0
        return p

    def read_meta(self, p: int) -> bytes:
        ppc_mask = self.ppc - 1
        offset = DHARA_HEADER_SIZE + DHARA_COOKIE_SIZE + (p & ppc_mask) * DHARA_META_SIZE
        if self._align_eq(p, self.head, self.log2_ppc):
            return bytes(self.page_buf[offset:offset + DHARA_META_SIZE])
        cp_page = p | ppc_mask
        raw = self.pages.get(cp_page)
        if raw is None:
            return b"\xff" * DHARA_META_SIZE
        return raw[offset:offset + DHARA_META_SIZE]

    def trace_path(self, target: int, build_meta: bool = True) -> Tuple[Optional[int], bytearray]:
        new_meta = bytearray(DHARA_META_SIZE)
        if build_meta:
            struct.pack_into("<I", new_meta, 0, target)

        p = self.root
        depth = 0
        if p == DHARA_PAGE_NONE:
            if build_meta:
                for d in range(depth, DHARA_RADIX_DEPTH):
                    struct.pack_into("<I", new_meta, 4 + (d << 2), DHARA_PAGE_NONE)
            return None, new_meta

        meta = self.read_meta(p)
        while depth < DHARA_RADIX_DEPTH:
            node_id = struct.unpack_from("<I", meta, 0)[0]
            if node_id == DHARA_SECTOR_NONE:
                if build_meta:
                    for d in range(depth, DHARA_RADIX_DEPTH):
                        struct.pack_into("<I", new_meta, 4 + (d << 2), DHARA_PAGE_NONE)
                return None, new_meta

            alt_d = struct.unpack_from("<I", meta, 4 + (depth << 2))[0]
            if (target ^ node_id) & self._d_bit(depth):
                if build_meta:
                    struct.pack_into("<I", new_meta, 4 + (depth << 2), p)
                p = alt_d
                if p == DHARA_PAGE_NONE:
                    depth += 1
                    if build_meta:
                        for d in range(depth, DHARA_RADIX_DEPTH):
                            struct.pack_into("<I", new_meta, 4 + (d << 2), DHARA_PAGE_NONE)
                    return None, new_meta
                meta = self.read_meta(p)
            else:
                if build_meta:
                    struct.pack_into("<I", new_meta, 4 + (depth << 2), alt_d)
            depth += 1

        return p, new_meta

    def _prepare_head(self) -> None:
        while (self.head & (self.ppb - 1)) == 0 and (self.head >> self.log2_ppb) in self.bad_blocks:
            was_empty = (self.head == self.tail)
            self.bb_current += 1
            next_blk = (self.head >> self.log2_ppb) + 1
            if next_blk >= self.num_blocks:
                raise RuntimeError("Dhara image exceeds available good NAND blocks")
            self.head = next_blk << self.log2_ppb
            if was_empty:
                self.tail = self.head
                self.tail_sync = self.head

    def _enqueue(self, data: Optional[bytes], meta: Optional[bytes]) -> None:
        self.dirty = True
        self._prepare_head()
        if data is not None:
            if len(data) != self.page_size:
                raise ValueError(f"Expected {self.page_size}-byte page, got {len(data)}")
            self.pages[self.head] = bytes(data)

        old_head = self.head
        offset = DHARA_HEADER_SIZE + DHARA_COOKIE_SIZE + (self.head & (self.ppc - 1)) * DHARA_META_SIZE
        if meta is not None:
            self.page_buf[offset:offset + DHARA_META_SIZE] = meta
        else:
            self.page_buf[offset:offset + DHARA_META_SIZE] = b"\xff" * DHARA_META_SIZE

        if ((self.head + 2) & (self.ppc - 1)) != 0:
            self.root = self.head
            self.head += 1
            return

        # Emit checkpoint metapage at (self.head + 1)
        self.page_buf[0:3] = b"Dha"
        self.page_buf[3] = self.epoch & 0xFF
        struct.pack_into("<III", self.page_buf, 4, self.tail, self.bb_current, self.bb_last)
        self.pages[self.head + 1] = bytes(self.page_buf)

        self.dirty = False
        self.root = old_head
        self.head = self._next_upage(self.head)
        if self.head == 0:
            self.bb_last = self.bb_current
            self.bb_current = 0
            self.epoch = (self.epoch + 1) & 0xFF
        self.tail_sync = self.tail
        self.page_buf[DHARA_HEADER_SIZE + DHARA_COOKIE_SIZE:] = b"\xff" * (
            self.page_size - DHARA_HEADER_SIZE - DHARA_COOKIE_SIZE
        )

    def write_sector(self, target: int, data: bytes) -> None:
        loc, meta = self.trace_path(target, build_meta=True)
        if loc is None:
            self.count += 1
        struct.pack_into("<I", self.page_buf, DHARA_HEADER_SIZE, self.count)
        self._enqueue(data, meta)

    def _raw_gc(self, src_page: int) -> None:
        meta_raw = self.read_meta(src_page)
        target = struct.unpack_from("<I", meta_raw, 0)[0]
        if target == DHARA_SECTOR_NONE:
            return
        current, new_meta = self.trace_path(target, build_meta=True)
        if current != src_page:
            return
        struct.pack_into("<I", self.page_buf, DHARA_HEADER_SIZE, self.count)
        src_data = self.pages.get(src_page, b"\xff" * self.page_size)
        self._enqueue(src_data, new_meta)

    def _pad_queue(self) -> None:
        struct.pack_into("<I", self.page_buf, DHARA_HEADER_SIZE, self.count)
        if self.root == DHARA_PAGE_NONE:
            self._enqueue(None, None)
        else:
            root_meta = self.read_meta(self.root)
            root_data = self.pages.get(self.root, b"\xff" * self.page_size)
            self._enqueue(root_data, root_meta)

    def sync(self) -> None:
        while self.dirty:
            if self.head == self.tail:
                self._pad_queue()
            else:
                p = self.tail
                self._raw_gc(p)
                if self.head != self.tail:
                    self.tail = self._next_upage(self.tail)
                    if not self.dirty:
                        self.tail_sync = self.tail

    def to_binary(self) -> bytes:
        if self.dirty:
            self.sync()
        if not self.pages:
            return b""
        max_page = max(self.pages.keys())
        used_blocks = (max_page // self.ppb) + 1
        total_pages = used_blocks * self.ppb
        out = bytearray(b"\xff" * (total_pages * self.page_size))
        for p, payload in self.pages.items():
            start = p * self.page_size
            out[start:start + self.page_size] = payload
        return bytes(out)

    @staticmethod
    def verify_binary(
        image: bytes,
        expected_pages: Dict[int, bytes],
        log2_page_size: int,
        log2_ppb: int,
        bad_blocks: Optional[Set[int]] = None,
    ) -> None:
        """Independently resume from raw binary bytes and verify all pages."""
        page_size = 1 << log2_page_size
        ppc = 1 << choose_ppc(log2_page_size, log2_ppb)
        ppc_mask = ppc - 1
        total_pages = len(image) // page_size
        bad_set = set(bad_blocks) if bad_blocks else set()

        def read_page(p: int) -> bytes:
            if p < 0 or p >= total_pages or (p >> log2_ppb) in bad_set:
                return b"\xff" * page_size
            off = p * page_size
            return image[off:off + page_size]

        # Scan for the last valid checkpoint group in the emitted prefix
        last_cp: Optional[int] = None
        epoch: Optional[int] = None
        for cp in range(ppc_mask, total_pages, ppc):
            if (cp >> log2_ppb) in bad_set:
                continue
            pg = read_page(cp)
            if pg[0:3] == b"Dha":
                if epoch is None:
                    epoch = pg[3]
                if pg[3] == epoch:
                    last_cp = cp
        if last_cp is None:
            raise RuntimeError("Dhara verification failed: no valid checkpoint found")

        cp_buf = read_page(last_cp)
        cookie_count = struct.unpack_from("<I", cp_buf, DHARA_HEADER_SIZE)[0]
        if cookie_count != len(expected_pages):
            raise RuntimeError(
                f"Dhara verification failed: cookie count={cookie_count}, expected={len(expected_pages)}"
            )
        root = last_cp - 1

        def lookup(target: int) -> Optional[bytes]:
            p = root
            for depth in range(DHARA_RADIX_DEPTH):
                cp_p = read_page(p | ppc_mask)
                off = DHARA_HEADER_SIZE + DHARA_COOKIE_SIZE + (p & ppc_mask) * DHARA_META_SIZE
                meta = cp_p[off:off + DHARA_META_SIZE]
                node_id = struct.unpack_from("<I", meta, 0)[0]
                if node_id == DHARA_SECTOR_NONE:
                    return None
                if (target ^ node_id) & (1 << (DHARA_RADIX_DEPTH - depth - 1)):
                    p = struct.unpack_from("<I", meta, 4 + (depth << 2))[0]
                    if p == DHARA_PAGE_NONE:
                        return None
            return read_page(p)

        for target, expected in expected_pages.items():
            actual = lookup(target)
            if actual != expected:
                raise RuntimeError(f"Dhara round-trip mismatch at 2KB page {target}")


# ---------------------------------------------------------------------------
# Standard FAT16 / FAT32 + VFAT LFN Volume Builder
# ---------------------------------------------------------------------------

def fat_datetime(ts: float) -> Tuple[int, int, int]:
    dt = datetime.datetime.fromtimestamp(ts)
    year = max(1980, min(2107, dt.year))
    fat_date = ((year - 1980) << 9) | (dt.month << 5) | dt.day
    fat_time = (dt.hour << 11) | (dt.minute << 5) | (dt.second // 2)
    tenth = (dt.second % 2) * 100
    return fat_date, fat_time, tenth


def lfn_checksum(short11: bytes) -> int:
    s = 0
    for b in short11:
        s = (((s & 1) << 7) + (s >> 1) + b) & 0xFF
    return s


def make_short_name(name: str, used: set) -> Tuple[bytes, bool]:
    """Return (11-byte 8.3 ASCII name, needs_lfn)."""
    Allowed = set("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789$%'-_@~`!(){}^#&")
    if "." in name and not name.startswith("."):
        stem, ext = name.rsplit(".", 1)
    else:
        stem, ext = name.lstrip("."), ""

    up_stem = stem.upper()
    up_ext = ext.upper()
    exact_83 = (
        name == name.upper()
        and 1 <= len(up_stem) <= 8
        and len(up_ext) <= 3
        and "." not in up_stem
        and all(c in Allowed for c in up_stem)
        and all(c in Allowed for c in up_ext)
    )

    clean_stem = "".join(c if c in Allowed else "_" for c in up_stem.replace(" ", "")) or "FILE"
    clean_ext = "".join(c if c in Allowed else "_" for c in up_ext.replace(" ", ""))[:3]

    if exact_83:
        cand = f"{clean_stem:<8}{clean_ext:<3}".encode("ascii")
        if cand not in used:
            used.add(cand)
            return cand, False

    for idx in range(1, 100000):
        suffix = f"~{idx}"
        prefix = clean_stem[: max(1, 8 - len(suffix))]
        cand = f"{prefix + suffix:<8}{clean_ext:<3}".encode("ascii")
        if cand not in used:
            used.add(cand)
            return cand, True
    raise RuntimeError(f"Unable to allocate 8.3 short alias for {name}")


def encode_lfn_entries(name: str, short11: bytes) -> List[bytes]:
    utf16 = name.encode("utf-16le")
    # Append NUL terminator + 0xFFFF padding up to 13-UTF16-char (26-byte) boundary
    chars = len(utf16) // 2
    rem = (chars + 1) % 13
    if chars % 13 != 0:
        utf16 += b"\x00\x00"
        if rem != 0:
            utf16 += b"\xff\xff" * (13 - rem)
    total_slots = max(1, len(utf16) // 26)
    chk = lfn_checksum(short11)
    entries: List[bytes] = []
    for seq in range(total_slots, 0, -1):
        chunk = utf16[(seq - 1) * 26 : seq * 26]
        if len(chunk) < 26:
            chunk = chunk + b"\x00\x00" + b"\xff\xff" * ((24 - len(chunk)) // 2)
        ord_byte = seq | (0x40 if seq == total_slots else 0x00)
        ent = bytearray(32)
        ent[0] = ord_byte
        ent[1:11] = chunk[0:10]
        ent[11] = 0x0F  # ATTR_LONG_NAME
        ent[12] = 0x00
        ent[13] = chk
        ent[14:26] = chunk[10:22]
        ent[26:28] = b"\x00\x00"
        ent[28:32] = chunk[22:26]
        entries.append(bytes(ent))
    return entries


class FatSparseVolume:
    """Builds a sparse sector->bytes map for FAT16 or FAT32 from a host directory."""

    def __init__(self, total_sectors: int, sector_size: int = 512, page_size: int = 2048) -> None:
        if sector_size != 512:
            raise ValueError("Only 512-byte logical sectors are currently supported")
        self.total_sectors = total_sectors
        self.sector_size = sector_size
        self.page_size = page_size
        self.sectors_per_page = page_size // sector_size

        # Pick FAT32 (>= 65525 clusters) for >= ~36 MB volumes, else FAT16
        if total_sectors >= 72000:
            self.is_fat32 = True
            for spc in (128, 64, 32, 16, 8, 4, 2, 1):
                est_c = total_sectors // spc
                if spc >= 32 and est_c >= 260000:
                    self.sec_per_clus = spc
                    break
                if spc <= 16 and est_c >= 66000:
                    self.sec_per_clus = spc
                    break
            else:
                self.sec_per_clus = 1
            self.rsvd_sec_cnt = 32
            self.num_fats = 2
            self.root_ent_cnt = 0
            # Compute aligned FAT32 table size
            est_clusters = (total_sectors - self.rsvd_sec_cnt) // self.sec_per_clus + 2
            fatsz = (est_clusters * 4 + sector_size - 1) // sector_size
            # Align data area to NAND page boundary
            fatsz = ((fatsz + self.sectors_per_page - 1) // self.sectors_per_page) * self.sectors_per_page
            self.fat_sz = fatsz
            self.root_dir_sectors = 0
        else:
            self.is_fat32 = False
            for spc in (8, 4, 2, 1):
                est = total_sectors // spc
                if 4100 <= est < 65520:
                    self.sec_per_clus = spc
                    break
            else:
                self.sec_per_clus = 4
            self.rsvd_sec_cnt = self.sectors_per_page
            self.num_fats = 2
            self.root_ent_cnt = 512
            self.root_dir_sectors = (self.root_ent_cnt * 32 + sector_size - 1) // sector_size
            est_clusters = (total_sectors - self.rsvd_sec_cnt - self.root_dir_sectors) // self.sec_per_clus + 2
            fatsz = (est_clusters * 2 + sector_size - 1) // sector_size
            fatsz = ((fatsz + self.sectors_per_page - 1) // self.sectors_per_page) * self.sectors_per_page
            self.fat_sz = fatsz

        self.data_start_sec = self.rsvd_sec_cnt + self.num_fats * self.fat_sz + self.root_dir_sectors
        self.num_clusters = (self.total_sectors - self.data_start_sec) // self.sec_per_clus
        if self.is_fat32 and self.num_clusters < 65525:
            raise RuntimeError(f"Invalid FAT32 cluster count: {self.num_clusters} (< 65525)")
        if not self.is_fat32 and not (4085 <= self.num_clusters < 65525):
            raise RuntimeError(f"Invalid FAT16 cluster count: {self.num_clusters}")

        self.fat_entries: List[int] = [0] * (self.num_clusters + 2)
        if self.is_fat32:
            self.fat_entries[0] = 0x0FFFFFF8
            self.fat_entries[1] = 0x0FFFFFFF
            self.eof_mark = 0x0FFFFFFF
        else:
            self.fat_entries[0] = 0xFFF8
            self.fat_entries[1] = 0xFFFF
            self.eof_mark = 0xFFFF

        self.next_free_cluster = 2
        self.sectors: Dict[int, bytes] = {}
        self.file_count = 0
        self.dir_count = 0

    def alloc_clusters(self, count: int) -> int:
        if count <= 0:
            return 0
        if self.next_free_cluster + count - 1 >= len(self.fat_entries):
            raise RuntimeError("Root directory contents exceed NAND FAT volume capacity")
        first = self.next_free_cluster
        for i in range(count - 1):
            self.fat_entries[first + i] = first + i + 1
        self.fat_entries[first + count - 1] = self.eof_mark
        self.next_free_cluster += count
        return first

    def cluster_to_sector(self, clus: int) -> int:
        return self.data_start_sec + (clus - 2) * self.sec_per_clus

    def write_cluster_bytes(self, first_clus: int, num_clus: int, payload: bytes, pad_byte: int = 0x00) -> None:
        clus_bytes = self.sec_per_clus * self.sector_size
        total_bytes = num_clus * clus_bytes
        buf = bytearray(bytes([pad_byte]) * total_bytes)
        buf[: len(payload)] = payload
        for c_idx in range(num_clus):
            base_sec = self.cluster_to_sector(first_clus + c_idx)
            for s_idx in range(self.sec_per_clus):
                off = (c_idx * self.sec_per_clus + s_idx) * self.sector_size
                self.sectors[base_sec + s_idx] = bytes(buf[off : off + self.sector_size])

    def _make_dirent(
        self,
        short11: bytes,
        attr: int,
        first_clus: int,
        size: int,
        mtime: float,
    ) -> bytes:
        fdate, ftime, tenth = fat_datetime(mtime)
        ent = bytearray(32)
        ent[0:11] = short11
        ent[11] = attr
        ent[12] = 0
        ent[13] = tenth
        struct.pack_into("<HH", ent, 14, ftime, fdate)
        struct.pack_into("<H", ent, 18, fdate)
        struct.pack_into("<H", ent, 20, (first_clus >> 16) & 0xFFFF if self.is_fat32 else 0)
        struct.pack_into("<HH", ent, 22, ftime, fdate)
        struct.pack_into("<H", ent, 26, first_clus & 0xFFFF)
        struct.pack_into("<I", ent, 28, 0 if (attr & 0x10) else size)
        return bytes(ent)

    def _populate_dir(self, host_dir: Path, dir_clus: int, parent_clus: int, is_root: bool) -> bytes:
        entries = bytearray()
        used_short: set = set()

        if not is_root:
            now = host_dir.stat().st_mtime
            dot_parent = 0 if parent_clus == 2 and self.is_fat32 else parent_clus
            entries += self._make_dirent(b".          ", 0x10, dir_clus, 0, now)
            entries += self._make_dirent(b"..         ", 0x10, dot_parent, 0, now)

        children = sorted(
            [p for p in host_dir.iterdir() if p.name not in {".gitkeep"}],
            key=lambda p: (not p.is_dir(), p.name.lower()),
        )

        clus_bytes = self.sec_per_clus * self.sector_size
        for child in children:
            short11, need_lfn = make_short_name(child.name, used_short)
            if need_lfn:
                for lfn_ent in encode_lfn_entries(child.name, short11):
                    entries += lfn_ent

            st = child.stat()
            if child.is_dir():
                self.dir_count += 1
                sub_clus = self.alloc_clusters(1)
                sub_bytes = self._populate_dir(child, sub_clus, dir_clus, is_root=False)
                if len(sub_bytes) > clus_bytes:
                    extra = ((len(sub_bytes) + clus_bytes - 1) // clus_bytes) - 1
                    extra_first = self.alloc_clusters(extra)
                    self.fat_entries[sub_clus] = extra_first
                    # Write first cluster + chained extra clusters
                    self.write_cluster_bytes(sub_clus, 1, sub_bytes[:clus_bytes], pad_byte=0x00)
                    self.write_cluster_bytes(extra_first, extra, sub_bytes[clus_bytes:], pad_byte=0x00)
                else:
                    self.write_cluster_bytes(sub_clus, 1, sub_bytes, pad_byte=0x00)
                entries += self._make_dirent(short11, 0x10, sub_clus, 0, st.st_mtime)
            elif child.is_file():
                self.file_count += 1
                data = child.read_bytes()
                size = len(data)
                if size > 0:
                    n_clus = (size + clus_bytes - 1) // clus_bytes
                    first_c = self.alloc_clusters(n_clus)
                    self.write_cluster_bytes(first_c, n_clus, data, pad_byte=0x00)
                else:
                    first_c = 0
                entries += self._make_dirent(short11, 0x20, first_c, size, st.st_mtime)

        return bytes(entries)

    def _populate_fat_structures(
        self,
        root_dir: Path,
        volume_label: str = "NVT_NAND",
        hidden_sectors: int = 0,
    ) -> None:
        if not root_dir.is_dir():
            raise FileNotFoundError(f"Root directory not found: {root_dir}")

        clus_bytes = self.sec_per_clus * self.sector_size
        if self.is_fat32:
            root_clus = self.alloc_clusters(1)  # Cluster 2
            assert root_clus == 2
            root_bytes = self._populate_dir(root_dir, root_clus, 2, is_root=True)
            if len(root_bytes) > clus_bytes:
                extra = ((len(root_bytes) + clus_bytes - 1) // clus_bytes) - 1
                extra_first = self.alloc_clusters(extra)
                self.fat_entries[root_clus] = extra_first
                self.write_cluster_bytes(root_clus, 1, root_bytes[:clus_bytes], pad_byte=0x00)
                self.write_cluster_bytes(extra_first, extra, root_bytes[clus_bytes:], pad_byte=0x00)
            else:
                self.write_cluster_bytes(root_clus, 1, root_bytes, pad_byte=0x00)
        else:
            root_bytes = self._populate_dir(root_dir, 0, 0, is_root=True)
            max_root = self.root_dir_sectors * self.sector_size
            if len(root_bytes) > max_root:
                raise RuntimeError("Root directory entries exceed FAT16 root table")
            padded_root = root_bytes + b"\x00" * (max_root - len(root_bytes))
            root_sec0 = self.rsvd_sec_cnt + self.num_fats * self.fat_sz
            for i in range(self.root_dir_sectors):
                self.sectors[root_sec0 + i] = padded_root[i * 512 : (i + 1) * 512]

        # Build Boot Sector (VBR) + Reserved Area (zero-filled so unwritten pages aren't 0xFF)
        vbr = bytearray(512)
        lbl = f"{volume_label.upper()[:11]:<11}".encode("ascii", errors="replace")
        vol_id = 0x20261226
        if self.is_fat32:
            vbr[0:3] = b"\xeb\x58\x90"
            vbr[3:11] = b"MSDOS5.0"
            struct.pack_into("<HBHBHHBHHHII", vbr, 11,
                             self.sector_size, self.sec_per_clus, self.rsvd_sec_cnt,
                             self.num_fats, 0, 0, 0xF8, 0, 63, 255, hidden_sectors, self.total_sectors)
            struct.pack_into("<IHHIHH", vbr, 36,
                             self.fat_sz, 0, 0, 2, 1, 6)
            vbr[64] = 0x80
            vbr[66] = 0x29
            struct.pack_into("<I", vbr, 67, vol_id)
            vbr[71:82] = lbl
            vbr[82:90] = b"FAT32   "
            vbr[510:512] = b"\x55\xaa"

            fsinfo = bytearray(512)
            struct.pack_into("<I", fsinfo, 0, 0x41615252)
            struct.pack_into("<I", fsinfo, 484, 0x61417272)
            free_clusters = (self.num_clusters + 2) - self.next_free_cluster
            struct.pack_into("<II", fsinfo, 488, free_clusters, self.next_free_cluster)
            struct.pack_into("<I", fsinfo, 508, 0xAA550000)

            for s in range(self.rsvd_sec_cnt):
                self.sectors[s] = b"\x00" * 512
            self.sectors[0] = bytes(vbr)
            self.sectors[1] = bytes(fsinfo)
            self.sectors[6] = bytes(vbr)
            self.sectors[7] = bytes(fsinfo)
        else:
            vbr[0:3] = b"\xeb\x3c\x90"
            vbr[3:11] = b"MSDOS5.0"
            tot16 = self.total_sectors if self.total_sectors < 65536 else 0
            tot32 = 0 if self.total_sectors < 65536 else self.total_sectors
            struct.pack_into("<HBHBHHBHHHII", vbr, 11,
                             self.sector_size, self.sec_per_clus, self.rsvd_sec_cnt,
                             self.num_fats, self.root_ent_cnt, tot16, 0xF8, self.fat_sz,
                             63, 255, hidden_sectors, tot32)
            vbr[36] = 0x80
            vbr[38] = 0x29
            struct.pack_into("<I", vbr, 39, vol_id)
            vbr[43:54] = lbl
            vbr[54:62] = b"FAT16   "
            vbr[510:512] = b"\x55\xaa"
            for s in range(self.rsvd_sec_cnt):
                self.sectors[s] = b"\x00" * 512
            self.sectors[0] = bytes(vbr)

        # Write ALL FAT1 & FAT2 sectors explicitly (0x00 = free cluster; unwritten Dhara pages are 0xFF!)
        fat_bytes = bytearray(self.fat_sz * self.sector_size)
        if self.is_fat32:
            for idx in range(self.next_free_cluster):
                struct.pack_into("<I", fat_bytes, idx * 4, self.fat_entries[idx])
        else:
            for idx in range(self.next_free_cluster):
                struct.pack_into("<H", fat_bytes, idx * 2, self.fat_entries[idx])

        for copy_idx in range(self.num_fats):
            base = self.rsvd_sec_cnt + copy_idx * self.fat_sz
            for s in range(self.fat_sz):
                self.sectors[base + s] = bytes(fat_bytes[s * 512 : (s + 1) * 512])

    def build_from_dir(self, root_dir: Path, volume_label: str = "NVT_NAND") -> Dict[int, bytes]:
        self._populate_fat_structures(root_dir, volume_label=volume_label, hidden_sectors=0)

        # Coalesce 512-byte logical sectors into 2KB NAND pages for Dhara
        nand_pages: Dict[int, bytes] = {}
        touched_pages = sorted({sec // self.sectors_per_page for sec in self.sectors.keys()})
        for pg in touched_pages:
            buf = bytearray(b"\xff" * self.page_size)
            for sub in range(self.sectors_per_page):
                sec = pg * self.sectors_per_page + sub
                if sec in self.sectors:
                    buf[sub * 512 : (sub + 1) * 512] = self.sectors[sec]
            nand_pages[pg] = bytes(buf)

        return nand_pages

    def build_linear_prefix(
        self,
        root_dir: Path,
        volume_label: str = "NVT_FAT",
        hidden_sectors: int = 0,
    ) -> bytes:
        self._populate_fat_structures(root_dir, volume_label=volume_label, hidden_sectors=hidden_sectors)
        max_sec = max(self.sectors.keys()) if self.sectors else 0
        total_prefix_secs = max_sec + 1
        out = bytearray(total_prefix_secs * self.sector_size)
        for sec_idx, sec_data in self.sectors.items():
            off = sec_idx * self.sector_size
            out[off : off + self.sector_size] = sec_data
        return bytes(out)


# ---------------------------------------------------------------------------
# Build + Optional PyNuWriter Flash Pipeline
# ---------------------------------------------------------------------------

def build_fat_pages(
    preset: NandPreset,
    root_dir: Path,
    num_blocks: int,
    label: str = "NVT_NAND",
) -> Tuple[FatSparseVolume, Dict[int, bytes], int]:
    dhara_pages_cap = dhara_fixed_capacity(
        num_blocks=num_blocks,
        log2_page_size=preset.log2_page_size,
        log2_ppb=preset.log2_ppb,
        gc_ratio=preset.gc_ratio,
        bad_allowance_pct=preset.bad_allowance_pct,
    )
    if dhara_pages_cap <= 0:
        raise RuntimeError(f"Insufficient NAND blocks ({num_blocks}) for Dhara capacity")

    sectors_per_page = preset.page_size // preset.sector_size
    total_sectors = dhara_pages_cap * sectors_per_page

    fat = FatSparseVolume(
        total_sectors=total_sectors,
        sector_size=preset.sector_size,
        page_size=preset.page_size,
    )
    nand_pages = fat.build_from_dir(root_dir, volume_label=label)
    return fat, nand_pages, total_sectors


def encode_dhara_from_pages(
    preset: NandPreset,
    fat: FatSparseVolume,
    nand_pages: Dict[int, bytes],
    total_sectors: int,
    output_path: Path,
    num_blocks: int,
    bad_blocks: Optional[Set[int]] = None,
) -> Tuple[bytes, dict]:
    dhara = DharaImageBuilder(
        log2_page_size=preset.log2_page_size,
        log2_ppb=preset.log2_ppb,
        num_blocks=num_blocks,
        gc_ratio=preset.gc_ratio,
        bad_blocks=bad_blocks,
    )
    for pg_idx in sorted(nand_pages.keys()):
        dhara.write_sector(pg_idx, nand_pages[pg_idx])
    dhara.sync()
    binary = dhara.to_binary()

    # Self-verify round-trip recovery before writing output file
    DharaImageBuilder.verify_binary(
        binary,
        nand_pages,
        preset.log2_page_size,
        preset.log2_ppb,
        bad_blocks=bad_blocks,
    )

    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_bytes(binary)

    stats = {
        "target": preset.name,
        "media": preset.pynuwriter_media,
        "mount_point": preset.mount_point,
        "mtd_name": preset.mtd_name,
        "blk_name": preset.blk_name,
        "start_offset": hex(preset.start_offset_bytes),
        "num_blocks": num_blocks,
        "fat_type": "FAT32" if fat.is_fat32 else "FAT16",
        "total_sectors": total_sectors,
        "volume_mb": round((total_sectors * preset.sector_size) / (1024 * 1024), 2),
        "files_packed": fat.file_count,
        "dirs_packed": fat.dir_count,
        "dhara_pages": len(nand_pages),
        "bad_blocks_skipped": dhara.bb_current,
        "image_bytes": len(binary),
        "image_blocks": len(binary) // preset.block_size,
    }
    return binary, stats


def build_dhara_fat_image(
    preset: NandPreset,
    root_dir: Path,
    output_path: Path,
    num_blocks_override: Optional[int] = None,
    label: str = "NVT_NAND",
    bad_blocks: Optional[Set[int]] = None,
) -> Tuple[Path, dict]:
    num_blocks = num_blocks_override if num_blocks_override is not None else preset.num_blocks
    fat, nand_pages, total_sectors = build_fat_pages(preset, root_dir, num_blocks, label=label)
    _, stats = encode_dhara_from_pages(
        preset, fat, nand_pages, total_sectors, output_path, num_blocks, bad_blocks=bad_blocks
    )
    return output_path, stats


def query_nand_spare_size(nuwriter_py: Path, preset: NandPreset) -> int:
    nuw_dir = nuwriter_py.resolve().parent
    if str(nuw_dir) not in sys.path:
        sys.path.insert(0, str(nuw_dir))
    import nuwriter  # type: ignore

    mode = "NAND" if preset.pynuwriter_media == "nand" else "SPINAND"
    cfg = nuwriter.RunConfig(None, nuw_dir, settings={"RUN": {"mode": mode}, mode: {"run": "read"}}, chip="ma35")
    devs = nuwriter.select_devices(nuwriter.discover_devices(), False, None)
    sess = nuwriter.UsbSession(devs[0], 10000, profile=cfg.profile)
    try:
        writer = nuwriter.create_writer(cfg, sess.transport, sess.reconnect, 60000)
        info = writer.get_info()
        key = "nand_spare_size" if mode == "NAND" else "spinand_spare_size"
        spare = int(info.get(key, 0))
        return spare if spare > 0 else 64
    finally:
        sess.close()


def scan_partition_bad_blocks(
    preset: NandPreset,
    nuwriter_py: Path,
    scan_blocks: int,
) -> Set[int]:
    spare_size = query_nand_spare_size(nuwriter_py, preset)
    page_stride = preset.page_size + spare_size
    ppb = 1 << preset.log2_ppb
    chunk_blks = max(1, (32 * 1024 * 1024) // (ppb * page_stride))
    bad_set: Set[int] = set()

    with tempfile.TemporaryDirectory() as tmp_dir:
        rb_path = Path(tmp_dir) / "oob_scan.bin"
        blk = 0
        while blk < scan_blocks:
            cnt = min(chunk_blks, scan_blocks - blk)
            addr = preset.start_offset_bytes + blk * preset.block_size
            read_len = cnt * ppb * page_stride
            res = subprocess.run(
                [
                    sys.executable,
                    str(nuwriter_py),
                    "--chip",
                    "ma35",
                    "--operation-timeout",
                    "900000",
                    "-r",
                    preset.pynuwriter_media,
                    hex(addr),
                    str(read_len),
                    str(rb_path),
                    "-o",
                    "withbad",
                ],
                stdout=subprocess.DEVNULL,
            )
            if res.returncode != 0:
                raise RuntimeError(f"Failed scanning NAND OOB bad blocks at {hex(addr)}")
            raw = rb_path.read_bytes()
            for i in range(cnt):
                pg0_oob0 = raw[(i * ppb + 0) * page_stride + preset.page_size]
                pg1_oob0 = raw[(i * ppb + 1) * page_stride + preset.page_size]
                if pg0_oob0 != 0xFF or pg1_oob0 != 0xFF:
                    bad_set.add(blk + i)
            blk += cnt

    return bad_set


def flash_with_pynuwriter(
    preset: NandPreset,
    root_dir: Path,
    output_path: Path,
    nuwriter_py: Path,
    ddr_bin: str,
    num_blocks_override: Optional[int] = None,
    check_only: bool = False,
) -> int:
    if not nuwriter_py.is_file():
        print(f"[ERROR] PyNuWriter not found at: {nuwriter_py}", file=sys.stderr)
        return 1

    if check_only:
        _, stats = build_dhara_fat_image(preset, root_dir, output_path, num_blocks_override)
        print(f"[MKFAT] Built & verified {output_path} ({stats['image_bytes']} bytes, {stats['fat_type']} {stats['volume_mb']} MB)")
        erase_len = (num_blocks_override or preset.num_blocks) * preset.block_size
        for cmd in (
            [sys.executable, str(nuwriter_py), "--chip", "ma35", "-a", ddr_bin, "--check"],
            [sys.executable, str(nuwriter_py), "--chip", "ma35", "-e", preset.pynuwriter_media,
             hex(preset.start_offset_bytes), hex(erase_len), "--check"],
            [sys.executable, str(nuwriter_py), "--chip", "ma35", "-w", preset.pynuwriter_media,
             hex(preset.start_offset_bytes), str(output_path), "--check"],
        ):
            rc = subprocess.run(cmd).returncode
            if rc != 0:
                return rc
        return 0

    eff_blocks = num_blocks_override if num_blocks_override is not None else preset.num_blocks
    print(f"[1/5] Building FAT volume from '{root_dir}' ({preset.name}, {eff_blocks} blocks)...")
    fat, nand_pages, total_sectors = build_fat_pages(preset, root_dir, eff_blocks)
    upages_per_blk = (1 << preset.log2_ppb) - ((1 << preset.log2_ppb) // (1 << choose_ppc(preset.log2_page_size, preset.log2_ppb)))
    est_good_blocks = (len(nand_pages) + upages_per_blk - 1) // upages_per_blk

    print(f"[2/5] Attaching DDR ({ddr_bin}) + XUSB via PyNuWriter...")
    attach_res = subprocess.run(
        [sys.executable, str(nuwriter_py), "--chip", "ma35", "-a", ddr_bin],
        text=True,
    )
    if attach_res.returncode != 0:
        return attach_res.returncode

    time.sleep(1.0)

    erase_len = eff_blocks * preset.block_size
    print(
        f"[3/5] Erasing {preset.pynuwriter_media} partition {preset.mtd_name} "
        f"({hex(preset.start_offset_bytes)} .. +{hex(erase_len)})..."
    )
    erase_res = subprocess.run(
        [
            sys.executable,
            str(nuwriter_py),
            "--chip",
            "ma35",
            "--operation-timeout",
            "900000",
            "-e",
            preset.pynuwriter_media,
            hex(preset.start_offset_bytes),
            hex(erase_len),
        ]
    )
    if erase_res.returncode != 0:
        return erase_res.returncode

    scan_blocks = min(eff_blocks, est_good_blocks + max(128, eff_blocks // 10))
    print(f"[4/5] Scanning physical OOB bad-block table ({scan_blocks} blocks) & encoding Dhara NFTL...")
    bad_blocks = scan_partition_bad_blocks(preset, nuwriter_py, scan_blocks)
    if bad_blocks:
        print(f"      Detected {len(bad_blocks)} physical bad block(s) in [0..{scan_blocks - 1}]: {sorted(bad_blocks)}")
    else:
        print(f"      Detected 0 physical bad blocks in [0..{scan_blocks - 1}]")

    binary, stats = encode_dhara_from_pages(
        preset, fat, nand_pages, total_sectors, output_path, eff_blocks, bad_blocks=bad_blocks
    )
    print(
        f"      Format={stats['fat_type']} ({stats['volume_mb']} MB), "
        f"Files={stats['files_packed']}, Dirs={stats['dirs_packed']}, "
        f"DharaPages={stats['dhara_pages']}, BadSkipped={stats['bad_blocks_skipped']}, "
        f"SpanBlocks={stats['image_blocks']}"
    )

    max_window_blocks = max(1, (64 * 1024 * 1024) // preset.block_size)
    total_span_blocks = stats["image_blocks"]
    windows: List[Tuple[int, int, bytes]] = []
    cur_blk = 0
    while cur_blk < total_span_blocks:
        while cur_blk < total_span_blocks and cur_blk in bad_blocks:
            cur_blk += 1
        if cur_blk >= total_span_blocks:
            break
        win_end = min(total_span_blocks, cur_blk + max_window_blocks)
        good_payload = b"".join(
            binary[b * preset.block_size : (b + 1) * preset.block_size]
            for b in range(cur_blk, win_end)
            if b not in bad_blocks
        )
        if good_payload:
            windows.append((cur_blk, win_end, good_payload))
        cur_blk = win_end

    print(
        f"[5/5] Programming {len(windows)} bad-block-aligned chunk(s) to "
        f"{preset.pynuwriter_media} @ {hex(preset.start_offset_bytes)}..."
    )
    with tempfile.TemporaryDirectory() as tmp_dir:
        for idx, (b_start, b_end, payload) in enumerate(windows):
            dest_addr = preset.start_offset_bytes + b_start * preset.block_size
            chunk_file = Path(tmp_dir) / f"nand_chunk_{idx:02d}.bin"
            chunk_file.write_bytes(payload)
            skipped_in_win = (b_end - b_start) - (len(payload) // preset.block_size)
            print(
                f"      Chunk {idx + 1}/{len(windows)}: phys_blks [{b_start}..{b_end - 1}] "
                f"({len(payload)} B, {skipped_in_win} bad skipped) -> {hex(dest_addr)}"
            )
            write_res = subprocess.run(
                [
                    sys.executable,
                    str(nuwriter_py),
                    "--chip",
                    "ma35",
                    "--operation-timeout",
                    "900000",
                    "-w",
                    preset.pynuwriter_media,
                    hex(dest_addr),
                    str(chunk_file),
                ]
            )
            if write_res.returncode != 0:
                return write_res.returncode
            time.sleep(0.3)

    return 0


# ---------------------------------------------------------------------------
# SD Card & eMMC MBR + FAT16/FAT32 Builder & PyNuWriter Programmer
# ---------------------------------------------------------------------------

def build_mbr_and_gpt_clear(part_start_lba: int, part_sectors: int, is_fat32: bool) -> bytes:
    """Build LBA 0 MBR + LBA 1 zeroed GPT-clear (1024 B total, stopping before IBR 0x400)."""
    hdr = bytearray(1024)
    # Optional 32-bit disk signature at 0x1B8
    struct.pack_into("<I", hdr, 0x1B8, 0x35443100)
    # Partition entry 0 at 0x1BE (16 bytes)
    dpt = bytearray(16)
    dpt[0] = 0x00
    dpt[1:4] = b"\xfe\xff\xff"
    dpt[4] = 0x0C if is_fat32 else 0x0E  # FAT32 LBA / FAT16 LBA
    dpt[5:8] = b"\xfe\xff\xff"
    clamped_sectors = min(part_sectors, 0xFFFFFFFF - part_start_lba)
    struct.pack_into("<II", dpt, 8, part_start_lba, clamped_sectors)
    hdr[0x1BE : 0x1CE] = dpt
    hdr[510:512] = b"\x55\xaa"
    # hdr[512:1024] remains all-zero so stale EFI GPT headers at LBA 1 are cleared
    return bytes(hdr)


def estimate_dir_bytes(root_dir: Path) -> int:
    total = 0
    for p in root_dir.rglob("*"):
        if p.is_file() and p.name not in {".gitkeep"}:
            total += ((p.stat().st_size + 32767) // 32768) * 32768
    return total


def query_block_device_sectors(nuwriter_py: Path, preset: BlockPreset) -> int:
    nuw_dir = nuwriter_py.resolve().parent
    if str(nuw_dir) not in sys.path:
        sys.path.insert(0, str(nuw_dir))
    import nuwriter  # type: ignore

    mode = "SD" if preset.pynuwriter_media == "emmc" else "SD1"
    cfg = nuwriter.RunConfig(None, nuw_dir, settings={"RUN": {"mode": mode}, mode: {"run": "read"}}, chip="ma35")
    devs = nuwriter.select_devices(nuwriter.discover_devices(), False, None)
    sess = nuwriter.UsbSession(devs[0], 10000, profile=cfg.profile)
    try:
        writer = nuwriter.create_writer(cfg, sess.transport, sess.reconnect, 60000)
        info = writer.get_info()
        return int(info.get(preset.info_sectors_key, 0))
    finally:
        sess.close()


def build_block_fat_image(
    preset: BlockPreset,
    root_dir: Path,
    output_path: Path,
    total_card_sectors: Optional[int] = None,
    size_mb_override: Optional[int] = None,
    label: Optional[str] = None,
) -> Tuple[bytes, bytes, dict]:
    est_bytes = estimate_dir_bytes(root_dir)
    if size_mb_override is not None:
        part_sectors = max(16384, (size_mb_override * 1024 * 1024) // preset.sector_size)
    elif total_card_sectors is not None and total_card_sectors > (preset.part_start_lba + 16384):
        part_sectors = total_card_sectors - preset.part_start_lba
    else:
        default_bytes = max(512 * 1024 * 1024, est_bytes + 128 * 1024 * 1024)
        part_sectors = default_bytes // preset.sector_size

    eff_label = label if (label and label != "NVT_NAND") else preset.default_label
    fat = FatSparseVolume(
        total_sectors=part_sectors,
        sector_size=preset.sector_size,
        page_size=2048,
    )
    part_prefix = fat.build_linear_prefix(
        root_dir=root_dir,
        volume_label=eff_label,
        hidden_sectors=preset.part_start_lba,
    )
    mbr_hdr = build_mbr_and_gpt_clear(
        part_start_lba=preset.part_start_lba,
        part_sectors=part_sectors,
        is_fat32=fat.is_fat32,
    )

    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_bytes(part_prefix)
    mbr_path = output_path.with_name(f"{preset.name}_mbr.bin")
    mbr_path.write_bytes(mbr_hdr)

    stats = {
        "target": preset.name,
        "media": preset.pynuwriter_media,
        "mount_point": preset.mount_point,
        "blk_name": preset.blk_name,
        "part_start": hex(preset.reserved_start_bytes),
        "part_start_lba": preset.part_start_lba,
        "part_sectors": part_sectors,
        "fat_type": "FAT32" if fat.is_fat32 else "FAT16",
        "cluster_kb": (fat.sec_per_clus * preset.sector_size) // 1024,
        "volume_mb": round((part_sectors * preset.sector_size) / (1024 * 1024), 2),
        "files_packed": fat.file_count,
        "dirs_packed": fat.dir_count,
        "prefix_bytes": len(part_prefix),
        "mbr_path": str(mbr_path),
    }
    return mbr_hdr, part_prefix, stats


def flash_block_with_pynuwriter(
    preset: BlockPreset,
    root_dir: Path,
    output_path: Path,
    nuwriter_py: Path,
    ddr_bin: str,
    size_mb_override: Optional[int] = None,
    label: Optional[str] = None,
    check_only: bool = False,
) -> int:
    if not nuwriter_py.is_file():
        print(f"[ERROR] PyNuWriter not found at: {nuwriter_py}", file=sys.stderr)
        return 1

    if check_only:
        _, _, stats = build_block_fat_image(
            preset=preset,
            root_dir=root_dir,
            output_path=output_path,
            size_mb_override=size_mb_override,
            label=label,
        )
        print(
            f"[MKFAT] Built & validated {output_path} (prefix={stats['prefix_bytes']} B, "
            f"{stats['fat_type']} {stats['volume_mb']} MB @ {stats['part_start']})"
        )
        for cmd in (
            [sys.executable, str(nuwriter_py), "--chip", "ma35", "-a", ddr_bin, "--check"],
            [sys.executable, str(nuwriter_py), "--chip", "ma35", "-w", preset.pynuwriter_media,
             "0x0", stats["mbr_path"], "--check"],
            [sys.executable, str(nuwriter_py), "--chip", "ma35", "-w", preset.pynuwriter_media,
             stats["part_start"], str(output_path), "--check"],
        ):
            rc = subprocess.run(cmd).returncode
            if rc != 0:
                return rc
        return 0

    print(f"[1/3] Attaching DDR ({ddr_bin}) + XUSB via PyNuWriter...")
    attach_res = subprocess.run(
        [sys.executable, str(nuwriter_py), "--chip", "ma35", "-a", ddr_bin],
        text=True,
    )
    if attach_res.returncode != 0:
        return attach_res.returncode

    time.sleep(1.0)

    nuw_dir = nuwriter_py.resolve().parent
    if str(nuw_dir) not in sys.path:
        sys.path.insert(0, str(nuw_dir))
    import nuwriter  # type: ignore

    mode = "SD" if preset.pynuwriter_media == "emmc" else "SD1"
    cfg = nuwriter.RunConfig(
        None,
        nuw_dir,
        settings={"RUN": {"mode": mode}, mode: {"run": "read"}},
        chip="ma35",
    )
    devs = nuwriter.select_devices(nuwriter.discover_devices(), False, None)
    sess = nuwriter.UsbSession(devs[0], 30000, profile=cfg.profile)
    try:
        writer = nuwriter.create_writer(cfg, sess.transport, sess.reconnect, 900000)
        info = writer.get_info()
        card_sectors = int(info.get(preset.info_sectors_key, 0))
        if card_sectors <= preset.part_start_lba + 16384:
            print(
                f"[ERROR] {preset.pynuwriter_media.upper()} not detected or too small "
                f"(reported sectors={card_sectors}). Check card insertion / hardware.",
                file=sys.stderr,
            )
            return 1

        print(
            f"[2/3] Building FAT volume from '{root_dir}' for {preset.pynuwriter_media.upper()} "
            f"({card_sectors} sectors)..."
        )
        mbr_hdr, part_prefix, stats = build_block_fat_image(
            preset=preset,
            root_dir=root_dir,
            output_path=output_path,
            total_card_sectors=card_sectors,
            size_mb_override=size_mb_override,
            label=label,
        )
        print(
            f"      DeviceSectors={card_sectors} ({round(card_sectors * 512 / (1024 * 1024), 2)} MB), "
            f"Partition={stats['blk_name']} -> {stats['mount_point']} @ {stats['part_start']}, "
            f"Format={stats['fat_type']} ({stats['volume_mb']} MB, {stats['cluster_kb']} KB cluster), "
            f"Files={stats['files_packed']}, Dirs={stats['dirs_packed']}, "
            f"StreamBytes={stats['prefix_bytes']} B"
        )

        max_chunk_bytes = 32 * 1024 * 1024
        total_len = len(part_prefix)
        num_chunks = (total_len + max_chunk_bytes - 1) // max_chunk_bytes
        print(
            f"[3/3] Programming MBR @ 0x0 (1024 B) + {output_path.name} ({total_len} B) to "
            f"{preset.pynuwriter_media} @ {stats['part_start']} in {num_chunks} chunk(s)..."
        )
        writer.program(0x0, mbr_hdr, 0)
        for idx in range(num_chunks):
            off = idx * max_chunk_bytes
            part = part_prefix[off : off + max_chunk_bytes]
            dest_addr = preset.reserved_start_bytes + off
            print(
                f"      Chunk {idx + 1}/{num_chunks}: {len(part)} B -> {hex(dest_addr)}",
                flush=True,
            )
            writer.program(dest_addr, part, 0)
    finally:
        sess.close()

    return 0


def main() -> int:
    script_dir = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(
        description="Pack mkfat/root into FAT16/FAT32 images for Raw NAND, SPI-NAND, SD Card, and eMMC"
    )
    parser.add_argument(
        "--target",
        choices=("rawnand", "spinand", "sd", "emmc", "both", "all"),
        default="both",
        help="Target storage media (rawnand, spinand, sd, emmc, both=NANDs, all=NANDs+SD+eMMC)",
    )
    parser.add_argument(
        "--root",
        default=str(script_dir / "root"),
        help="Source directory to pack into FAT root (default: ./root)",
    )
    parser.add_argument(
        "--output",
        help="Output binary path (default: ./output/<target>_*.bin)",
    )
    parser.add_argument(
        "--blocks",
        type=lambda s: int(s, 0),
        help="Override NAND partition eraseblock count (e.g. 960 for 128MB SPI-NAND, 8128 for 1GB Raw NAND)",
    )
    parser.add_argument(
        "--size-mb",
        type=int,
        help="Override SD/eMMC FAT partition size in MB (default: full card capacity on --flash, or auto offline)",
    )
    parser.add_argument(
        "--label",
        default="NVT_NAND",
        help="FAT volume label (max 11 ASCII chars)",
    )
    parser.add_argument(
        "--flash",
        action="store_true",
        help="Program the generated image to target storage via PyNuWriter",
    )
    parser.add_argument(
        "--nuwriter",
        default=str(script_dir.parent / "PyNuWriter" / "nuwriter.py"),
        help="Path to PyNuWriter nuwriter.py",
    )
    parser.add_argument(
        "--ddr",
        default="MA35D16A887C.bin",
        help="MA35 DDR config binary for PyNuWriter attach (default: MA35D16A887C.bin)",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Build image and validate PyNuWriter commands without touching USB hardware",
    )
    parser.add_argument(
        "--once",
        action="store_true",
        help="Non-interactive batch helper flag (ignored by mkfat.py, used by .bat wrapper)",
    )
    args = parser.parse_args()

    root_dir = Path(args.root).resolve()
    if args.target == "both":
        targets = ["rawnand", "spinand"]
    elif args.target == "all":
        targets = ["rawnand", "spinand", "sd", "emmc"]
    else:
        targets = [args.target]

    if args.flash and len(targets) != 1:
        print("[ERROR] --flash requires a single --target (rawnand, spinand, sd, or emmc)", file=sys.stderr)
        return 2

    for tname in targets:
        if tname in PRESETS:
            preset = PRESETS[tname]
            out_path = (
                Path(args.output).resolve()
                if (args.output and len(targets) == 1)
                else (script_dir / "output" / f"{tname}_dhara_fat.bin")
            )
            if args.flash or args.check:
                rc = flash_with_pynuwriter(
                    preset=preset,
                    root_dir=root_dir,
                    output_path=out_path,
                    nuwriter_py=Path(args.nuwriter).resolve(),
                    ddr_bin=args.ddr,
                    num_blocks_override=args.blocks,
                    check_only=args.check,
                )
                if rc != 0:
                    return rc
            else:
                _, stats = build_dhara_fat_image(
                    preset=preset,
                    root_dir=root_dir,
                    output_path=out_path,
                    num_blocks_override=args.blocks,
                    label=args.label,
                )
                print(
                    f"[OK] {tname:<8} -> {out_path} | {stats['fat_type']} {stats['volume_mb']} MB "
                    f"(mtd={stats['mtd_name']} @ {stats['start_offset']} -> {stats['mount_point']}) | "
                    f"files={stats['files_packed']} dirs={stats['dirs_packed']} "
                    f"image={stats['image_bytes']} B ({stats['image_blocks']} eraseblocks)"
                )
        else:
            bpreset = BLOCK_PRESETS[tname]
            out_path = (
                Path(args.output).resolve()
                if (args.output and len(targets) == 1)
                else (script_dir / "output" / f"{tname}_fat.bin")
            )
            if args.flash or args.check:
                rc = flash_block_with_pynuwriter(
                    preset=bpreset,
                    root_dir=root_dir,
                    output_path=out_path,
                    nuwriter_py=Path(args.nuwriter).resolve(),
                    ddr_bin=args.ddr,
                    size_mb_override=args.size_mb,
                    label=args.label,
                    check_only=args.check,
                )
                if rc != 0:
                    return rc
            else:
                _, _, stats = build_block_fat_image(
                    preset=bpreset,
                    root_dir=root_dir,
                    output_path=out_path,
                    size_mb_override=args.size_mb,
                    label=args.label,
                )
                print(
                    f"[OK] {tname:<8} -> {out_path} (+ {Path(stats['mbr_path']).name}) | "
                    f"{stats['fat_type']} {stats['volume_mb']} MB "
                    f"({stats['blk_name']} @ {stats['part_start']} -> {stats['mount_point']}) | "
                    f"files={stats['files_packed']} dirs={stats['dirs_packed']} "
                    f"prefix={stats['prefix_bytes']} B"
                )

    return 0


if __name__ == "__main__":
    sys.exit(main())
