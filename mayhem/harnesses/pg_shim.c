/*
 * pg_shim.c — backend services pgvector's type code links against (see pg_shim.h).
 *
 * Memory: palloc/palloc0/repalloc/pfree map to malloc/calloc/realloc/free with the exact requested
 * size (no AllocSet power-of-two rounding), so ASan sees an overrun of a value's own allocation
 * even where a real backend's chunk rounding would hide it. Memory contexts are placeholders.
 * Each process handles one input, so nothing persists across inputs.
 */
#include "pg_shim.h"

#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "access/tupmacs.h"
#include "catalog/pg_type.h"
#include "common/shortest_dec.h"
#include "libpq/pqformat.h"
#include "parser/scansup.h"
#include "port/pg_bitutils.h"
#include "utils/builtins.h"
#include "utils/float.h"
#include "utils/lsyscache.h"
#include "utils/memutils.h"
#include "varatt.h"

#undef qsort

MemoryContext CurrentMemoryContext = NULL;
static MemoryContextData g_dummy_ctx;

/* ---------------------------------------------------------------- memory */

static void *
xalloc(size_t n, int zero)
{
    /* malloc(0) may return NULL; a backend palloc(0) returns a valid pointer. */
    void *p = zero ? calloc(1, n ? n : 1) : malloc(n ? n : 1);
    if (p == NULL)
    {
        fprintf(stderr, "out of memory (%zu bytes)\n", n);
        abort();
    }
    return p;
}

static void
check_alloc_size(Size size)
{
    if (!AllocSizeIsValid(size))
    {
        fprintf(stderr, "ERROR: invalid memory alloc request size %zu\n", (size_t) size);
        exit(1);
    }
}

void *palloc(Size size) { check_alloc_size(size); return xalloc(size, 0); }
void *palloc0(Size size) { check_alloc_size(size); return xalloc(size, 1); }
void *palloc_extended(Size size, int flags) { check_alloc_size(size); return xalloc(size, flags & MCXT_ALLOC_ZERO); }
void *MemoryContextAlloc(MemoryContext c, Size size) { (void) c; return palloc(size); }
void *MemoryContextAllocZero(MemoryContext c, Size size) { (void) c; return palloc0(size); }
void pfree(void *pointer) { free(pointer); }

void *
repalloc(void *pointer, Size size)
{
    void *p;
    check_alloc_size(size);
    p = realloc(pointer, size ? size : 1);
    if (p == NULL)
        abort();
    return p;
}

char *
pnstrdup(const char *in, Size len)
{
    char *out;
    len = strnlen(in, len);
    out = palloc(len + 1);
    memcpy(out, in, len);
    out[len] = '\0';
    return out;
}

char *pstrdup(const char *in) { return pnstrdup(in, strlen(in)); }

Size
add_size(Size s1, Size s2)
{
    Size r = s1 + s2;
    if (r < s1 || r < s2)
        ereport(ERROR, (errcode(ERRCODE_PROGRAM_LIMIT_EXCEEDED), errmsg("requested shared memory size overflows size_t")));
    return r;
}

Size
mul_size(Size s1, Size s2)
{
    Size r;
    if (s1 == 0 || s2 == 0)
        return 0;
    r = s1 * s2;
    if (r / s2 != s1)
        ereport(ERROR, (errcode(ERRCODE_PROGRAM_LIMIT_EXCEEDED), errmsg("requested shared memory size overflows size_t")));
    return r;
}

/* ---------------------------------------------------------------- errors */

static int g_elevel;
static char g_errmsg[1024];

bool
errstart(int elevel, const char *domain)
{
    (void) domain;
    g_elevel = elevel;
    g_errmsg[0] = '\0';
    return elevel >= WARNING;
}

bool errstart_cold(int elevel, const char *domain) { return errstart(elevel, domain); }
int errcode(int sqlerrcode) { (void) sqlerrcode; return 0; }

int
errmsg(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_errmsg, sizeof g_errmsg, fmt, ap);
    va_end(ap);
    return 0;
}

int
errmsg_internal(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_errmsg, sizeof g_errmsg, fmt, ap);
    va_end(ap);
    return 0;
}

int errdetail(const char *fmt, ...) { (void) fmt; return 0; }
int errhint(const char *fmt, ...) { (void) fmt; return 0; }

void
errfinish(const char *filename, int lineno, const char *funcname)
{
    (void) filename; (void) lineno;
    if (g_elevel >= ERROR)
    {
        /* A backend would abort the transaction; with no transaction here, end the process. */
        fprintf(stderr, "ERROR: %s (%s)\n", g_errmsg, funcname ? funcname : "?");
        if (g_elevel >= PANIC)
            abort();
        exit(1);
    }
    fprintf(stderr, "WARNING: %s\n", g_errmsg);
}

