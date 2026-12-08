/*
 * fuzz_array_to_vector — the array casts ARRAY[...]::vector / ::halfvec / ::sparsevec (and
 * vector(n) typmods on them): array_to_vector, array_to_halfvec, array_to_sparsevec, over int4[],
 * float4[] and float8[] arrays with any dimensionality, NULL bitmap and length, then the result's
 * *_out and the cast back to real[].
 *
 * Input: byte 0 = element type (mod 3: int4, float4, float8), byte 1 = target (mod 3: vector,
 * halfvec, sparsevec), bytes 2-3 = typmod (int16 LE), byte 4 = flags (bits 0-1 = ndim 0..3,
 * bit 2 = has NULL bitmap, bit 3 = explicit cast), then, if bit 2, ceil(nelems/8) bitmap bytes
 * where nelems = remaining bytes / element size, then the elements (native byte order).
 * The array is laid out exactly as PostgreSQL stores an ArrayType (utils/array.h).
 * One input per process (AFL file input): ereport(ERROR) on a rejected value exits(1).
 */
#include "pgv_common.h"

#include <string.h>

#include "catalog/pg_type.h"
#include "varatt.h"

int
main(int argc, char **argv)
{
    static const Oid elemtypes[3] = {INT4OID, FLOAT4OID, FLOAT8OID};
    static const int elemsizes[3] = {4, 4, 8};
    static const PGFunction casts[3] = {array_to_vector, array_to_halfvec, array_to_sparsevec};
    static const PGFunction outs[3] = {vector_out, halfvec_out, sparsevec_out};
    static const PGFunction tofloat4[3] = {vector_to_float4, halfvec_to_float4, NULL};
    size_t n, bitmapbytes = 0, nelems, datalen;
    uint8_t *in = shim_read_input(argc, argv, &n);
    int et, tt, ndim, i, flags;
    bool hasnulls, explicit_cast;
    int32 typmod;
    Size nbytes, dataoffset;
    ArrayType *a;
    Datum r;

    if (n < 5)
        return 0;
    et = in[0] % 3;
    tt = in[1] % 3;
    typmod = (int16) (in[2] | (in[3] << 8));
    flags = in[4];
    ndim = flags & 3;
    hasnulls = (flags & 4) != 0;
    explicit_cast = (flags & 8) != 0;
    in += 5;
    n -= 5;

    /* An empty array (ndim 0) has no elements and no NULL bitmap (construct_empty_array). */
    if (ndim == 0)
        hasnulls = false;
    nelems = ndim == 0 ? 0 : n / elemsizes[et];
    if (hasnulls)
    {
        /* bitmap + elements must fit: solve for the largest nelems that does */
        while (nelems > 0 && (nelems + 7) / 8 + nelems * elemsizes[et] > n)
            nelems--;
        bitmapbytes = (nelems + 7) / 8;
    }
    datalen = nelems * elemsizes[et];

    dataoffset = hasnulls ? ARR_OVERHEAD_WITHNULLS(ndim, nelems) : 0;
    nbytes = (hasnulls ? dataoffset : ARR_OVERHEAD_NONULLS(ndim)) + datalen;
    a = (ArrayType *) palloc0(nbytes);
    SET_VARSIZE(a, nbytes);
    a->ndim = ndim;
    a->dataoffset = (int32) dataoffset;
    a->elemtype = elemtypes[et];
    for (i = 0; i < ndim; i++)
    {
        ARR_DIMS(a)[i] = i == 0 ? (int) nelems : 1;
        ARR_LBOUND(a)[i] = 1;
    }
    if (hasnulls)
        memcpy(ARR_NULLBITMAP(a), in, bitmapbytes);
    memcpy(ARR_DATA_PTR(a), in + bitmapbytes, datalen);

    r = CALL3(casts[tt], PointerGetDatum(a), Int32GetDatum(typmod), BoolGetDatum(explicit_cast));
    shim_print(outs[tt], r);
    if (tofloat4[tt])
        CALL1(tofloat4[tt], r);
    return 0;
}
