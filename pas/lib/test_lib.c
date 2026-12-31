/* libpmpa's test, in C against pmpa.h, the way an archiver uses it (from
   PPA's pas/lib/test_lib.c, itself PJA's):

     test_lib FILE...

   Each file through pmpa_compress and pmpa_decompress (a file PMPA does
   not take, or does not make smaller, must say so, and nothing else may
   fail), the same bytes on 1 and 2 threads; a damaged .pmpa refused. What a
   newer PMPA would write (a .pmpa, a codec stream, a filter version or
   record) must give PMPA_E_VERSION. Several threads compressing at once must give
   the same bytes, and many short-lived threads must not run out of memory
   (the codec's per-thread models handed back). Then every file put
   together into one stream with bytes around them (and false frame syncs),
   through the filter in read sizes of 1 byte to 1 MiB, and back: the same
   bytes, every time. A damaged filter stream must give an error or other
   bytes, never a crash. Prints a line per check that fails and "N checks,
   M failures" at the end. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "pmpa.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

static int checks, failures;
static void check(int ok, const char *what, const char *name) {
  checks++;
  if (!ok) { failures++; printf("  FAIL  %s %s\n", what, name); }
}

typedef struct { const unsigned char *d; size_t n, p, step; } src_t;
typedef struct { unsigned char *d; size_t n, cap; } dst_t;

static ptrdiff_t rd(void *ctx, void *buf, size_t size) {
  src_t *s = ctx;
  size_t k = s->n - s->p;
  if (k > size) k = size;
  if (k > s->step) k = s->step;
  memcpy(buf, s->d + s->p, k);
  s->p += k;
  return (ptrdiff_t)k;
}
static int wr(void *ctx, const void *buf, size_t size) {
  dst_t *d = ctx;
  if (d->n + size > d->cap) {
    d->cap = (d->n + size) * 2 + 4096;
    d->d = realloc(d->d, d->cap);
    if (!d->d) return -1;
  }
  memcpy(d->d + d->n, buf, size);
  d->n += size;
  return 0;
}

static unsigned char *slurp(const char *name, size_t *n) {
  FILE *f = fopen(name, "rb");
  if (!f) return 0;
  fseek(f, 0, SEEK_END);
  long k = ftell(f);
  fseek(f, 0, SEEK_SET);
  unsigned char *d = malloc(k > 0 ? (size_t)k : 1);
  *n = fread(d, 1, (size_t)k, f);
  fclose(f);
  return d;
}

/* a filter stream through the decoder: its result */
static int filter_result(const unsigned char *a, size_t an) {
  src_t ia = {a, an, 0, 4096};
  dst_t o = {0};
  int r = pmpa_filter_decode(rd, &ia, wr, &o, 1);
  free(o.d);
  return r;
}

/* what a newer PMPA wrote: PMPA_E_VERSION, never PMPA_E_DATA nor a crash.
   pmpa is a .pmpa, not stored, with no extension (pmpa_compress's): its
   codec stream from byte 37 */
static void versions(const unsigned char *pmpa, size_t pn) {
  unsigned char *p = malloc(pn);
  void *back = 0;
  size_t bn = 0;
  int bad = 0;
  memcpy(p, pmpa, pn);
  p[4] = 2;
  check(pmpa_decompress(p, pn, &back, &bn, 0, 1) == PMPA_E_VERSION, "a .pmpa of format version 2: PMPA_E_VERSION", "");
  pmpa_free(back); back = 0;
  memcpy(p, pmpa, pn);
  for (int v = 13; v < 256; v++) {
    p[37] = (unsigned char)v;
    bad += pmpa_decompress(p, pn, &back, &bn, 0, 1) != PMPA_E_VERSION;
    pmpa_free(back); back = 0;
  }
  check(bad == 0, "codec stream versions 13 to 255 in a .pmpa: PMPA_E_VERSION", "");
  p[37] = 0;
  check(pmpa_decompress(p, pn, &back, &bn, 0, 1) == PMPA_E_DATA, "codec stream version 0: PMPA_E_DATA", "");
  pmpa_free(back);
  free(p);
  static const unsigned char f2[] = {'P', 'M', 'P', 'F', 2, 0xFF}, f1end[] = {'P', 'M', 'P', 'F', 1, 0xFF},
    f1cut[] = {'P', 'M', 'P', 'F', 1};
  check(filter_result(f2, sizeof f2) == PMPA_E_VERSION, "filter version 2: PMPA_E_VERSION", "");
  check(filter_result(f1end, sizeof f1end) == PMPA_OK, "filter version 1, empty", "");
  check(filter_result(f1cut, sizeof f1cut) == PMPA_E_DATA, "filter version 1 cut short: PMPA_E_DATA", "");
  bad = 0;
  for (int t = 0x03; t < 0xFF; t++) {
    /* a raw record first, then the unknown one */
    unsigned char s1[] = {'P', 'M', 'P', 'F', 1, 0x00, 0x01, 'x', (unsigned char)t, 0x01, 0x01, 0xFF};
    bad += filter_result(s1, sizeof s1) != PMPA_E_VERSION;
  }
  check(bad == 0, "filter records 03 to FE: PMPA_E_VERSION", "");
  bad = 0;
  for (int v = 13; v < 256; v++) {
    /* a run of 100 bytes whose codec stream (10 bytes) is version v */
    unsigned char s1[] = {'P', 'M', 'P', 'F', 1, 0x01, 100, 10, (unsigned char)v, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF};
    bad += filter_result(s1, sizeof s1) != PMPA_E_VERSION;
  }
  check(bad == 0, "a filter record whose codec stream is version 13 to 255: PMPA_E_VERSION", "");
  printf("what a newer PMPA wrote: PMPA_E_VERSION (.pmpa, codec stream, filter version and records)\n");
}

