# PMPA codec

How PMPA reads an MPEG audio file and what it does with it, layer by
layer, with what was measured along the way.

## The parser (`pas/pmpampeg.pas`)

The parser cuts the whole file into consecutive segments: frames, tags
(ID3v2 anywhere, ID3v1, APE and Lyrics3 v2 at the end) and raw bytes. The
segments tile the file, so a mistake by the parser only costs compression,
never exactness.

A frame is believed only as part of a run: 3 frames in a row of the same
stream (version, layer, sample rate, free format or not), or fewer that end
the audio or meet an ID3v2 tag. Once a run is believed, its frames are taken
for as long as they are of the same stream and fit. A frame the file cuts
short is raw. A free-format frame's length is the distance to the next
header of the same stream, tried candidate by candidate until one makes a
run.

Checked on 01/11/2026 against the 42 files of the local sample corpus that
`file` calls MPEG audio, or that have an MPEG audio extension (31.6 MB),
with ffprobe's packet count as the reference:

- 13 files: the same frames as ffprobe, or one more, which is the
  LAME/Xing frame that ffmpeg does not count as audio.
- 10 files: one frame fewer, and that frame is the one the file cuts short
  (1 to 62 bytes left), which ffprobe counts and PMPA keeps as raw.
- 1 file (a game's, with data chunks between its frames): one frame fewer,
  not yet explained.
- 18 files with no frames by either count: databases and other files with
  an `.mp1`, `.mp3` or `.bnd` name.
- The raw bytes inside the files with frames are not frames: a container's
  header before the audio (324 and 14,427 bytes), 835 zeros of padding
  after an ID3v2 tag, the game file's data chunks.

Of the 31.6 MB, 31.35 MB are frames and 0.25 MB raw.

## The stream, version 1 (`pas/pmpacodec.pas`)

```
version     1 B      1
length      varint   the original's length
segments    arithmetic-coded, to the end
```

The segments are the parser's, in order, until the original's length:

- the **kind**: 3 binary decisions, in the context of the kind before;
- a **frame**: its 32-bit header, each bit in the context of the same bit of
  the header before and of whether the bits so far all matched it; a
  free-format frame then gives its length without padding (the same as the
  last one, or 16 bits); then the frame's other bytes;
- **anything else**: its length (its bit length in 6 decisions, then the
  bits below the top one), then the bytes.

Bytes are coded bit by bit in the context of the bits of the byte so far:
alone inside frames (order 0), with the byte before elsewhere (order 1).
Order 1 inside frames made the samples 7.9% *larger* (65,536 contexts to
learn on data close to noise); order 0 makes them 95.11% of their size.

This version is a scaffold: it knows where the frames are and what their
headers say, not what is inside them. Measured on 01/11/2026:

| set | files | size | `.pmpa` |
|---|---|---|---|
| synthetic samples (`tests/`, codec streams only) | 41 | 723,039 B | 95.11% |
| the local corpus's files with MPEG audio | 24 | 31.4 MB | 97.02% |

Every file came back byte for byte. The 18 corpus files with no MPEG audio
frame were refused.

## The stream, version 2: Layer III's structure (`pas/pmpal3.pas`)

Version 2 codes a Layer III frame by what it is. The decoder reads version
1 streams too (`test_codec` makes them and decodes them).

- The **side information**, field by field, each in the context of the
  bits of the field so far, of the same field in the granule before (the
  same channel's, in this frame or the last), and of whether the bits so
  far all matched it.
- The **CRC**, when there is one, as one decision: it is the one the header
  and side information give. When it is not, its 16 bits follow.
- The **slots**, as part of the run's slot stream (the slots of a run of
  frames laid end to end, in which the bit reservoir places each frame's
  main data): the filler up to where the frame's main data starts, then
  its main data. A decision after each frame says whether the run goes on;
  when it does not, the rest of the slot stream is filler.
- A frame whose main data does not fit (it starts before the run, or
  overlaps the frame before) leaves its slots to the filler.

The slot stream's bits are still coded as bytes are in version 1: in the
context of the bits of their byte so far (order 0), main data and filler
apart. With 12 bits of history instead, the samples came out at 96.57%
(4,096 contexts to learn on data close to noise).

Every Layer III frame of the samples and the corpus (55,388 frames) gives
its side information back bit for bit, all 65 CRCs match, and the main data
of every frame is where the reservoir says, but one: the frame after the
junk in `tests/odd/junk_between.mp3`, whose reservoir points into the junk.

Measured on 01/11/2026:

| set | files | size | version 1 | version 2 |
|---|---|---|---|---|
| synthetic samples (codec streams only) | 41 | 723,039 B | 95.11% | 93.73% |
| the local corpus's files with MPEG audio | 24 | 31.4 MB | 97.02% | 94.18% |

## The stream, version 3: Layer III's values (`pas/pmpahuff.pas`)

Each granule's main data is its scalefactors (part 2, whose length the side
information gives) and its Huffman-coded values (part 3). Version 3 decodes
the values and codes them instead of their bits:

