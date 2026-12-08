/*
 * pgv_selftest — evaluate one pgvector SQL expression with the extension's own functions, for
 * mayhem/test.sh's known-answer table (expected values from upstream test/expected files).
 *
 *   pgv_selftest in   <type> <literal> [typmod]   prints <type>_out(<type>_in(literal, typmod))
 *   pgv_selftest recv <type> <literal>            prints out(recv(send(in(literal))))
 *   pgv_selftest fn   <name> <type> <a> [<b>]     prints the named function's result
 *
 * A rejected value prints "ERROR: <message>" to stderr and exits 1, as the server reports it.
 */
#include "pgv_common.h"

#include <stdlib.h>
#include <string.h>

static int
type_index(const char *s)
{
    int i;
    for (i = 0; i < 3; i++)
        if (strcmp(s, pgv_types[i].name) == 0)
            return i;
    fprintf(stderr, "unknown type %s\n", s);
    exit(2);
}

typedef struct
{
    const char *name;
    int type;
    PGFunction fn;
    int kind;                   /* 0 = float8, 1 = same type, 2 = int4 */
    int nargs;
} Fn;

static const Fn fns[] = {
    {"l2_distance", 0, l2_distance, 0, 2},
    {"inner_product", 0, inner_product, 0, 2},
    {"cosine_distance", 0, cosine_distance, 0, 2},
    {"l1_distance", 0, l1_distance, 0, 2},
    {"vector_norm", 0, vector_norm, 0, 1},
    {"vector_dims", 0, vector_dims, 2, 1},
    {"add", 0, vector_add, 1, 2},
    {"sub", 0, vector_sub, 1, 2},
    {"mul", 0, vector_mul, 1, 2},
    {"concat", 0, vector_concat, 1, 2},
    {"l2_normalize", 0, l2_normalize, 1, 1},
    {"cmp", 0, vector_cmp, 2, 2},
    {"l2_distance", 1, halfvec_l2_distance, 0, 2},
    {"inner_product", 1, halfvec_inner_product, 0, 2},
    {"l1_distance", 1, halfvec_l1_distance, 0, 2},
    {"add", 1, halfvec_add, 1, 2},
    {"concat", 1, halfvec_concat, 1, 2},
    {"l2_distance", 2, sparsevec_l2_distance, 0, 2},
    {"inner_product", 2, sparsevec_inner_product, 0, 2},
    {"cosine_distance", 2, sparsevec_cosine_distance, 0, 2},
    {"l1_distance", 2, sparsevec_l1_distance, 0, 2},
    {"l2_norm", 2, sparsevec_l2_norm, 0, 1},
    {"l2_normalize", 2, sparsevec_l2_normalize, 1, 1},
    {"cmp", 2, sparsevec_cmp, 2, 2},
};

int
main(int argc, char **argv)
{
    shim_init();
    if (argc >= 4 && strcmp(argv[1], "in") == 0)
    {
        int t = type_index(argv[2]);
        int32 typmod = argc > 4 ? atoi(argv[4]) : -1;
        shim_print(pgv_types[t].out, pgv_in(&pgv_types[t], argv[3], typmod));
        return 0;
    }
    if (argc >= 4 && strcmp(argv[1], "recv") == 0)
    {
        int t = type_index(argv[2]);
        Datum v = pgv_in(&pgv_types[t], argv[3], -1);
        shim_print(pgv_types[t].out, shim_send_recv(pgv_types[t].send, pgv_types[t].recv, v, -1));
        return 0;
    }
    if (argc >= 5 && strcmp(argv[1], "fn") == 0)
    {
        int t = type_index(argv[3]);
        size_t i;
        for (i = 0; i < sizeof fns / sizeof fns[0]; i++)
        {
            const Fn *f = &fns[i];
            Datum a, b, r;
            if (f->type != t || strcmp(f->name, argv[2]) != 0)
                continue;
            a = pgv_in(&pgv_types[t], argv[4], -1);
            b = argc > 5 ? pgv_in(&pgv_types[t], argv[5], -1) : a;
            r = f->nargs == 1 ? CALL1(f->fn, a) : CALL2(f->fn, a, b);
            if (f->kind == 0)
                printf("%.9g\n", DatumGetFloat8(r));
            else if (f->kind == 2)
                printf("%d\n", DatumGetInt32(r));
            else
                shim_print(pgv_types[t].out, r);
            return 0;
        }
        fprintf(stderr, "unknown function %s(%s)\n", argv[2], argv[3]);
        return 2;
    }
    fprintf(stderr, "usage: pgv_selftest in|recv <type> <literal> | fn <name> <type> <a> [<b>]\n");
    return 2;
}