/* raw bytes longer than 256 KiB go out in one record 02 of up to 64 MiB,
   so that the next filter of a chain gets them uncut; up to 256 KiB, in a
   record 00 as 0.6 wrote them */
static void long_raw(void) {
  size_t n = (64u << 20) + 300000;
  unsigned char *d = malloc(n);
  uint32_t x = 12345;
  for (size_t k = 0; k < n; k++) { x = x * 1103515245u + 12345u; d[k] = (unsigned char)((x >> 16) & 0x7F); }
  src_t in = {d, n, 0, 1 << 20};
  dst_t e = {0}, b = {0};
  int r = pmpa_filter_encode(rd, &in, wr, &e, 1);
  /* "PMPF" 01, 02, 64 MiB as LEB128 (80 80 80 20), the bytes; then 02 300000 */
  static const unsigned char head[] = {'P', 'M', 'P', 'F', 1, 0x02, 0x80, 0x80, 0x80, 0x20};
  size_t second = sizeof head + (64u << 20);
  check(r == PMPA_OK && e.n > second + 1 && memcmp(e.d, head, sizeof head) == 0 && e.d[second] == 0x02,
        "filter: 64 MiB and 300000 raw bytes in two records 02", "");
  src_t in2 = {e.d, e.n, 0, 4096};
  r = pmpa_filter_decode(rd, &in2, wr, &b, 1);
  check(r == PMPA_OK && b.n == n && memcmp(b.d, d, n) == 0, "filter: records 02 back", "");
  free(e.d); free(b.d);
  /* 1000 raw bytes: a record 00, as 0.6 */
  src_t in3 = {d, 1000, 0, 1 << 20};
  dst_t e3 = {0};
  r = pmpa_filter_encode(rd, &in3, wr, &e3, 1);
  check(r == PMPA_OK && e3.n == 5 + 1 + 2 + 1000 + 1 && e3.d[5] == 0x00, "filter: 1000 raw bytes in a record 00", "");
  free(e3.d);
  free(d);
  static const unsigned char ok02[] = {'P', 'M', 'P', 'F', 1, 0x02, 0x01, 'x', 0xFF},
    big02[] = {'P', 'M', 'P', 'F', 1, 0x02, 0x81, 0x80, 0x80, 0x20, 'x', 0xFF},
    zero02[] = {'P', 'M', 'P', 'F', 1, 0x02, 0x00, 0xFF};
  check(filter_result(ok02, sizeof ok02) == PMPA_OK, "filter record 02 of 1 byte", "");
  check(filter_result(big02, sizeof big02) == PMPA_E_DATA, "filter record 02 past 64 MiB: PMPA_E_DATA", "");
  check(filter_result(zero02, sizeof zero02) == PMPA_E_DATA, "filter record 02 of 0 bytes: PMPA_E_DATA", "");
  printf("raw bytes past 256 KiB: records 02 of up to 64 MiB\n");
}

/* ---------- threads ---------- */

typedef struct { const unsigned char *d; size_t n; void *out; size_t on; int r; } work_t;