void
float_overflow_error(void)
{
    ereport(ERROR, (errcode(ERRCODE_NUMERIC_VALUE_OUT_OF_RANGE), errmsg("value out of range: overflow")));
    abort();
}

void
float_underflow_error(void)
{
    ereport(ERROR, (errcode(ERRCODE_NUMERIC_VALUE_OUT_OF_RANGE), errmsg("value out of range: underflow")));
    abort();
}

/* ---------------------------------------------------------------- fmgr / detoast */

struct varlena *pg_detoast_datum(struct varlena *datum) { return datum; }
struct varlena *pg_detoast_datum_packed(struct varlena *datum) { return datum; }

int
AggCheckCallContext(FunctionCallInfo fcinfo, MemoryContext *aggcontext)
{
    (void) fcinfo;
    if (aggcontext)
        *aggcontext = &g_dummy_ctx;
    return 0;
}

Datum
DirectFunctionCall1Coll(PGFunction func, Oid collation, Datum arg1)
{
    LOCAL_FCINFO(fcinfo, 1);
    Datum r;
    InitFunctionCallInfoData(*fcinfo, NULL, 1, collation, NULL, NULL);
    fcinfo->args[0].value = arg1;
    fcinfo->args[0].isnull = false;
    r = (*func) (fcinfo);
    if (fcinfo->isnull)
        elog(ERROR, "function %p returned NULL", (void *) func);
    return r;
}

/* Only reached for numeric[] input, which the drivers never build. */
Datum
numeric_float4(PG_FUNCTION_ARGS)
{
    (void) fcinfo;
    elog(ERROR, "numeric is not available in the shim");
    return (Datum) 0;
}

/* ---------------------------------------------------------------- port / common */

void
pg_qsort(void *base, size_t nel, size_t elsize, int (*cmp) (const void *, const void *))
{
    qsort(base, nel, elsize, cmp);
}

int
pg_snprintf(char *str, size_t count, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsnprintf(str, count, fmt, ap);
    va_end(ap);
    return r;
}

int
pg_sprintf(char *str, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsprintf(str, fmt, ap);
    va_end(ap);
    return r;
}

bool
scanner_isspace(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\v' || ch == '\f';
}

int
pg_ltoa(int32 value, char *a)
{
    return sprintf(a, "%d", value);
}

/* pg_bitutils.c's popcount table. */
#define B2(n) n, n + 1, n + 1, n + 2
#define B4(n) B2(n), B2(n + 1), B2(n + 1), B2(n + 2)
#define B6(n) B4(n), B4(n + 1), B4(n + 1), B4(n + 2)
const uint8 pg_number_of_ones[256] = {B6(0), B6(1), B6(1), B6(2)};

/*
 * Shortest decimal that round-trips to the same float4, formatted like PostgreSQL's ryu-based
 * float4out (common/f2s.c): fixed notation when the decimal exponent E is in [-4, 6), else
 * d[.ddd]e+XX; "NaN", "Infinity", "-Infinity". Writes no NUL.
 */
int
float_to_shortest_decimal_bufn(float f, char *result)
{
    char buf[64], digits[16];
    int prec, n = 0, nd = 0, e, i;
    char *p;

    if (isnan(f))
        n = snprintf(buf, sizeof buf, "NaN");
    else if (isinf(f))
        n = snprintf(buf, sizeof buf, f < 0 ? "-Infinity" : "Infinity");
    else if (f == 0)
        n = snprintf(buf, sizeof buf, signbit(f) ? "-0" : "0");
    else
    {
        for (prec = 1; prec <= 9; prec++)
        {
            snprintf(buf, sizeof buf, "%.*e", prec - 1, (double) f);
            if (strtof(buf, NULL) == f)
                break;
        }
        /* buf = [-]d[.ddd]e[+-]XX: collect the digits, drop trailing zeros */
        for (p = buf; *p && *p != 'e'; p++)
            if (*p >= '0' && *p <= '9')
                digits[nd++] = *p;
        e = atoi(p + 1);
        while (nd > 1 && digits[nd - 1] == '0')
            nd--;
        n = 0;
        if (f < 0)
            buf[n++] = '-';
        if (e >= -4 && e < 6)
        {
            if (e < 0)
            {
                buf[n++] = '0';
                buf[n++] = '.';
                for (i = 0; i < -e - 1; i++)
                    buf[n++] = '0';
                for (i = 0; i < nd; i++)
                    buf[n++] = digits[i];
            }
            else
            {
                for (i = 0; i < nd || i <= e; i++)
                {
                    if (i == e + 1)
                        buf[n++] = '.';
                    buf[n++] = i < nd ? digits[i] : '0';
                }
            }
        }
        else
        {
            buf[n++] = digits[0];
            if (nd > 1)
            {
                buf[n++] = '.';
                for (i = 1; i < nd; i++)
                    buf[n++] = digits[i];
            }
            n += snprintf(buf + n, sizeof buf - n, "e%c%02d", e < 0 ? '-' : '+', e < 0 ? -e : e);
        }
    }
    memcpy(result, buf, n);
    return n;
}

