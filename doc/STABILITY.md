# What does not change

From 0.9.0, every format PMPA writes is fixed (Wira's decision of
19/12/2026, as PJA's and PPA's from their 0.9.0): a `.pmpa`, a filter
stream or a 7-Zip archive written by 0.9.0, or by any earlier published
release, is read by every release after it, and none of the formats below
changes again. Before the freeze: the PNG covers through PPA (stream
version 12), a fuzz of damaged streams, every published release's `.pmpa`
read back, and the documents read against the code. A new kind of picture
or segment comes as a new codec stream version beside these, which the
releases before it refuse cleanly (below), reading everything else as
before. 1.0.0 comes when PMPA has a 7-Zip method ID of its own (below).

What may always change: speed, the encoder's choices (a later release
may write other, smaller bytes for the same file, in a format every later
release reads), and the files PMPA takes (more, never fewer).

## The `.pmpa` file

`doc/FORMAT.md`. Magic `PMPA`, version 1 (written since 0.1.0); the stored
flag; the descriptor with the original's size, BLAKE3-128 and extension.
Flags past the stored flag, and versions past 1, are refused
(`UnknownFlag`, `FutureVersion`) before anything is decoded.

## The codec stream

`doc/CODEC.md`. Its first byte is its version:

| version | written by | read by |
|---|---|---|
| 1 to 6 | development builds before 0.1.0, never published | every release (`pas/tests/test_codec.pas` decodes each) |
| 7 | 0.1.0 (bands of 2 MiB, C hot loops) | every release since 0.1.0 |
| 8 | 0.2.0 to 0.3.x (version 7, and the JPEG pictures in ID3v2 tags through PJA) | every release since 0.2.0 |
| 9 | 0.4.0 to 0.5.x (version 8's layout, the pictures through PJA 0.9.8, which may write streams PJA 0.6 cannot read) | every release since 0.4.0 |
| 10 | 0.6.0 to 0.7.x (Layer III's values before their side information, a new model in C; the filler, `main_data_begin` and the other bytes modelled anew) | every release since 0.6.0 |
| 11 | 0.8.0 to 0.8.2 (version 10 with a lighter model of Layer III's values: 7 counters in place of 13, the long mantissas' low bits by one counter) | every release since 0.8.0 |
| 12 | 0.9.0 and later, the version the freeze fixes (version 11, and the PNG pictures in ID3v2 tags through PPA, its stream versions up to 7; the JPEG ones through PJA) | every release since 0.9.0 |

A version past its own is refused as `FutureVersion` before it is decoded,
never read as something else. A stream version that is published is never
changed: a new model, a new kind of segment or a new codec for the
pictures (PNG through PPA, in version 12) comes as a new version beside
these. `pmpa selftest` checks that this build writes its own stream for its
samples (a JPEG cover and a PNG one among them), and reads 0.1.0's version
7, 0.3.x's version 8, 0.5.2's version 9, 0.7.0's version 10 and 0.8.2's
version 11.

Stream versions 8 to 11 hold each picture as a PJA codec stream (versions 7, or
6 with 7 for a JPEG with JPEGs inside it), written by the PJA vendored
unmodified in `vendor/pja` (0.6.2 in PMPA 0.2.0, 0.6.3 in 0.3.0, 0.9.8 in
0.4.0 and 0.5.0, 0.9.9 from 0.5.1 to 0.8.2, which writes 0.9.8's bytes: on 55 real covers 0.9.8 writes the very bytes 0.6.3 did, but for a
JPEG cut short it may write a stream 0.6.3 cannot read: hence version 9). PJA froze
those stream versions in its 0.9.0. From PMPA 0.9.0 the PJA is the one PPA
vendors (`vendor/ppa/vendor/pja`: 0.9.18, 0.9.25 in PMPA 0.9.5, 0.9.26 since 0.9.6), which reads every stream those
did. Version 12 holds a PNG picture as a PPA codec stream (PPA froze its
formats in its 0.9.0), written by PPA vendored unmodified in `vendor/ppa`
(0.9.1, 0.9.4 in PMPA 0.9.5, 0.9.5 since 0.9.6) in its stream version 7 at most: PPA has
newer ones since its 0.9.2, which PMPA 0.9.0 to 0.9.4 would refuse
(`tests/frozen` holds two covers they would change). A later PJA or PPA that wrote other streams would be a new
PMPA stream version.

## The library and 7-Zip

Since 0.5.0, libpmpa (`pmpa.so`, `pmpa.dll`, `pmpa.dylib`, `doc/LIBRARY.md`)
is also a 7-Zip codec: the method `PMPA`, 7-Zip's experimental ID `03 7F 20`,
in the family's share for PMPA (`03 7F 20` to `03 7F 2F`). Its filter
stream (magic `PMPF`, version 1; records 00, 01 and FF since 0.5.0, 02
since 0.7.0) is read by every later release; a filter version past 1, a
record 03 to FE or a run whose codec stream is of a later version is
refused as `PMPA_E_VERSION` (7-Zip's "Unsupported Method"). 1.0.0 brings an
ID of PMPA's own, and archives written with `03 7F 20` keep opening.

## The zpaq-std codecs

One, `pmpa1` ([ZPAQSTD.md](ZPAQSTD.md)). Since 0.9.2, the first release that has it,
its name keeps its stream, what it takes and its ZPAQL decoder byte for
byte, forever: a change to any is a new name (never ending in z, o or 8),
and `pmpa1` stays in the plugin to read.