#ifdef _WIN32
static DWORD WINAPI worker(LPVOID arg) {
  work_t *w = arg;
  w->r = pmpa_compress(w->d, w->n, &w->out, &w->on, 1);
  return 0;
}
static void run_threads(work_t *w, int n) {
  HANDLE h[16];
  for (int k = 0; k < n; k++) h[k] = CreateThread(NULL, 0, worker, &w[k], 0, NULL);
  for (int k = 0; k < n; k++) { WaitForSingleObject(h[k], INFINITE); CloseHandle(h[k]); }
}
#else
static void *worker(void *arg) {
  work_t *w = arg;
  w->r = pmpa_compress(w->d, w->n, &w->out, &w->on, 1);
  return 0;
}
static void run_threads(work_t *w, int n) {
  pthread_t t[16];
  for (int k = 0; k < n; k++) pthread_create(&t[k], NULL, worker, &w[k]);
  for (int k = 0; k < n; k++) pthread_join(t[k], NULL);
}
#endif

/* the same file from 4 threads at once, 3 rounds, then 40 threads one after
   another (each its own models, given back when it returns): the same
   bytes as on the main thread, every time */
static void threads_test(const unsigned char *d, size_t n, const void *want, size_t wn, const char *name) {
  work_t w[16];
  int bad = 0;
  for (int round = 0; round < 3; round++) {
    for (int k = 0; k < 4; k++) { w[k].d = d; w[k].n = n; w[k].out = 0; w[k].on = 0; w[k].r = -1; }
    run_threads(w, 4);
    for (int k = 0; k < 4; k++) {
      bad += w[k].r != PMPA_OK || w[k].on != wn || memcmp(w[k].out, want, wn) != 0;
      pmpa_free(w[k].out);
    }
  }
  check(bad == 0, "4 threads at once: the same bytes", name);
  bad = 0;
  for (int k = 0; k < 40; k++) {
    w[0].d = d; w[0].n = n; w[0].out = 0; w[0].on = 0; w[0].r = -1;
    run_threads(w, 1);
    bad += w[0].r != PMPA_OK || w[0].on != wn || memcmp(w[0].out, want, wn) != 0;
    pmpa_free(w[0].out);
  }
  check(bad == 0, "40 short-lived threads: the same bytes", name);
  printf("threads (%s): 4 at once, 3 rounds, and 40 one after another: %s\n", name, bad ? "FAILED" : "the same bytes");
}