- the scalefactors, as bits (as in version 2);
- one decision: the values are modelled (they decode, and coded again give
  the same bits), or the granule's bits follow as they are;
- how many count1 quadruples (8 bits, in the context of the last granule's);
- each value: whether it is 0; if not, "greater than k" for k = 1, 2, ...
  up to what its table allows; above 15 in a table with linbits, the
  escape's bit length and bits; then the sign. The contexts are what the
  table allows, the two values before, the same value in the granule
  before (same channel) and where in the granule the value is;
- the tail: what the bits hold after the last whole quadruple (a quadruple
  cut short, or stuffing after the 576th value), as bits. The decoder knows
  its length: what the values come to, taken from part 3's.

The Huffman tables are ISO/IEC 11172-3's (Annex B, table B.7): `test_l3`
checks that each is a complete prefix code and that every band table
covers 576 values. Region 1 of a block with window switching starts after
8 long bands, or 3 short bands in each window: 36 values in MPEG-1, 54 in
MPEG-2, 108 at 8 kHz (72 for short blocks).

Every granule of the samples (3,576) and of the corpus (204,850) decodes
regularly and, coded again, gives its bits back; 596 granules of one corpus
file and 38 of the shine sample carry a tail (1,049,048 and 11,116 bits).

Measured on 01/11/2026 (8 threads; with other work running):

| set | files | size | version 2 | version 3 |
|---|---|---|---|---|
| synthetic samples (codec streams only) | 41 | 723,039 B | 93.73% | 92.45% |
| the corpus's MPEG files | 24 | 31.4 MB | 94.18% | 90.39% |

**A correction (01/11/2026):** the corpus figures first published for
versions 1 to 3 (96.74%, 94.42%, 90.99% of "24.8 MB") left out a 6.5 MB
file: its name has a space, and the awk that added up `pmpa list`'s
output read the wrong columns. The figures above are measured again, from
the files' sizes; `scripts/measure.sh` now measures that way, and checks
that every file comes back.

## The stream, version 4: a model that mixes (`pas/pmpamodel.pas`)

Version 4 codes Layer III's values, scalefactors and part2_3_length anew.
`pas/pmpamodel.pas` comes from PJA by way of PRA: hashed counters, a
logistic mixer (with SSE4.1 assembly; `PMPA_NOASM=1` takes the Pascal
path, and `run_tests.sh` checks that both make the same streams) and an
APM, all in 32-bit integers.

- **part2_3_length is not sent** for a granule whose values are modelled:
  it is its scalefactors' bits, plus its values coded again, plus its tail,
  whose length is sent (one decision when there is none). The side
  information is written, and the CRC coded, once the frame's granules
  are. A decision says whether the frame's main data is where its side
  information puts it; the decoder checks every granule against the slot
  stream as it goes.
- **Scalefactors** are values: each bit mixes its place in the block
  kind's layout, the same place in the last granule of that kind and
  channel, the scalefactor sent before it, and the other channel's.
- **Values**: zero or not, the bit length (up to 4: values to 15), the bits
  below the top one, the linbits escape above 15; each decision mixes ten
  contexts (the two values before; the same value's neighbourhood in the
  granule before; the position, fine and coarse; the other channel's
  value; the change of global gain; the change of the value's quantization
  step (global gain, scalefactor, preemphasis, subblock gain); the step
  itself; how far the region's end is; a magnitude estimate from all the
  neighbours), then an APM in the context of the decision, the table and
  the estimate.
- **Signs** in the context of the other channel's sign at that place and
  of the value before's: they were 1 bit each, they are 0.98.
- **The count1 quadruples** in the context of where the last granule's
  values ended.

Measured with `scripts/measure.sh` on 01/11/2026 (8 threads, other work
running), and with packMP3 3.0f (`-nc`) on the same Layer III files:

| set | files | size | version 3 | version 4 | packMP3 3.0f |
|---|---|---|---|---|---|
| synthetic samples (codec streams only) | 41 | 723,039 B | 92.45% | 82.0% | |
| the corpus's MPEG files | 24 | 31.4 MB | 90.39% | 87.03% | |
| of them, Layer III | 11 | 24.2 MB | 88.4% | 84.04% | 84.36% (it stores one of them as it is) |
| of them, Layer II (not modelled yet) | 13 | 7.2 MB | | 97.15% | |

Where version 4's bits go on those 11 Layer III files (`pas/tests/bitcosts.pas`,
built with `-dPMPA_COSTS`): magnitudes 37.8% of the input, zero flags
20.9%, signs 19.9%, scalefactors 2.3%, the rest of the side information
2.4%, everything else under 1%.

