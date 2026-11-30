#!/usr/bin/env python3
"""Differential parity and unit verification suite for kd-hifiasm (MalamuteAsm)."""

from __future__ import annotations

import argparse
import gzip
import os
import random
import struct
import subprocess
import tempfile
import zlib
from pathlib import Path


def make_bgzf_bytes(raw: bytes, block_size: int = 16384) -> bytes:
    """Create a valid multi-block BGZF stream using standard library zlib."""
    chunks: list[bytes] = []
    for off in range(0, len(raw), block_size):
        block = raw[off : off + block_size]
        chunks.append(_bgzf_block(block))
    # Append standard 28-byte empty BGZF EOF marker
    chunks.append(_bgzf_block(b""))
    return b"".join(chunks)


def _bgzf_block(data: bytes) -> bytes:
    comp_obj = zlib.compressobj(level=6, method=zlib.DEFLATED, wbits=-15)
    cdata = comp_obj.compress(data) + comp_obj.flush()
    bsize = 18 + len(cdata) + 8 - 1
    header = (
        struct.pack("<BBBBIBB", 0x1F, 0x8B, 8, 4, 0, 0, 255)
        + struct.pack("<H", 6)
        + struct.pack("<BBHH", ord("B"), ord("C"), 2, bsize)
    )
    crc = zlib.crc32(data) & 0xFFFFFFFF
    trailer = struct.pack("<II", crc, len(data) & 0xFFFFFFFF)
    return header + cdata + trailer