int
float_to_shortest_decimal_buf(float f, char *result)
{
    int n = float_to_shortest_decimal_bufn(f, result);
    result[n] = '\0';
    return n;
}

/* ---------------------------------------------------------------- stringinfo / pqformat */

void
initStringInfo(StringInfo str)
{
    str->maxlen = 1024;
    str->data = palloc(str->maxlen);
    str->len = 0;
    str->data[0] = '\0';
    str->cursor = 0;
}

void
enlargeStringInfo(StringInfo str, int needed)
{
    int newlen;
    if (needed < 0 || ((Size) needed) >= (MaxAllocSize - (Size) str->len))
        elog(ERROR, "out of memory: cannot enlarge string buffer");
    needed += str->len + 1;
    if (needed <= str->maxlen)
        return;
    newlen = 2 * str->maxlen;
    while (needed > newlen)
        newlen = 2 * newlen;
    if (newlen > (int) MaxAllocSize)
        newlen = (int) MaxAllocSize;
    str->data = repalloc(str->data, newlen);
    str->maxlen = newlen;
}

void
pq_begintypsend(StringInfo buf)
{
    initStringInfo(buf);
    appendStringInfoSpaces(buf, VARHDRSZ);
}

void
appendStringInfoSpaces(StringInfo str, int count)
{
    if (count > 0)
    {
        enlargeStringInfo(str, count);
        memset(str->data + str->len, ' ', count);
        str->len += count;
        str->data[str->len] = '\0';
    }
}

void
appendBinaryStringInfo(StringInfo str, const void *data, int datalen)
{
    enlargeStringInfo(str, datalen);
    memcpy(str->data + str->len, data, datalen);
    str->len += datalen;
    str->data[str->len] = '\0';
}

bytea *
pq_endtypsend(StringInfo buf)
{
    bytea *result = (bytea *) buf->data;
    SET_VARSIZE(result, buf->len);
    return result;
}

void
pq_sendfloat4(StringInfo buf, float4 f)
{
    union { float4 f; uint32 i; } swap;
    swap.f = f;
    pq_sendint32(buf, swap.i);
}

unsigned int
pq_getmsgint(StringInfo msg, int b)
{
    unsigned int result;
    unsigned char n8;
    uint16 n16;
    uint32 n32;

    switch (b)
    {
        case 1:
            pq_copymsgbytes(msg, (char *) &n8, 1);
            result = n8;
            break;
        case 2:
            pq_copymsgbytes(msg, (char *) &n16, 2);
            result = pg_ntoh16(n16);
            break;
        case 4:
            pq_copymsgbytes(msg, (char *) &n32, 4);
            result = pg_ntoh32(n32);
            break;
        default:
            elog(ERROR, "unsupported integer size %d", b);
            result = 0;
    }
    return result;
}

float4
pq_getmsgfloat4(StringInfo msg)
{
    union { float4 f; uint32 i; } swap;
    swap.i = pq_getmsgint(msg, 4);
    return swap.f;
}

void
pq_copymsgbytes(StringInfo msg, char *buf, int datalen)
{
    if (datalen < 0 || datalen > (msg->len - msg->cursor))
        ereport(ERROR, (errcode(ERRCODE_PROTOCOL_VIOLATION), errmsg("insufficient data left in message")));
    memcpy(buf, &msg->data[msg->cursor], datalen);
    msg->cursor += datalen;
}

/* ---------------------------------------------------------------- arrays (arrayfuncs.c) */

void
get_typlenbyvalalign(Oid typid, int16 *typlen, bool *typbyval, char *typalign)
{
    switch (typid)
    {
        case INT4OID: *typlen = 4; *typbyval = true; *typalign = TYPALIGN_INT; break;
        case FLOAT4OID: *typlen = 4; *typbyval = true; *typalign = TYPALIGN_INT; break;
        case FLOAT8OID: *typlen = 8; *typbyval = FLOAT8PASSBYVAL; *typalign = TYPALIGN_DOUBLE; break;
        case CSTRINGOID: *typlen = -2; *typbyval = false; *typalign = TYPALIGN_CHAR; break;
        default:
            elog(ERROR, "cache lookup failed for type %u", typid);
    }
}