**Speed is the price for now:** the corpus takes 31 s to compress (which
decodes to verify) and 13 s to extract on 8 threads, one file a thread;
packMP3 does a 6.5 MB file in 2 s. Every decision mixes ten counters.

## The stream, version 5: Layer I and II (`pas/pmpal12.pas`)

After its header (and CRC) a Layer I or II frame is its bit allocation,
Layer II's scfsi, its scale factors and its samples, then ancillary data.
Every field has a fixed length once the allocation is known, so
`pmpal12` writes back exactly what it reads. Layer II's allocation tables
(ISO/IEC 11172-3 B.2a to B.2d, 13818-3 B.1) are chosen by the bitrate per
channel and the sample rate (by the frame's length, in free format).

A grouped code word above what its levels allow (3 levels in 5 bits can
say up to 26, and some encoders write 27 to 31) is kept as it is: 280
frames of the real streams below have one. Parsing fails only when the
fields do not fit in the frame, or an allocation is not in the table; such
a frame is coded as bytes, after a decision that says so.

Version 5 codes, by mixing (`pmpamodel`):

- the **allocation**, subband by subband, in the context of the last
  frame's allocation in that subband, the subband before and the other
  channel;
- the **scfsi** and the **scale factors** that scfsi sends, by the last
  frame's, the one before in this subband and frame, the subband before
  and the other channel;
- the **samples**, subband by subband in time order, centred on their
  middle level: zero or not, the sign, the bit length of the magnitude and
  the bits below its top one. The contexts are the two samples before
  (the last frame's at the start) on a signed log scale, their linear
  prediction 2 x[i-1] - x[i-2], their magnitudes and the subband, the other
  channel's sample at the same time, and the scale factor; the mixer's
  weights are chosen by the quantization class and the decision;
- the **CRC** as one decision, and the **ancillary data** as bits.

The signs and the prediction are what pays: with magnitudes only as
contexts the 10 files below were 83.27% of their size, with the signed
samples before and the prediction 76.50%.

The local corpus has 13 Layer II files and no Layer I. The streams below
come from samples.ffmpeg.org (not part of this repository): its MPEG-1 and
MPEG-2 programs, transport streams, VCD and SVCD captures and AVI files
with MPEG audio, the audio taken out with `ffmpeg -c copy` (the encoders'
frames as they are), and its three Layer I streams. A stream labelled MP2
that holds AC-3 (a sample of a bug report) is left out, and of two copies
of one stream, one.

Measured with `scripts/measure.sh` on 01/11/2026 (8 threads, other work
running); packMP2 0.8 on the same files (`u`, then `c -O`; a file it
cannot take counts at its own size: one):

| set | files | size | version 4 | version 5 | packMP2, zpaq 5 | packMP2, zstd 9 |
|---|---|---|---|---|---|---|
| Layer II from samples.ffmpeg.org | 53 | 42.9 MB | | 72.08% | 76.95% | 87.07% |
| Layer I from samples.ffmpeg.org | 3 | 1.1 MB | | 51.57% | | |
| the local corpus's Layer II files | 13 | 7.2 MB | 97.15% | 78.37% | | |
| the local corpus's MPEG files | 24 | 31.4 MB | 87.03% | 82.75% | | |

`test_l12` reads and writes back every Layer I and II frame of those
streams and the corpus (99,598 of 99,599: the one left is cut short in a
transport stream), and every CRC matches.

Corrected on 11/11/2026: packMP2's two columns are the size of what it
wrote, not checked. Its round trip (`d`, then `p`) gives back only 18 of the
53 Layer II streams byte for byte (34 differ, most short of their last 66
to 672 bytes, every step exiting 0); a stream that does not come back
counted at its own size, packMP2 0.8 with zpaq 5 makes 95.39%.

## The stream, version 6: the same models, faster

Version 6 codes what version 5 does, faster:

- Layer III's values: each context's hash is made once a value, not once
  a decision, and the decisions of one value (15 there can be: zero, bit
  length, the bits below the top one) share a line of 16 counters, the
  line the context's hash picks. Two of version 5's ten contexts are left
  out (the coarse position with the neighbours, and the magnitude
  estimate, which still picks the APM's context): without them the files
  were a little smaller. Without four, 0.13 points bigger on the corpus's
  Layer III; that was not worth the 15% it saved.
- Layer I and II's samples: the contexts' hashes once a sample, each
  decision mixed in by one multiplication.
- Compressing a file with 2 threads or more verifies on a second thread,
  decoding the stream as it comes out (`TLiveStream`), instead of after.
  The stream is the same either way (`test_codec` checks it).

Measured on 01/11/2026, one file (the corpus's 6.5 MB Layer III file), on a
machine with other work running:

| | version 5 | version 6 |
|---|---|---|
| compress, 1 thread | 25.5 s | 18.1 s |
| compress, 2 threads | (the same as 1) | 10.3 s |
| extract | 12.2 s | 9.8 s |

And with `scripts/measure.sh`, 8 threads, one file a thread:

| set | files | version 5 | version 6 |
|---|---|---|---|
| the corpus's MPEG files | 24 | 82.75%; 34.3 s / 14.3 s | 82.78%; 31.3 s / 10.5 s |
| of them, Layer III | 11 | 84.04% | 84.07% |
| Layer II from samples.ffmpeg.org | 53 | 72.08% | 72.13% |

Most of the time is still the mixing (counters, mixer, APM) and the
contexts made for each value, in Pascal: packMP3 does the 6.5 MB file in
2 s. The family's way is the model's hot loop in C, as PJA's.

## Layer III's values in C (`pas/pmpal3c.c`)

The hot loop of stream version 6's Layer III model (each granule's values:
their contexts, the mixing, the APM, the arithmetic coding) is also written
in C, the family's way (PJA's version 7 model). It writes the same streams
as the Pascal: `run_tests.sh` (gcc) and every CI platform (clang, MinGW-w64
gcc on Windows x86) compare the two (`PMPA_NOC=1` takes the Pascal path in
a program that has the C). The C takes no memory and calls no library:
`pas/pmpac.pas` hands it the tables once, `pmpacodec` the counters, mixer,
APM and coder's state for each granule, and two callbacks carry bytes in
and out of the coder; the structs' layout is checked against the Pascal
records before the C is used.

Measured on 01/11/2026 (clang 19, the same machine and load as before):

| | Pascal | C |
|---|---|---|
| a 6.5 MB MP3, compress, 1 thread | 18.1 s | 12.1 s |
| the same, 2 threads | 10.3 s | 6.1 s |
| the same, extract | 9.8 s | 4.7 s |
| the corpus's 24 MPEG files, 8 threads, compress / extract | 31.3 s / 10.5 s | 22.5 s / 6.3 s |

Layer I and II's samples followed (`pmpac_samples`), the same way: on
the 56 Layer I and II streams from samples.ffmpeg.org, 8 threads, compress
20.6 s -> 13.3 s and extract 10.9 s -> 6.9 s; one 2 MB MP2 extracts in
1.6 s instead of 2.8 s. The suite also checks that the C is in use where
it is linked (a layout that does not match would leave every comparison
comparing the Pascal with itself).

## Speed, without touching the format (01/11/2026)

What is left is the models' arithmetic itself: decoding the first 400 KB
of the 6.5 MB MP3 is 2.58 million decisions, about 376 instructions each
in C (8 counters looked up and updated, a mixer of 9 inputs trained, an
APM, the coder), and that is two thirds of the run. Measured with
callgrind (instructions, which other work on the machine does not move):

- `squash` by a table instead of its interpolation: 2.230 to 2.194
  billion instructions (1.6%). Kept.
- The mixer's dot product and training in SSE4.1 (the same integers, four
  lanes at once): with 9 lanes the calls cost more than they saved, best
  of three 5.29 s against 4.96 s without. Dropped.
- The command takes the files largest first (their lines still come out
  in the order of the inputs), so that a big file does not start last: the
  56 Layer I and II streams from samples.ffmpeg.org, 8 threads, compress
  13.3 s -> 8.5 s, extract 6.9 s -> 4.5 s. The corpus (whose time is its
  6.5 MB file on one thread) does not move beyond the noise of other work.

More would change the format: fewer contexts for the commonest decisions
(four fewer cost 0.13 points on Layer III), cheaper hashes, or a file cut
into bands coded on their own (PRA's way), which costs a little of the
model's learning at each cut.

## The stream, version 7: bands

Version 7 codes what version 6 does, in bands: a file is cut, at a
segment's start, into bands of 2 MiB or more (`BandBytes`), each coded
with a model and an arithmetic coder of its own, so that the bands of a
file are coded and decoded at once on as many threads. The cut depends on
the file alone: the stream is the same whatever the threads (`test_codec`
checks it with bands of 4 KB, and decoding on 1 and on 4 threads).

```
version     1 B      7
length      varint   the original's length
bands       varint   how many
            then, for each: where it starts in the file (from the band
            before; the first at 0), varint; its bytes' length, varint
            then their bytes, one band after the other
```

A run of Layer III frames ends at a band's end: the next band starts its
own slot stream, and the frames at its start whose main data the bit
reservoir puts in the band before are not mapped, their slots coded as
filler in the band that holds them. No band reads or writes a byte of
another's (the bytes before a band are not even a context: another thread
may not have decoded them yet), and each band is decoded from a copy of
its own bytes, so that what its coder reads past its end is zeros, as it
was for the encoder. The encoder only reads the file: the bands share it.

A file of one band is verified as before, on a second thread as it is
written; one of several is coded on up to `-th` threads, then decoded on as
many and compared.

Measured on 01/11/2026 (clang 19; the machine had other work running, a
load of 14 to 74):

| | version 6 | version 7 |
|---|---|---|
| the corpus's Layer III files | 84.07% | 84.12% |
| Layer II from samples.ffmpeg.org | 72.13% | 72.17% |
| a 6.5 MB MP3 (4 bands), compress on 1 / 2 / 4 threads | 12.1 / 6.1 s | 12.1 / 6.6 / 3.6 s |
| the same, extract on 1 / 2 / 4 threads | 4.7 s | 5.2 / 3.0 / 1.6 s |

With more files than threads each file gets one thread, as before, and
the bands of a file are coded one after the other.

Tried and dropped (01/11/2026): the command taking the files of two bands
or more one after another, each on every thread, before the others. On the
corpus, alternating rounds with the version without it at a low load:
compress 19.6 s against 19.4 to 20.0, extract 7.4 to 8.1 s against 5.7 s.
A file of 3 or 4 bands keeps 3 or 4 of 8 threads busy, where all the
files at once kept all 8. Doing better needs one pool of bands for every
file, across the command, packing and the codec.

## The stream, version 8: album covers through PJA (`pas/pmpaid3.pas`)

An ID3v2 tag keeps a picture in an APIC frame (v2.3, v2.4) or a PIC frame
(v2.2). `pmpaid3` finds those whose bytes are a JPEG (by their first
bytes: the MIME type may say `image/jpg`, or `JPG` in v2.2), past an
extended header, a frame's group byte and data length, with the
unsynchronisation of the tag (v2.2, v2.3) or of the frame (v2.4) undone,
and says where their raw bytes are in the file. Unsynchronisation is done
again in one of two ways (a 0 after each FF before a byte of E0 or more,
or a 0; or after each FF); a picture is kept only if one of them gives the
file's very bytes. Compressed and encrypted frames are left alone.

Version 8 codes an ID3v2 tag as its parts in order: how many pictures;
for each, the bytes before it (as before), its raw length, the way, and
the stream of the vendored PJA 0.6.2 (`vendor/pja`: `pjacodec.Compress`
with its version 7 model, verified; its length, then its bytes at even
odds, being compressed already); then the bytes after the last one. A
picture PJA does not take, or does not make smaller, stays bytes, as
everything else in the tag does (PNG and other pictures, text, padding).

PNG covers waited for a release of PPA with a stream that no longer
changes (its author's advice): version 12 has them, below.

What covers are, measured on 01/11/2026: the local corpus has none. Of
300 MP3 files taken from archive.org (an original file of each of 300
items of its netlabels, open-source audio, LibriVox and music
collections, the first MB of each), 276 have an ID3v2 tag and 62 a
picture: 56 JPEG (about 185 KB each), 6 PNG (about 390 KB), nothing else;
14 say `image/jpg`; 4 tags are unsynchronised. `tests/covers` holds each
way a tag can keep one, made by `scripts/mksamples.py`.

| set | files | size | version 7 (0.1.0) | version 8 |
|---|---|---|---|---|
| the 296 archive.org files PMPA takes (their first MB) | 296 | 299.4 MB | 81.31% | 80.38% |
| of them, the 53 whose JPEG cover PJA took | 53 | 54.8 MB | 84.82% | 79.84% |

Only their first MB was taken, where a cover weighs more than in a whole
file: in a 5 to 10 MB MP3, a 200 KB cover is 2 to 4% of it, and PJA takes
about a quarter off it.

Against packMP3 3.0f, which recompresses JPEG covers too (with packJPG),
on the 55 of those files whose cover is a JPEG (`packMP3 a -p`, covers on;
it fails on 4 of them, cut at 1 MB, which count at their own size):
packMP3 82.49%, PMPA 0.1.0 84.51%, PMPA 0.2.0 (version 8) 79.60%; on the 51
packMP3 takes, 81.37%, 84.48% and 79.38%.

## The stream, version 9: PJA 0.9.8 (11/11/2026)

Version 9 is version 8's layout, word for word: only who wrote the
pictures' PJA streams changes. PMPA 0.4.0 vendors PJA 0.9.8 in place of
0.6.3, for its fixes and for `pjamodel.SetSimd`, which lets `pmpa --cpu`
reach the covers' model (`plain`, `sse41`, `avx2`).

On the 55 real covers of the set above, 0.9.8 writes the very bytes 0.6.3
did (79.60%, the same `.pmpa` files). But on one of `tests/covers`, a JPEG
cut short (`v23_jpeg_cut_short.mp3`), 0.9.8 writes a stream PJA 0.6.3 cannot
read (25,939 -> 23,410 B): a PMPA 0.3 would have taken it for a damaged
stream. Hence a new version number, so that a release before 0.4.0
refuses a version 9 stream as a later version (`FutureVersion`), never
as damage. Version 8 streams, as 0.2 and 0.3 wrote them, are read as they
were: PJA 0.9.8 reads 0.6.x's streams (`pmpa selftest` extracts a version 8
`.pmpa` written by 0.3.x, `pas/tests/selftest_v8.pmpa`).

PMPA 0.5.1 vendors PJA 0.9.9 (its BLAKE3 from B3's pBLAKE3, the same
hash): on the 55 covers and the 53 samples of `tests/`, the very `.pmpa`
files 0.5.0 wrote with PJA 0.9.8. Still version 9.

## The stream, version 10: Layer III's values first (`pas/pmpag10.c`)

[balrogg](https://github.com/iczelia/balrogg) (GPL-3; PMPA takes ideas
from it, never code) showed on 11/12/2026 that MP3 recompresses better when
a granule's values come before what the side information says about them.
Version 10 does that, in C, with direct-indexed contexts in place of hashed
ones. Everything else (Layer I and II, the covers, the container) is
version 9's.

A modelled Layer III granule:

1. **The extent.** `nz1` (the values up to the last one above 1), then
   `nz - nz1`, each a 10-bit tree mixing three tables: by the class and the
   channel's last one (in 32nds), by the channel and a reference (for
   `nz1`, channel 0's this granule when this is channel 1, else this
   channel's last `nz`; for the rest, `nz1`), and hashed by the exact last
   value.
2. **The values below `nz`.** Each line: zero or not; its bit length as
   "at least 2^l", one decision a length; the bits below the top one, the
   first three of each length with their own decisions; the sign. Every
   decision mixes 13 counters, with the decision last in each table so that
   a line's decisions share cache lines:
   the prediction from the granule before, scaled by the change of the
   quantization step (`(|x|^(4/3) 2^(d/4))^(3/4)`, in 256ths of a log2, by
   tables), with its neighbours; the two lines before; channel 0's value at
   this channel's step; the value two granules back, scaled the same way;
   sums of the 6 lines before and of the granule before's 9 around; how far
   the end of the region (`nz1`, or `nz` in the count1 part) is; the step
   above the granule's smallest; the line. Three mixers of 16-bit weights
   (by the prediction, by the class and the sums, by the line and the
   sums), averaged, then two APMs (by the class and the neighbours, by the
   prediction and the line). The weights train in SSE2 where there is SSE2,
   in C elsewhere: the same numbers. The signs mix 8 counters (the other
   channel's, the granule before's, the neighbours', and whether the last
   two signs agreed with the other channel's and with the granule
   before's).
3. **The side information the values give.** `big_values` (at least half
   of `nz1`, rounded up: a flag for that, else a tree), the count1
   quadruples (at least what reaches `nz`), `region0` and `region1`, each
   region's table in the context of the table that codes its values in the
   fewest bits (the encoder's in 96% of regions), the count1 table in the
   context of the shorter one.

A granule that is not modelled codes those fields as version 9 does.

The rest of a Layer III frame:

- **main_data_begin** as how far before the end of the last main data the
  frame's starts: 0 when nothing is between them.
- **The filler** between one frame's main data and the next (LAME writes
  its name and one byte again and again, from any bit) by its own model:
  where in the filler the bit is, the bits before it, the last filler's bit
  at the same place. On a file of 365 KB of filler, 26 KB became 0.4 KB.
- **Global gain**: channel 1's in the context of channel 0's, moved as it
  was from it the granule before.
- **Scalefactors**: also in the context of the scalefactor that keeps the
  band's last step, of the change of global gain, of the one sent before
  moved as the granule before's moved between the two bands, and of the
  band's two granules back.
- **Bytes that are not MPEG audio** (between frames, tags PMPA does not
  model): orders 0 to 4 mixed, in place of order 1.

On the 11 Layer III files of the speed set (one thread, every file back
byte for byte): 84.12% with 0.5.2, 81.11% with version 10 (balrogg 1.7.4:
82.60% at `-8`, 81.63% at `-20`). On 55 MP3s with covers 79.60% -> 76.63%
(balrogg -20: 81.98%); on the mixed corpus 82.81% -> 80.49%. Layer II does
not change (71.66%).

It is slower: on the Layer III set, on one thread, 77 s to compress and
35 s to extract, where 0.5.2 takes 44 s and 21 s (balrogg -20: 22 s and
23 s).

## The stream, version 11: a lighter value model (17/12/2026)

Version 10's model of a Layer III line is time: every decision mixed 13
counters, three sets of weights and two APMs, some 160 million decisions on
the Layer III set, each done twice when compressing (once to code, once to
check). Taking the counters out one at a time on that set (version 10:
81.066%) showed six that were worth little, each by the points it cost
when left out: 0, the class, the prediction and the two lines before
(+0.002); 1, the prediction, channel 0's value and the line before
(+0.011); 2, the class, the line's place and the line before (+0.008); 3,
the granule before's value at this step, its next two lines and the lines
before (+0.008); 6, the prediction, the line before and channel 0's value
(+0.018); 11, how far the region's end is, and the prediction (+0.006).
The ones that matter are 7, the class and the line (+0.30), and 8,
channel 0's value at this channel's step, and the prediction (+0.16).

Version 11 is version 10 with two changes, and nothing else:

1. A line's decisions mix 7 counters: version 10's 4, 5, 7, 8, 9, 10 and
   12. The weights, the mixers and the APMs are version 10's.
2. The mantissa of a value of 16 and more (every bit below its top one:
   the decisions from `D_M5A` on) is coded by one counter alone, counter
   0's own places for those decisions, with no mixing: those bits are close
   to a coin. Values below 16 keep the full mix for theirs.

`gran_t.lite` (`pas/pmpag10.c`; the field version 10 left as padding)
picks the model, so one build reads both; `g_mixv` is inlined into each caller, so that the
7-counter mix is compiled for 7.

On the speed set, one thread, every file back byte for byte (the same
machine, the same run):

| | version 10 | version 11 |
|---|---|---|
| Layer III set (11 files, 24.2 MB) | 81.11% | 81.18% |
| MP3 with covers (55, 56.9 MB) | 76.63% | 76.74% |
| the corpus's MPEG audio (24, 31.4 MB) | 80.49% | 80.54% |
| Layer II and I (56, 43.9 MB) | 71.66% | 71.66% |
| Layer III set, compress | 58.7 s | 51.5 s |
| Layer III set, extract | 27.1 s | 23.8 s |

About 12% faster for 0.07 points. Tried and left out: the signs by one or
two counters with no mixer (14% faster than version 10 together with the
rest, but +0.45 points: it would have taken most of the lead over balrogg
on Layer III), and all the mantissa bits by one counter (+0.26). Reading a
version 10 stream is as fast as before (21.2 s on the set, both builds).

## The stream, version 12: PNG covers through PPA (19/12/2026)

Version 11 kept a PNG picture as bytes: PNG covers waited for a PPA whose
streams no longer change, and PPA froze its formats in its 0.9.0. Of the
276 MP3 with an ID3v2 tag in the covers' measurement set, 62 hold a
picture: 56 JPEG, about 185 KB each, and 6 PNG, about 390 KB each (5 of
them whole within the first MB the set keeps). The PNGs are few, but each weighs
twice a JPEG, and a PNG is compressed already: as bytes it stays about as
it is.

Version 12 is version 11 with one change: `pmpaid3` finds a picture whose
bytes start with PNG's signature (`89 50 4E 47 0D 0A 1A 0A`) as it finds a
JPEG, and the tag codes each picture's kind (`F_PICKIND`, one bit:
`PIC_JPEG` or `PIC_PNG`) after its mode. A PNG's bytes (from the
signature to the frame's end, unsynchronisation undone) go to the vendored
PPA (`vendor/ppa`: `ppacodec.Compress` with its defaults and stream
version 7 at most, what PPA 0.9.1's `ppa a` does, verified; `ppacodec.Decompress`, capped at the raw length); its
stream is kept as a JPEG's PJA stream is, its length and then its bytes at
even odds. A PNG PPA does not take, or does not make smaller, stays bytes.

PPA brings its own PJA (0.9.18 then; two do not fit in one program), so the
JPEG pictures go through it too: it writes, for the covers of the set, the
streams 0.9.9 wrote, and it reads every stream earlier PMPA releases hold.

The five PNG covers of the set, alone: 2,339,705 B as PNG, 1,529,976 B as
PPA streams (65.4%). The covers' set (the first MB of 296 MP3 PMPA takes),
0.8.2 against this build: 231,996,534 B against 231,184,664 B; the five
files with a PNG cover 4,648,236 B against 3,836,362 B (−17.5%); the files
with a JPEG cover ±1 B (the kind's bit); every file back byte for byte,
and every 0.8.2 `.pmpa` read. Time stays about the same (PPA's work
takes the place of modelling the PNG as bytes: the file with a 1 MB cover
2.0 s both ways), but PPA's memory comes with it: that file 174 MB at its
peak against 28 MB (on one thread; a small PNG may take as much, while PPA
looks for its deflate's parameters).