def generate_synthetic_hifi_fastq(path: Path, genome_len: int = 80000, coverage: int = 25, seed: int = 42) -> str:
    """Generate a deterministic high-accuracy synthetic HiFi FASTQ dataset."""
    rng = random.Random(seed)
    bases = "ACGT"
    genome = "".join(rng.choice(bases) for _ in range(genome_len))
    read_len = 8000
    n_reads = max(60, (genome_len * coverage) // read_len)
    comp = str.maketrans("ACGT", "TGCA")

    lines: list[str] = []
    for i in range(n_reads):
        start = (i * (genome_len - read_len)) // max(1, n_reads - 1) if i < n_reads // 2 else rng.randint(0, genome_len - read_len)
        seq = list(genome[start : start + read_len])
        # Inject ~0.15% substitution error (realistic HiFi Q28)
        for pos in range(len(seq)):
            if rng.random() < 0.0015:
                alts = [b for b in bases if b != seq[pos]]
                seq[pos] = rng.choice(alts)
        s = "".join(seq)
        if i % 2 == 1:
            s = s.translate(comp)[::-1]
        qual = "~" * len(s)
        lines.append(f"@sim_hifi_{i:05d}\n{s}\n+\n{qual}\n")
    raw = "".join(lines).encode("ascii")
    path.write_bytes(raw)
    return genome


def run_cmd(cmd: list[str], env: dict[str, str] | None = None, check: bool = True) -> subprocess.CompletedProcess[str]:
    proc = subprocess.run(cmd, capture_output=True, text=True, env=env)
    if check and proc.returncode != 0:
        raise RuntimeError(f"Command failed (rc={proc.returncode}): {' '.join(cmd)}\nstdout:\n{proc.stdout}\nstderr:\n{proc.stderr}")
    return proc


def check_gfa_parity(stock_prefix: Path, kd_prefix: Path, label: str) -> list[str]:
    suffixes = ["bp.p_ctg.gfa", "bp.r_utg.gfa", "bp.p_utg.gfa", "bp.hap1.p_ctg.gfa", "bp.hap2.p_ctg.gfa"]
    checked: list[str] = []
    for suf in suffixes:
        s_path = Path(f"{stock_prefix}.{suf}")
        k_path = Path(f"{kd_prefix}.{suf}")
        if s_path.exists() or k_path.exists():
            if not (s_path.exists() and k_path.exists()):
                raise AssertionError(f"[{label}] file existence mismatch for {suf}")
            s_bytes = s_path.read_bytes()
            k_bytes = k_path.read_bytes()
            if s_bytes != k_bytes:
                raise AssertionError(f"[{label}] byte diff detected in {suf} (stock={len(s_bytes)} B, kd={len(k_bytes)} B)")
            checked.append(suf)
    if "bp.p_ctg.gfa" not in checked:
        raise AssertionError(f"[{label}] missing bp.p_ctg.gfa output")
    return checked


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify kd-hifiasm parity, SIMD, gzip/BGZF I/O, and --memory-budget.")
    parser.add_argument("--stock", type=Path, required=True, help="Path to stock hifiasm binary")
    parser.add_argument("--kd-hifiasm", type=Path, required=True, help="Path to kd-hifiasm binary")
    parser.add_argument("--unit-bin", type=Path, default=None, help="Optional compiled test_kd_simd_gzio binary")
    parser.add_argument("--reads", type=Path, default=None, help="Optional external FASTQ.gz fixture")
    args = parser.parse_args()
    stock_bin = args.stock.resolve()
    kd_bin = args.kd_hifiasm.resolve()
    unit_bin = args.unit_bin.resolve() if args.unit_bin else None

    # 1. Verify CLI diagnostics (--version, --doctor, invalid --memory-budget)
    ver = run_cmd([str(kd_bin), "--version"])
    assert "0.25.0-r726" in ver.stdout and "kd-hifiasm" in ver.stdout, f"Unexpected --version: {ver.stdout}"

    doc = run_cmd([str(kd_bin), "--doctor"])
    for key in ("simd_backend:", "gzip_backend:", "host_ram_gib:", "recommended_f:"):
        assert key in doc.stdout, f"Missing {key} in --doctor:\n{doc.stdout}"

    bad = run_cmd([str(kd_bin), "--memory-budget", "not_a_size", "dummy.fq"], check=False)
    assert bad.returncode != 0, "Expected non-zero exit on invalid --memory-budget"

    with tempfile.TemporaryDirectory(prefix="kd_hifiasm_ci_") as tmp:
        tmp_path = Path(tmp)

        # 2. Verify SIMD + budget + kd_gzio unit test across plain, gzip, multi-member gzip, BGZF, and forced zlib
        plain_fq = tmp_path / "reads.fq"
        generate_synthetic_hifi_fastq(plain_fq)
        raw_bytes = plain_fq.read_bytes()

        single_gz = tmp_path / "reads.single.fq.gz"
        single_gz.write_bytes(gzip.compress(raw_bytes))

        mid = len(raw_bytes) // 2
        multi_gz = tmp_path / "reads.multi.fq.gz"
        multi_gz.write_bytes(gzip.compress(raw_bytes[:mid]) + gzip.compress(raw_bytes[mid:]))

        bgzf_gz = tmp_path / "reads.bgzf.fq.gz"
        bgzf_gz.write_bytes(make_bgzf_bytes(raw_bytes))

        if unit_bin and unit_bin.exists():
            run_cmd([str(unit_bin), str(plain_fq), str(single_gz), str(multi_gz), str(bgzf_gz)])
            env_zlib = dict(os.environ, KD_HIFIASM_FORCE_ZLIB="1")
            run_cmd([str(unit_bin), str(plain_fq), str(single_gz), str(multi_gz), str(bgzf_gz)], env=env_zlib)

        # 3. Differential assembly parity on synthetic HiFi reads (single-member gzip, multi-member gzip, BGZF)
        target_reads = args.reads.resolve() if args.reads else single_gz
        stock_out = tmp_path / "stock_asm"
        kd_out = tmp_path / "kd_asm"
        kd_bgzf_out = tmp_path / "kd_bgzf_asm"
        kd_mb_out = tmp_path / "kd_mb_asm"
        kd_zlib_out = tmp_path / "kd_zlib_asm"

        run_cmd([str(stock_bin), "-o", str(stock_out), "-t", "2", "-f", "0", str(target_reads)])
        run_cmd([str(kd_bin), "-o", str(kd_out), "-t", "2", "-f", "0", str(target_reads)])
        checked = check_gfa_parity(stock_out, kd_out, "default")

        mb_proc = run_cmd([
            str(kd_bin), "-o", str(kd_mb_out), "-t", "2", "-f", "0",
            "--memory-budget", "2G", str(target_reads),
        ])
        assert "advisory --memory-budget=2G" in mb_proc.stderr, f"Missing advisory log:\n{mb_proc.stderr}"
        check_gfa_parity(stock_out, kd_mb_out, "memory-budget-2G")

        env_zlib = dict(os.environ, KD_HIFIASM_FORCE_ZLIB="1")
        run_cmd([str(kd_bin), "-o", str(kd_zlib_out), "-t", "2", "-f", "0", str(target_reads)], env=env_zlib)
        check_gfa_parity(stock_out, kd_zlib_out, "force-zlib")

        if args.reads is None:
            run_cmd([str(kd_bin), "-o", str(kd_bgzf_out), "-t", "2", "-f", "0", str(bgzf_gz)])
            check_gfa_parity(stock_out, kd_bgzf_out, "bgzf-input")

            # Verify --memory-budget auto without explicit -f selects safe bloom filter and completes cleanly
            auto_out = tmp_path / "kd_auto_asm"
            auto_proc = run_cmd([
                str(kd_bin), "-o", str(auto_out), "-t", "2",
                "--memory-budget", "512M", str(single_gz),
            ])
            assert "bf_shift=0" in auto_proc.stderr, f"Expected bf_shift=0 for 512M budget:\n{auto_proc.stderr}"
            check_gfa_parity(stock_out, auto_out, "memory-budget-512M-auto-bf")

        p_ctg = Path(f"{kd_out}.bp.p_ctg.gfa")
        s_lines = [ln for ln in p_ctg.read_text(encoding="utf-8").splitlines() if ln.startswith("S\t")]
        assert len(s_lines) >= 1, "Expected at least 1 assembled primary contig"
        total_bp = sum(len(ln.split("\t")[2]) for ln in s_lines)
        print(
            f"kd-hifiasm differential parity PASS: {len(checked)} GFA files ({', '.join(checked)}), "
            f"{len(s_lines)} primary contig(s), {total_bp} bp, 0 diffs."
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
