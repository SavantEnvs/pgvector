/*
 * fuzz_sparsevec_recv — the sparsevec binary input function (sparsevec_recv, what COPY BINARY and the
 * extended-protocol binary parameter format run), then every consumer of the received value
 * (pgv_exercise.h): sparsevec_out, send/recv, the unary SQL functions and the casts.
 *
 * Input: the raw wire bytes of one sparsevec value (typmod -1, an unconstrained column).
 * One input per process (AFL file input): ereport(ERROR) on a rejected value exits(1).
 */
#include "pgv_exercise.h"

int
main(int argc, char **argv)
{
    size_t n;
    uint8_t *in = shim_read_input(argc, argv, &n);
    Datum v = pgv_recv(&pgv_types[2], in, n, -1);

    pgv_exercise(2, v);
    return 0;
}
