/* libpmpa or the zpaq-std plugin with little memory left, on Windows: a call
   may fail, with its error, but never end the host's process, damage its
   heap, hang or give wrong bytes, and the next call, with memory again,
   works (the vendored pjareserve.pas; check_low_memory.py is Linux's).

       low_memory_win <pmpa.dll> <file> <threads> <from KB> <to KB> <step KB>

   The file is compressed and decompressed once for each limit, in a process
   of its own that puts itself in a job object: it may commit so many KB more
   than it has. After the call, HeapValidate on the process heap, which is
   the library's too; then the same call without the limit. Up to 0.9.24
   some of these ended in a damaged heap. Writes <file>.st (the stream).
   Built with MinGW: gcc -O1 -static low_memory_win.c -lpsapi */
#define _WIN32_WINNT 0x0601
#define PSAPI_VERSION 1
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { OK, FAILED = 10, HEAP = 80, WRONG, AFTER, HANG, BROKEN = 90, PAR = 4 };

typedef struct {
  int abi; const char *name, *library; int min_level, max_level;
  size_t (*bound)(size_t, int);
  long long (*compress)(const void *, size_t, void *, size_t, int);
  long long (*decompress)(const void *, size_t, void *, size_t, int);
  void *query, *data;
} codec;

static int (*pmpa_compress)(const void *, size_t, void **, size_t *, int);
static int (*pmpa_decompress)(const void *, size_t, void **, size_t *, size_t, int);
static void (*pmpa_free)(void *);
static const codec *codec1;                    /* the plugin's, or NULL: libpmpa */
static int threads, filter;              /* filter: 7-Zip's side, threads given as -n */
typedef int (*filter_fn)(ptrdiff_t (*)(void *, void *, size_t), void *, int (*)(void *, const void *, size_t), void *, int);
static filter_fn fenc, fdec;
static unsigned char *in, *st, *room;
static size_t inSize, stSize, roomSize;

static unsigned char *whole(const char *name, size_t *size) {
  FILE *f = fopen(name, "rb");
  if (!f) { fprintf(stderr, "%s: not opened\n", name); exit(BROKEN); }
  fseek(f, 0, SEEK_END); *size = ftell(f); rewind(f);
  unsigned char *b = malloc(*size + 1);
  if (!b || fread(b, 1, *size, f) != *size) exit(BROKEN);
  fclose(f);
  return b;
}

static void load(const char *dll) {
  HMODULE h = LoadLibraryA(dll);
  if (!h) { fprintf(stderr, "%s: not loaded, error %lu\n", dll, GetLastError()); exit(BROKEN); }
  const codec *(*list)(int) = (void *)GetProcAddress(h, "zpaqstd_codecs_v1");
  if (list) {
    void (*set)(int) = (void *)GetProcAddress(h, "zpaqstd_threads_v1");
    set(threads);
    for (int i = 0; (codec1 = list(i)) && strcmp(codec1->name, "pmpa1"); i++) {}
    if (!codec1) exit(BROKEN);
  } else {
    pmpa_compress = (void *)GetProcAddress(h, "pmpa_compress");
    pmpa_decompress = (void *)GetProcAddress(h, "pmpa_decompress");
    pmpa_free = (void *)GetProcAddress(h, "pmpa_free");
    fenc = (void *)GetProcAddress(h, "pmpa_filter_encode");
    fdec = (void *)GetProcAddress(h, "pmpa_filter_decode");
    if (!pmpa_compress || !pmpa_decompress || !pmpa_free) exit(BROKEN);
  }
}

typedef struct { const unsigned char *p; size_t n; } from_t;
typedef struct { size_t n; } to_t;
static ptrdiff_t rd(void *c, void *b, size_t n) {
  from_t *f = c; if (n > f->n) n = f->n;
  memcpy(b, f->p, n); f->p += n; f->n -= n; return n;
}
static int wr(void *c, const void *b, size_t n) {
  to_t *t = c; if (n > roomSize - t->n) return 1;
  memcpy(room + t->n, b, n); t->n += n; return 0;
}
static int run_filter(int back, const void *p, size_t n, void **out, size_t *size) {
  from_t f = { p, n }; to_t t = { 0 };
  int r = (back ? fdec : fenc)(rd, &f, wr, &t, threads);
  *out = room; *size = t.n; return r;
}

/* 0, or the library's error; a libpmpa buffer is the caller's to free */
static int call(int back, void **out, size_t *size) {
  if (filter) return run_filter(back, back ? st : in, back ? stSize : inSize, out, size);
  if (!codec1) return back ? pmpa_decompress(st, stSize, out, size, 0, threads)
                         : pmpa_compress(in, inSize, out, size, threads);
  long long r = back ? codec1->decompress(st, stSize, room, inSize, codec1->max_level)
                     : codec1->compress(in, inSize, room, roomSize, codec1->max_level);
  *out = room; *size = r < 0 ? 0 : (size_t)r;
  return r < 0 ? (int)-r : 0;
}

static int right(int back, const void *out, size_t size) {
  if (!back && (size != stSize || memcmp(out, st, size))) {
    /* short of memory the filter leaves frames, and a cover stays, as they
       are: another stream, and it has to give the file back */
    unsigned char *c = malloc(size + 1), *keep = st; size_t kept = stSize, n = 0;
    void *o = NULL;
    memcpy(c, out, size); st = c; stSize = size;
    int r = call(1, &o, &n), ok = !r && n == inSize && !memcmp(o, in, n);
    if (!r && !codec1 && !filter) pmpa_free(o);
    st = keep; stSize = kept; free(c);
    return ok;
  }
  return back ? size == inSize && !memcmp(out, in, size) : size == stSize && !memcmp(out, st, size);
}

