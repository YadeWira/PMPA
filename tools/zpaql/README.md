# tools/zpaql

pmpa1's ZPAQL decoder (the zpaq-std plugin's codec, doc/ZPAQSTD.md):

- `gen_pmpadec.py`: compiles `pas/plugin/zpaql/*.zl`, with the tables of
  PMPA's own sources packed, into `pas/plugin/pmpa1zpaql.inc`; `--check`
  says whether that file is current.
- `test_pmpadec.py`: runs the decoder on the segments `test_pmpa1 -seg`
  writes and compares with the originals, with `pcomprun.c`, a ZPAQL
  interpreter in C.

`zpaqlc.py` (a compiler from a subset of Python to ZPAQL) and `zpaqlvm.py`
(an assembler and interpreter with libzpaq's semantics) come from
[PJA](https://github.com/YadeWira/PJA) (`tools/zpaql`, commit 9b20b8d), MIT,
unchanged. Their documentation is in PJA's `tools/zpaql/README.md`.
