# Third-Party Notices

`kd-hifiasm` (internal codename `MalamuteAsm`) is an Apple Silicon ARM64 and RAM-aware derivative of upstream `hifiasm`. All upstream copyright notices and permissive licenses are preserved verbatim.

## Upstream Base Software

- **hifiasm** (`0.25.0`, release tag `0.25.0`, commit `ec9a8b222d149d25b7355e83765698640d59b189`)
  - Source: `https://github.com/chhylp123/hifiasm`
  - Authors: Haoyu Cheng, Heng Li, and hifiasm contributors
  - License: MIT License (preserved verbatim in `LICENSE`)

## Bundled Upstream Components

- **klib headers** (`kalloc.h`, `kalloc.cpp`, `kavl.h`, `kdq.h`, `ketopt.h`, `khash.h`, `khashl.h`, `kseq.h`, `ksort.h`, `kthread.h`, `kthread.cpp`, `kvec.h`)
  - Author: Heng Li
  - License: MIT License
- **ksw2** (`ksw2.h`, `ksw2_extz2_sse.c`, bundled by upstream hifiasm)
  - Author: Heng Li
  - License: MIT License

## Dynamic Library Dependencies

- **libdeflate** (optional acceleration, disabled cleanly with `HAVE_LIBDEFLATE=0`)
  - Source: `https://github.com/ebiggers/libdeflate`
  - Author: Eric Biggers
  - License: MIT License
- **zlib** (always-available streaming gzip fallback)
  - Source: `https://zlib.net/`
  - Authors: Jean-loup Gailly and Mark Adler
  - License: zlib License