int main(int argc, char **argv) {
  setvbuf(stdout, NULL, _IONBF, 0);   /* every line out at once, even if a check hangs */
  printf("%s\n", pmpa_version());
  unsigned char *all = 0;
  size_t alln = 0, taken = 0, insum = 0, outsum = 0;
  unsigned seed = 1;
  int versioned = 0, threaded = 0;
  for (int a = 1; a < argc; a++) {
    size_t n;
    unsigned char *d = slurp(argv[a], &n);
    if (!d) { check(0, "read", argv[a]); continue; }
    void *p = 0, *back = 0;
    size_t pn = 0, bn = 0;
    int r = pmpa_compress(d, n, &p, &pn, 2);
    check(r == PMPA_OK || r == PMPA_E_NOT_TAKEN, "compress", argv[a]);
    if (r == PMPA_OK && !versioned && pn > 40 && !(((unsigned char *)p)[5] & 1)) {
      versions(p, pn);
      long_raw();
      versioned = 1;
    }
    if (r == PMPA_OK) {
      void *p2 = 0;                                /* again, on one thread */
      size_t pn2 = 0;
      check(pmpa_compress(d, n, &p2, &pn2, 1) == PMPA_OK && pn2 == pn && memcmp(p2, p, pn) == 0,
            "the same bytes on 1 thread", argv[a]);
      pmpa_free(p2);
      if (!threaded) { threads_test(d, n, p, pn, argv[a]); threaded = 1; }
      taken++; insum += n; outsum += pn;
      r = pmpa_decompress(p, pn, &back, &bn, 0, 2);
      check(r == PMPA_OK && bn == n && memcmp(back, d, n) == 0, "decompress", argv[a]);
      pmpa_free(back); back = 0;
      r = pmpa_decompress(p, pn, &back, &bn, n - 1, 1);
      check(r == PMPA_E_MEMORY, "decompress, max_size below the original: PMPA_E_MEMORY", argv[a]);
      pmpa_free(back);
      if (pn > 40) {                               /* one flipped byte: caught */
        ((unsigned char *)p)[pn / 2] ^= 0x55;
        back = 0;
        r = pmpa_decompress(p, pn, &back, &bn, 0, 1);
        check(r != PMPA_OK, "damaged .pmpa refused", argv[a]);
        pmpa_free(back);
      }
    }
    pmpa_free(p);
    /* the stream: some bytes, a false frame (a header alone), the file */
    size_t junk = (seed = seed * 1103515245u + 12345u) % 3000;
    all = realloc(all, alln + junk + n + 12);
    for (size_t k = 0; k < junk; k++) all[alln++] = (unsigned char)((seed >> (k % 24)) ^ k);
    static const unsigned char fake[12] = {0xFF, 0xFB, 0x90, 0x64, 0, 0, 0, 0, 'I', 'D', '3', 3};
    memcpy(all + alln, fake, sizeof fake); alln += sizeof fake;
    memcpy(all + alln, d, n); alln += n;
    free(d);
  }
  printf("%zu of %d files taken: %zu -> %zu bytes as .pmpa\n", taken, argc - 1, insum, outsum);
  check(versioned, "an MPEG file for the version checks", "");
  check(threaded, "an MPEG file for the thread checks", "");
  {                                                /* null pointers: an error, not a crash */
    static const unsigned char some[8] = {0xFF, 0xFB, 0x90, 0x64, 0, 0, 0, 0};
    void *p = 0;
    size_t pn = 0;
    check(pmpa_compress(some, 8, NULL, &pn, 1) == PMPA_E_ARG, "compress, null out", "");
    check(pmpa_compress(some, 8, &p, NULL, 1) == PMPA_E_ARG, "compress, null out_size", "");
    check(pmpa_decompress(some, 8, NULL, &pn, 0, 1) == PMPA_E_ARG, "decompress, null out", "");
    check(pmpa_decompress(some, 8, &p, NULL, 0, 1) == PMPA_E_ARG, "decompress, null out_size", "");
    check(pmpa_compress(NULL, 0, &p, &pn, 1) == PMPA_E_NOT_TAKEN, "compress, nothing: not taken", "");
    check(pmpa_compress(some, 8, &p, &pn, 1) == PMPA_E_NOT_TAKEN, "compress, a frame header alone: not taken", "");
    check(pmpa_filter_encode(NULL, NULL, NULL, NULL, 1) == PMPA_E_ARG, "filter, null functions", "");
    check(pmpa_filter_decode(NULL, NULL, NULL, NULL, 1) == PMPA_E_ARG, "filter decode, null functions", "");
  }
  static const size_t steps[] = {1 << 20, 4096, 1000, 7, 1};
  dst_t enc = {0};
  for (unsigned s = 0; s < sizeof steps / sizeof steps[0]; s++) {
    if (steps[s] < 1000 && alln > (8u << 20)) continue;   /* byte by byte only on small sets */
    src_t in = {all, alln, 0, steps[s]};
    dst_t e = {0}, b = {0};
    int r = pmpa_filter_encode(rd, &in, wr, &e, 4);
    check(r == PMPA_OK, "filter encode", "");
    src_t in2 = {e.d, e.n, 0, steps[s]};
    r = pmpa_filter_decode(rd, &in2, wr, &b, 4);
    check(r == PMPA_OK && b.n == alln && memcmp(b.d, all, alln) == 0, "filter round trip", "");
    if (s > 0) check(e.n == enc.n && memcmp(e.d, enc.d, e.n) == 0, "filter: the same stream whatever the reads", "");
    printf("filter, reads of %zu: %zu -> %zu bytes, %s\n", steps[s], alln, e.n,
           r == PMPA_OK && b.n == alln ? "back" : "NOT back");
    if (s == 0) enc = e; else free(e.d);
    free(b.d);
  }
  check(enc.n < alln, "filter: smaller", "");
  {   /* a file twice in a row, no tag between: since 0.9.1 its second copy
         starts a run of its own at its Xing/Info frame and gives the very
         stream of the first, which the archiver's compressor then finds */
    int found = 0;
    for (int a = 1; a < argc && !found; a++) {
      if (!strstr(argv[a], "l3_cbr128_44k_joint")) continue;
      size_t n = 0;
      unsigned char *d = slurp(argv[a], &n), *two = malloc(2 * n + 1);
      if (!d || !two) break;
      memcpy(two, d, n); memcpy(two + n, d, n);
      src_t i1 = {d, n, 0, 1 << 20}, i2 = {two, 2 * n, 0, 1 << 20};
      dst_t e1 = {0}, e2 = {0};
      int ok = pmpa_filter_encode(rd, &i1, wr, &e1, 1) == PMPA_OK && pmpa_filter_encode(rd, &i2, wr, &e2, 1) == PMPA_OK;
      /* the one file's records (past the magic, before the end) twice */
      size_t body = e1.n > 6 ? e1.n - 6 : 0;
      ok = ok && body > 0 && e2.n == 6 + 2 * body &&
           memcmp(e2.d + 5, e1.d + 5, body) == 0 && memcmp(e2.d + 5 + body, e1.d + 5, body) == 0;
      check(ok, "filter: a file twice in a row, the same records twice", argv[a]);
      found = 1;
      free(d); free(two); free(e1.d); free(e2.d);
    }
    check(found, "an MP3 with an Info frame for the copy check", "");
  }
  {   /* the same with no Info frame (since 0.9.6): the sample's frames after
         it, the first that uses no earlier data and then, again and again,
         those that do, past the 512 in a row the filter asks for */
    int found = 0;
    for (int a = 1; a < argc && !found; a++) {
      if (!strstr(argv[a], "l3_cbr128_44k_joint")) continue;
      size_t n = 0, i = 0, m = 0;
      unsigned char *d = slurp(argv[a], &n), *two = malloc(2 * 700 * 418);
      int frames = 0;
      if (!d || !two) break;
      while (frames < 600) {
        size_t len = i + 6 <= n ? 417 + ((d[i + 2] >> 1) & 1) : 0;
        if (!len || i + len > n) {
          if (!frames) break;
          i = 0;
          continue;
        }
        int back = d[i + 4] << 1 | d[i + 5] >> 7;
        if (i && (frames ? back > 0 : back == 0)) { memcpy(two + m, d + i, len); m += len; frames++; }
        i += len;
      }
      memcpy(two + m, two, m);
      src_t i1 = {two, m, 0, 1 << 20}, i2 = {two, 2 * m, 0, 1 << 20};
      dst_t e1 = {0}, e2 = {0};
      int ok = frames == 600 && pmpa_filter_encode(rd, &i1, wr, &e1, 1) == PMPA_OK &&
               pmpa_filter_encode(rd, &i2, wr, &e2, 1) == PMPA_OK;
      size_t body = e1.n > 6 ? e1.n - 6 : 0;
      ok = ok && body > 0 && e1.n < m && e2.n == 6 + 2 * body &&
           memcmp(e2.d + 5, e1.d + 5, body) == 0 && memcmp(e2.d + 5 + body, e1.d + 5, body) == 0;
      check(ok, "filter: a file with no Info frame twice in a row, the same records twice", argv[a]);
      found = 1;
      free(d); free(two); free(e1.d); free(e2.d);
    }
    check(found, "an MP3 for the copy check with no Info frame", "");
  }
  /* the same stream on one thread: the same bytes */
  {
    src_t in = {all, alln, 0, 1 << 20};
    dst_t e = {0};
    check(pmpa_filter_encode(rd, &in, wr, &e, 1) == PMPA_OK && e.n == enc.n && memcmp(e.d, enc.d, e.n) == 0,
          "filter: the same stream on 1 thread", "");
    free(e.d);
  }
  /* damaged filter streams: about 300 bytes spread over the stream
     flipped, one at a time, and cut short at a few places */
  int bad = 0, same = 0;
  for (size_t k = 0; k < enc.n; k += enc.n / 300 + 1) {
    enc.d[k] ^= 0x41;
    src_t in = {enc.d, enc.n, 0, 1 << 20};
    dst_t b = {0};
    int r = pmpa_filter_decode(rd, &in, wr, &b, 1);
    if (r != PMPA_OK) bad++;
    else same += b.n == alln && memcmp(b.d, all, alln) == 0;
    free(b.d);
    enc.d[k] ^= 0x41;
  }
  for (size_t cut = 0; cut < enc.n; cut += enc.n / 7 + 1) {
    src_t in = {enc.d, cut, 0, 1 << 20};
    dst_t b = {0};
    check(pmpa_filter_decode(rd, &in, wr, &b, 1) != PMPA_OK, "cut filter stream refused", "");
    free(b.d);
  }
  printf("damaged filter streams: %d refused, %d decoded the same, the rest other bytes, no crash\n",
         bad, same);
  free(enc.d);
  free(all);
  printf("%d checks, %d failures\n", checks, failures);
  return failures != 0;
}
