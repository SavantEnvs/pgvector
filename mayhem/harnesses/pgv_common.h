/* pgv_common.h — per-type dispatch tables shared by the pgvector drivers. */
#ifndef PGV_COMMON_H
#define PGV_COMMON_H
#include "pg_shim.h"

typedef struct PgvType
{
    const char *name;
    PGFunction in, out, recv, send, cast;
} PgvType;

static const PgvType pgv_types[3] = {
    {"vector", vector_in, vector_out, vector_recv, vector_send, vector},
    {"halfvec", halfvec_in, halfvec_out, halfvec_recv, halfvec_send, halfvec},
    {"sparsevec", sparsevec_in, sparsevec_out, sparsevec_recv, sparsevec_send, sparsevec},
};

static inline Datum
pgv_in(const PgvType *t, const char *s, int32 typmod)
{
    return CALL3(t->in, CStringGetDatum(s), ObjectIdGetDatum(InvalidOid), Int32GetDatum(typmod));
}

static inline Datum
pgv_recv(const PgvType *t, const uint8_t *p, size_t n, int32 typmod)
{
    StringInfoData buf;
    buf.data = (char *) p;
    buf.len = (int) n;
    buf.maxlen = (int) n;
    buf.cursor = 0;
    return CALL3(t->recv, PointerGetDatum(&buf), ObjectIdGetDatum(InvalidOid), Int32GetDatum(typmod));
}

static inline void
pgv_printf8(const char *what, Datum d)
{
    printf("%s %.9g\n", what, DatumGetFloat8(d));
}
#endif