bool
array_contains_nulls(ArrayType *array)
{
    int nelems, i;
    bits8 *bitmap;
    if (!ARR_HASNULL(array))
        return false;
    nelems = ArrayGetNItems(ARR_NDIM(array), ARR_DIMS(array));
    bitmap = ARR_NULLBITMAP(array);
    for (i = 0; i < nelems; i++)
        if ((bitmap[i / 8] & (1 << (i % 8))) == 0)
            return true;
    return false;
}

int
ArrayGetNItems(int ndim, const int *dims)
{
    int i;
    int64 ret = 1;
    if (ndim <= 0)
        return 0;
    for (i = 0; i < ndim; i++)
    {
        if (dims[i] < 0)
            elog(ERROR, "array size exceeds the maximum allowed");
        ret *= dims[i];
        if (ret > (int64) MaxArraySize)
            ereport(ERROR, (errcode(ERRCODE_PROGRAM_LIMIT_EXCEEDED), errmsg("array size exceeds the maximum allowed")));
    }
    return (int) ret;
}

void
deconstruct_array(ArrayType *array, Oid elmtype, int elmlen, bool elmbyval, char elmalign,
                  Datum **elemsp, bool **nullsp, int *nelemsp)
{
    Datum *elems;
    bool *nulls;
    int nelems, i;
    char *p;
    bits8 *bitmap;
    int bitmask;

    if (ARR_ELEMTYPE(array) != elmtype)
        elog(ERROR, "cannot call deconstruct_array with mismatched element type");
    nelems = ArrayGetNItems(ARR_NDIM(array), ARR_DIMS(array));
    *elemsp = elems = (Datum *) palloc(nelems * sizeof(Datum));
    nulls = nullsp ? (*nullsp = (bool *) palloc0(nelems * sizeof(bool))) : NULL;
    *nelemsp = nelems;

    p = ARR_DATA_PTR(array);
    bitmap = ARR_NULLBITMAP(array);
    bitmask = 1;
    for (i = 0; i < nelems; i++)
    {
        if (bitmap && (*bitmap & bitmask) == 0)
        {
            elems[i] = (Datum) 0;
            if (nulls)
                nulls[i] = true;
            else
                elog(ERROR, "null array element not allowed in this context");
        }
        else
        {
            elems[i] = fetch_att(p, elmbyval, elmlen);
            p = att_addlength_pointer(p, elmlen, p);
            p = (char *) att_align_nominal(p, elmalign);
        }
        if (bitmap)
        {
            bitmask <<= 1;
            if (bitmask == 0x100)
            {
                bitmap++;
                bitmask = 1;
            }
        }
    }
}

ArrayType *
construct_array(Datum *elems, int nelems, Oid elmtype, int elmlen, bool elmbyval, char elmalign)
{
    ArrayType *result;
    Size nbytes = 0;
    int i;
    char *p;

    if (elmlen <= 0)
        elog(ERROR, "construct_array: only fixed-length element types are supported in the shim");
    for (i = 0; i < nelems; i++)
        nbytes = att_align_nominal(nbytes + elmlen, elmalign);
    nbytes += ARR_OVERHEAD_NONULLS(1);
    result = (ArrayType *) palloc0(nbytes);
    SET_VARSIZE(result, nbytes);
    result->ndim = 1;
    result->dataoffset = 0;
    result->elemtype = elmtype;
    ARR_DIMS(result)[0] = nelems;
    ARR_LBOUND(result)[0] = 1;
    p = ARR_DATA_PTR(result);
    for (i = 0; i < nelems; i++)
    {
        if (elmbyval)
            store_att_byval(p, elems[i], elmlen);
        else
            memcpy(p, DatumGetPointer(elems[i]), elmlen);
        p += att_align_nominal(elmlen, elmalign);
    }
    return result;
}