/* room for kb more than the process has now; below 0, no limit */
static void limit(HANDLE job, long kb) {
  static JOBOBJECT_EXTENDED_LIMIT_INFORMATION l;
  l.BasicLimitInformation.LimitFlags = kb < 0 ? 0 : JOB_OBJECT_LIMIT_PROCESS_MEMORY;
  if (kb >= 0) {
    PROCESS_MEMORY_COUNTERS m;
    GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m);
    l.ProcessMemoryLimit = m.PagefileUsage + (size_t)kb * 1024;
  }
  if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &l, sizeof l)) ExitProcess(BROKEN);
}

static int child(const char *dll, int back, long kb) {
  void *out = NULL; size_t size = 0;
  HANDLE job = CreateJobObjectA(NULL, NULL);
  if (!AssignProcessToJobObject(job, GetCurrentProcess())) return BROKEN;
  load(dll);
  limit(job, kb);
  int r = call(back, &out, &size);
  limit(job, -1);
  int code = r ? FAILED + (r < 50 ? r : 50) : right(back, out, size) ? OK : WRONG;
  if (!r && !codec1 && !filter) pmpa_free(out);
  if (!HeapValidate(GetProcessHeap(), 0, NULL)) return HEAP;
  if (code != WRONG && (call(back, &out, &size) || !right(back, out, size))) return AFTER;
  return code;
}

int main(int argc, char **argv) {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
  if (argc < 7) { fprintf(stderr, "low_memory_win <pmpa.dll> <file> <threads> <from KB> <to KB> <step KB>\n"); return 2; }
  const char *dll = argv[1], *file = argv[2];
  char name[600]; void *out = NULL; size_t size = 0;
  threads = atoi(argv[3]);
  if (threads < 0) { filter = 1; threads = -threads; }
  snprintf(name, sizeof name, "%s.st", file);
  in = whole(file, &inSize);
  roomSize = 2 * inSize + 65536; room = malloc(roomSize); memset(room, 1, roomSize);
  if (argc > 7) {
    st = whole(name, &stSize);
    /* not exit: what the library does at the end is not the test */
    TerminateProcess(GetCurrentProcess(), child(dll, atoi(argv[7]), atol(argv[4])));
  }
  load(dll);
  if (call(0, &out, &size)) { printf("FAIL: %s is not taken\n", file); return 1; }
  FILE *f = fopen(name, "wb");
  if (!f || fwrite(out, 1, size, f) != size || fclose(f)) return BROKEN;

  long from = atol(argv[4]), to = atol(argv[5]), step = atol(argv[6]);
  int calls = 0, fitted = 0, bad = 0;
  for (int back = 0; back < 2; back++) {
    int calls0 = calls, fitted0 = fitted;
    for (long kb = from; kb <= to;) {
      PROCESS_INFORMATION p[PAR]; long at[PAR]; int n = 0;
      for (; n < PAR && kb <= to; n++, kb += step) {
        char line[2000]; STARTUPINFOA si = { sizeof si };
        snprintf(line, sizeof line, "\"%s\" \"%s\" \"%s\" %d %ld 0 0 %d", argv[0], dll, file, filter ? -threads : threads, kb, back);
        at[n] = kb;
        /* out of a job this process may be in: before Windows 8 a process has one */
        if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, CREATE_BREAKAWAY_FROM_JOB, NULL, NULL, &si, &p[n]) &&
            !CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &p[n])) {
          printf("FAIL: no process, error %lu\n", GetLastError()); return 1;
        }
      }
      for (int i = 0; i < n; i++) {
        DWORD code; double cpu = 0;
        if (WaitForSingleObject(p[i].hProcess, 60000)) {
          FILETIME a, b, k, u;
          GetProcessTimes(p[i].hProcess, &a, &b, &k, &u);
          cpu = (k.dwLowDateTime + (double)u.dwLowDateTime) / 1e7;
          TerminateProcess(p[i].hProcess, HANG);
          WaitForSingleObject(p[i].hProcess, 5000);
        }
        GetExitCodeProcess(p[i].hProcess, &code);
        CloseHandle(p[i].hProcess); CloseHandle(p[i].hThread);
        calls++;
        if (code == OK) { fitted++; continue; }
        if (code > FAILED && code < HEAP) continue;
        bad++;
        printf("FAIL: %s, %s, %d threads, %ld KB left: ", file, back ? "decompress" : "compress", threads, at[i]);
        if (code == HEAP) printf("the heap is damaged\n");
        else if (code == WRONG) printf("wrong bytes\n");
        else if (code == AFTER) printf("the next call, with memory, fails\n");
        else if (code == HANG) printf("not done in 60 s (%.1f s of processor)\n", cpu);
        else printf("the process ended with %lx\n", code);
      }
    }
    if (fitted == fitted0 || fitted - fitted0 == calls - calls0) {
      bad++;
      printf("FAIL: %s, %s, %d threads: %d of %d had enough memory: the limits test nothing\n",
             file, back ? "decompress" : "compress", threads, fitted - fitted0, calls - calls0);
    }
  }
  printf("low memory, %s: %s, %d threads: %d calls, %d had enough, %d failures\n",
         codec1 ? "plugin" : filter ? "filter" : "libpmpa", file, threads, calls, fitted, bad);
  return bad > 0;
}
