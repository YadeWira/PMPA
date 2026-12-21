/* A ZPAQL interpreter, libzpaq's semantics (ZPAQL::execute), for tests that
   zpaqlvm.py is too slow for:

     pcomprun <code> <ph> <pm> <segment> <file> [<segment> <file> ...]

   code: the PCOMP's bytes (zpaqlvm.parse_config's). The segments run one
   after another as those of one block (H, M and R kept), each byte of a
   segment and then 2^32-1; what each puts out must be its file. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *load(const char *name, size_t *n)
{
    FILE *f = fopen(name, "rb");
    uint8_t *b;
    long len;
    if (!f) { perror(name); exit(2); }
    fseek(f, 0, SEEK_END); len = ftell(f); rewind(f);
    b = malloc((size_t)len + 4);
    if (!b || fread(b, 1, (size_t)len, f) != (size_t)len) { fprintf(stderr, "%s: not read\n", name); exit(2); }
    memset(b + len, 0, 4);
    fclose(f);
    *n = (size_t)len;
    return b;
}

static uint8_t *prog, *mem, *ref;
static uint32_t *hash, R[256], hmask, mmask;
static uint32_t rb, rc, rd;              /* B, C, D and F between runs */
static size_t size, nref, nout;
static int rf, same;

/* one run; 0, or what is wrong */
static const char *run(uint32_t a)
{
    size_t pc = 0;
    uint8_t *const code = prog, *const M = mem;
    uint32_t *const H = hash, b_ = rb, c_ = rc, d_ = rd;
    const uint32_t hm = hmask, mm = mmask;
    int f_ = rf;
    for (;;) {
        uint32_t op, x, t;
        if (pc >= size) return "ran off the program";
        op = code[pc++];
        if (op == 255) {
            pc = code[pc] + 256u * code[pc + 1];
            continue;
        }
        if (op == 56) { rb = b_; rc = c_; rd = d_; rf = f_; return NULL; }
        if (op < 64) {
            uint32_t w = op >> 3, k = op & 7;
            if (k == 7) {
                uint32_t n = code[pc];
                int jump = op == 39 ? f_ : op == 47 ? !f_ : op == 63;
                if (op == 39 || op == 47 || op == 63) {
                    if (jump) pc += (size_t)(int64_t)((int)((n + 128) & 255) - 127); else pc++;
                    continue;
                }
                pc++;
                if (op == 7) a = R[n];
                else if (op == 15) b_ = R[n];
                else if (op == 23) c_ = R[n];
                else if (op == 31) d_ = R[n];
                else R[n] = a;                          /* 55 */
                continue;
            }
            if (op == 57) {
                if (nout >= nref || ref[nout] != (uint8_t)a) same = 0;
                nout++;
                continue;
            }
            if (op == 59) { a = (a + M[b_ & mm] + 512) * 773; continue; }
            if (op == 60) { H[d_ & hm] = (H[d_ & hm] + a + 512) * 773; continue; }
            if (w == 7 || k > 4 || op == 0) return "an error instruction";
            x = w == 0 ? a : w == 1 ? b_ : w == 2 ? c_ : w == 3 ? d_
              : w == 4 ? M[b_ & mm] : w == 5 ? M[c_ & mm] : H[d_ & hm];
            if (k == 0) { t = x; x = a; a = (w == 4 || w == 5) ? (a & ~255u) | t : t; }
            else x = k == 1 ? x + 1 : k == 2 ? x - 1 : k == 3 ? ~x : 0;
            switch (w) {
            case 0: a = x; break;
            case 1: b_ = x; break;
            case 2: c_ = x; break;
            case 3: d_ = x; break;
            case 4: M[b_ & mm] = (uint8_t)x; break;
            case 5: M[c_ & mm] = (uint8_t)x; break;
            default: H[d_ & hm] = x;
            }
            continue;
        }
        /* one case for each operation and operand */
#define ON(g, DO) \
        case 8 * g: x = a; DO; continue; \
        case 8 * g + 1: x = b_; DO; continue; \
        case 8 * g + 2: x = c_; DO; continue; \
        case 8 * g + 3: x = d_; DO; continue; \
        case 8 * g + 4: x = M[b_ & mm]; DO; continue; \
        case 8 * g + 5: x = M[c_ & mm]; DO; continue; \
        case 8 * g + 6: x = H[d_ & hm]; DO; continue; \
        case 8 * g + 7: x = code[pc++]; DO; continue;
        switch (op) {
        ON(8, a = x)
        ON(9, b_ = x)
        ON(10, c_ = x)
        ON(11, d_ = x)
        ON(12, M[b_ & mm] = (uint8_t)x)
        ON(13, M[c_ & mm] = (uint8_t)x)
        ON(14, H[d_ & hm] = x)
        ON(16, a += x)
        ON(17, a -= x)
        ON(18, a *= x)
        ON(19, a = x ? a / x : 0)
        ON(20, a = x ? a % x : 0)
        ON(21, a &= x)
        ON(22, a &= ~x)
        ON(23, a |= x)
        ON(24, a ^= x)
        ON(25, a <<= x & 31)
        ON(26, a >>= x & 31)
        ON(27, f_ = a == x)
        ON(28, f_ = a < x)
        ON(29, f_ = a > x)
        default: return "not an instruction";
        }
    }
}

int main(int argc, char **argv)
{
    int i, bad = 0;
    if (argc < 6) return 2;
    prog = load(argv[1], &size);
    hmask = (1u << atoi(argv[2])) - 1;
    mmask = (1u << atoi(argv[3])) - 1;
    hash = calloc((size_t)hmask + 1, 4);
    mem = calloc((size_t)mmask + 1, 1);
    if (!hash || !mem) return 2;
    for (i = 4; i + 1 < argc; i += 2) {
        size_t n, k;
        uint8_t *seg = load(argv[i], &n);
        const char *e = NULL;
        ref = load(argv[i + 1], &nref);
        nout = 0; same = 1;
        for (k = 0; k < n && !e; k++) e = run(seg[k]);
        if (!e) e = run(0xFFFFFFFFu);
        if (!e && (!same || nout != nref)) e = "DIFFERENT";
        if (e) { printf("%s: %s, %lu of %lu bytes\n", argv[i + 1], e, (unsigned long)nout, (unsigned long)nref); bad++; }
        free(seg); free(ref);
        if (e) break;
    }
    return bad != 0;
}
