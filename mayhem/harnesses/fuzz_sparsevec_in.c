/*
 * fuzz_sparsevec_in — the sparsevec text input parser (sparsevec_in, what '...'::sparsevec and COPY text run)
 * with a column typmod, then every consumer of the parsed value (pgv_exercise.h): sparsevec_out,
 * the send/recv binary round trip, the unary SQL functions and the casts to the other types.
 *
 * Input: bytes 0-1 = typmod (int16 little-endian; -1 = unconstrained, as for a plain sparsevec
 * column; other values as for sparsevec(n)), rest = the literal text.
 * One input per process (AFL file input): ereport(ERROR) on a rejected value exits(1).
 */
#include "pgv_exercise.h"

int
main(int argc, char **argv)
{
    size_t n;
    uint8_t *in = shim_read_input(argc, argv, &n);
    int32 typmod;
    Datum v;

    if (n < 2)
        return 0;
    typmod = (int16) (in[0] | (in[1] << 8));
    v = pgv_in(&pgv_types[2], shim_cstring(in + 2, n - 2), typmod);
    pgv_exercise(2, v);
    return 0;
}