/* arrayutils.c: the typmod array the parser builds for `vector(n)` is cstring[]. */
int32 *
ArrayGetIntegerTypmods(ArrayType *arr, int *n)
{
    int32 *result;
    Datum *elem_values;
    int i;

    if (ARR_ELEMTYPE(arr) != CSTRINGOID)
        ereport(ERROR, (errcode(ERRCODE_ARRAY_ELEMENT_ERROR), errmsg("typmod array must be type cstring[]")));
    if (ARR_NDIM(arr) != 1)
        ereport(ERROR, (errcode(ERRCODE_ARRAY_SUBSCRIPT_ERROR), errmsg("typmod array must be one-dimensional")));
    if (array_contains_nulls(arr))
        ereport(ERROR, (errcode(ERRCODE_NULL_VALUE_NOT_ALLOWED), errmsg("typmod array must not contain nulls")));
    deconstruct_array(arr, CSTRINGOID, -2, false, TYPALIGN_CHAR, &elem_values, NULL, n);
    result = (int32 *) palloc(*n * sizeof(int32));
    for (i = 0; i < *n; i++)
    {
        const char *s = DatumGetCString(elem_values[i]);
        char *end;
        long v = strtol(s, &end, 10);
        if (*s == '\0' || *end != '\0' || v < PG_INT32_MIN || v > PG_INT32_MAX)
            ereport(ERROR, (errcode(ERRCODE_INVALID_TEXT_REPRESENTATION), errmsg("invalid input syntax for type integer: \"%s\"", s)));
        result[i] = (int32) v;
    }
    pfree(elem_values);
    return result;
}

/* ---------------------------------------------------------------- index AM hooks */

/* _PG_init (vector.c) registers the HNSW/IVFFlat GUCs; the index AMs are not linked. */
void HnswInit(void) {}
void IvfflatInit(void) {}

/* ---------------------------------------------------------------- driver helpers */

Datum
shim_call(PGFunction fn, int nargs, const Datum *args, bool *isnull)
{
    LOCAL_FCINFO(fcinfo, 8);
    Datum r;
    int i;

    if (nargs > 8)
        abort();
    InitFunctionCallInfoData(*fcinfo, NULL, nargs, InvalidOid, NULL, NULL);
    for (i = 0; i < nargs; i++)
    {
        fcinfo->args[i].value = args[i];
        fcinfo->args[i].isnull = false;
    }
    r = (*fn) (fcinfo);
    if (isnull)
        *isnull = fcinfo->isnull;
    else if (fcinfo->isnull)
        elog(ERROR, "function returned NULL");
    return r;
}

extern void _PG_init(void);

void
shim_init(void)
{
    static bool done;
    /* What the backend does when it loads vector.so: _PG_init picks the distance kernels
     * (CPU dispatch function pointers) and registers the index GUCs. */
    if (!done)
    {
        done = true;
        _PG_init();
    }
}

uint8_t *
shim_read_input(int argc, char **argv, size_t *len)
{
    FILE *f = stdin;
    size_t cap = 4096, n = 0, r;
    uint8_t *buf = malloc(cap + 1);

    shim_init();

    if (buf == NULL)
        abort();
    if (argc > 1 && (f = fopen(argv[1], "rb")) == NULL)
    {
        perror(argv[1]);
        exit(2);
    }
    while ((r = fread(buf + n, 1, cap - n, f)) > 0)
    {
        n += r;
        if (n == cap)
        {
            cap *= 2;
            buf = realloc(buf, cap + 1);
            if (buf == NULL)
                abort();
        }
    }
    if (ferror(f))
    {
        perror("read");
        exit(2);
    }
    if (f != stdin)
        fclose(f);
    buf[n] = '\0';
    *len = n;
    return buf;
}

char *
shim_cstring(const uint8_t *p, size_t n)
{
    char *s = palloc(n + 1);
    memcpy(s, p, n);
    s[n] = '\0';
    return s;
}

void
shim_print(PGFunction outfn, Datum v)
{
    printf("%s\n", DatumGetCString(CALL1(outfn, v)));
}

Datum
shim_send_recv(PGFunction sendfn, PGFunction recvfn, Datum v, int32 typmod)
{
    bytea *b = DatumGetByteaPP(CALL1(sendfn, v));
    StringInfoData buf;

    buf.data = VARDATA_ANY(b);
    buf.len = VARSIZE_ANY_EXHDR(b);
    buf.maxlen = buf.len;
    buf.cursor = 0;
    return CALL3(recvfn, PointerGetDatum(&buf), ObjectIdGetDatum(InvalidOid), Int32GetDatum(typmod));
}

ArrayType *
shim_cstring_array(const char *s)
{
    size_t n = strlen(s) + 1;
    Size nbytes = ARR_OVERHEAD_NONULLS(1) + n;
    ArrayType *a = (ArrayType *) palloc0(nbytes);
    SET_VARSIZE(a, nbytes);
    a->ndim = 1;
    a->dataoffset = 0;
    a->elemtype = CSTRINGOID;
    ARR_DIMS(a)[0] = 1;
    ARR_LBOUND(a)[0] = 1;
    memcpy(ARR_DATA_PTR(a), s, n);
    return a;
}
