/*
 * fuzz_vector_ops — the two-operand SQL surface of every pgvector type: distance operators
 * (<-> <#> <=> <+> and the bit <~> <%>), arithmetic (+ - *), concatenation (||), subvector(),
 * comparison (btree support), typmod casts, and the avg() aggregate's transition/combine/final
 * functions (vector_accum, vector_combine, vector_avg; halfvec_accum, halfvec_avg).
 *
 * Input: byte 0 = type (mod 4: vector, halfvec, sparsevec, bit), byte 1 = operation,
 * bytes 2-5 / 6-9 = two int32 arguments (little-endian: subvector start/count, cast typmod),
 * rest = the two operands separated by the first '\n': text literals parsed by the type's input
 * function, or for bit the raw bytes of each bit string (bit length = 8 * bytes - (arg1 & 7)).
 * One input per process (AFL file input): ereport(ERROR) on a rejected value exits(1).
 */
#include "pgv_common.h"

#include <string.h>

#include "catalog/pg_type.h"
#include "utils/varbit.h"
#include "varatt.h"

static int32
le32(const uint8_t *p)
{
    return (int32) ((uint32) p[0] | ((uint32) p[1] << 8) | ((uint32) p[2] << 16) | ((uint32) p[3] << 24));
}

static Datum
make_bit(const uint8_t *p, size_t n, int32 trim)
{
    Size sz = VARBITTOTALLEN(n * 8);
    VarBit *b = palloc0(sz);
    int bitlen = (int) (n * 8) - (n ? (trim & 7) : 0);

    SET_VARSIZE(b, sz);
    VARBITLEN(b) = bitlen;
    memcpy(VARBITS(b), p, n);
    /* varbit keeps the pad bits after VARBITLEN zero (bit_in / VARBIT_PAD). */
    if (n && (bitlen & 7))
        VARBITS(b)[n - 1] &= (bits8) (0xFF << (8 - (bitlen & 7)));
    return PointerGetDatum(b);
}

/* The avg() aggregate's initial state, '{0}'::float8[]. */
static Datum
init_state(void)
{
    Datum zero = Float8GetDatum(0.0);
    return PointerGetDatum(construct_array(&zero, 1, FLOAT8OID, sizeof(float8), FLOAT8PASSBYVAL, TYPALIGN_DOUBLE));
}

int
main(int argc, char **argv)
{
    size_t n, la;
    uint8_t *in = shim_read_input(argc, argv, &n);
    int type, op;
    int32 i1, i2;
    uint8_t *rest, *nl;
    Datum a, b;

    if (n < 10)
        return 0;
    type = in[0] % 4;
    op = in[1];
    i1 = le32(in + 2);
    i2 = le32(in + 6);
    rest = in + 10;
    n -= 10;
    nl = memchr(rest, '\n', n);
    la = nl ? (size_t) (nl - rest) : n;

    if (type == 3)
    {
        a = make_bit(rest, la, i1);
        b = nl ? make_bit(nl + 1, n - la - 1, i2) : a;
        if (op % 2 == 0)
            pgv_printf8("hamming", CALL2(hamming_distance, a, b));
        else
            pgv_printf8("jaccard", CALL2(jaccard_distance, a, b));
        return 0;
    }

    a = pgv_in(&pgv_types[type], shim_cstring(rest, la), -1);
    b = nl ? pgv_in(&pgv_types[type], shim_cstring(nl + 1, n - la - 1), -1) : a;

    if (type == 0)
    {
        switch (op % 16)
        {
            case 0: pgv_printf8("l2", CALL2(l2_distance, a, b)); break;
            case 1: pgv_printf8("l2sq", CALL2(vector_l2_squared_distance, a, b)); break;
            case 2: pgv_printf8("ip", CALL2(inner_product, a, b)); break;
            case 3: pgv_printf8("nip", CALL2(vector_negative_inner_product, a, b)); break;
            case 4: pgv_printf8("cos", CALL2(cosine_distance, a, b)); break;
            case 5: pgv_printf8("sph", CALL2(vector_spherical_distance, a, b)); break;
            case 6: pgv_printf8("l1", CALL2(l1_distance, a, b)); break;
            case 7: shim_print(vector_out, CALL2(vector_add, a, b)); break;
            case 8: shim_print(vector_out, CALL2(vector_sub, a, b)); break;
            case 9: shim_print(vector_out, CALL2(vector_mul, a, b)); break;
            case 10: shim_print(vector_out, CALL2(vector_concat, a, b)); break;
            case 11: shim_print(vector_out, CALL3(subvector, a, Int32GetDatum(i1), Int32GetDatum(i2))); break;
            case 12: printf("cmp %d\n", DatumGetInt32(CALL2(vector_cmp, a, b))); break;
            case 13: shim_print(vector_out, CALL3(vector, a, Int32GetDatum(i1), BoolGetDatum(true))); break;
            default:
            {
                Datum s1 = CALL2(vector_accum, init_state(), a);
                Datum s2 = CALL2(vector_accum, init_state(), b);
                Datum s = CALL2(vector_combine, s1, s2);
                bool isnull;
                Datum r;
                s = CALL2(vector_accum, s, a);
                r = shim_call(vector_avg, 1, &s, &isnull);
                if (!isnull)
                    shim_print(vector_out, r);
                break;
            }
        }
    }
    else if (type == 1)
    {
        switch (op % 16)
        {
            case 0: pgv_printf8("l2", CALL2(halfvec_l2_distance, a, b)); break;
            case 1: pgv_printf8("l2sq", CALL2(halfvec_l2_squared_distance, a, b)); break;
            case 2: pgv_printf8("ip", CALL2(halfvec_inner_product, a, b)); break;
            case 3: pgv_printf8("nip", CALL2(halfvec_negative_inner_product, a, b)); break;
            case 4: pgv_printf8("cos", CALL2(halfvec_cosine_distance, a, b)); break;
            case 5: pgv_printf8("sph", CALL2(halfvec_spherical_distance, a, b)); break;
            case 6: pgv_printf8("l1", CALL2(halfvec_l1_distance, a, b)); break;
            case 7: shim_print(halfvec_out, CALL2(halfvec_add, a, b)); break;
            case 8: shim_print(halfvec_out, CALL2(halfvec_sub, a, b)); break;
            case 9: shim_print(halfvec_out, CALL2(halfvec_mul, a, b)); break;
            case 10: shim_print(halfvec_out, CALL2(halfvec_concat, a, b)); break;
            case 11: shim_print(halfvec_out, CALL3(halfvec_subvector, a, Int32GetDatum(i1), Int32GetDatum(i2))); break;
            case 12: printf("cmp %d\n", DatumGetInt32(CALL2(halfvec_cmp, a, b))); break;
            case 13: shim_print(halfvec_out, CALL3(halfvec, a, Int32GetDatum(i1), BoolGetDatum(true))); break;
            default:
            {
                Datum s = CALL2(halfvec_accum, init_state(), a);
                bool isnull;
                Datum r;
                s = CALL2(halfvec_accum, s, b);
                s = CALL2(vector_combine, s, CALL2(halfvec_accum, init_state(), a));
                r = shim_call(halfvec_avg, 1, &s, &isnull);
                if (!isnull)
                    shim_print(halfvec_out, r);
                break;
            }
        }
    }
    else
    {
        switch (op % 8)
        {
            case 0: pgv_printf8("l2", CALL2(sparsevec_l2_distance, a, b)); break;
            case 1: pgv_printf8("l2sq", CALL2(sparsevec_l2_squared_distance, a, b)); break;
            case 2: pgv_printf8("ip", CALL2(sparsevec_inner_product, a, b)); break;
            case 3: pgv_printf8("nip", CALL2(sparsevec_negative_inner_product, a, b)); break;
            case 4: pgv_printf8("cos", CALL2(sparsevec_cosine_distance, a, b)); break;
            case 5: pgv_printf8("l1", CALL2(sparsevec_l1_distance, a, b)); break;
            case 6: printf("cmp %d\n", DatumGetInt32(CALL2(sparsevec_cmp, a, b))); break;
            default: shim_print(sparsevec_out, CALL3(sparsevec, a, Int32GetDatum(i1), BoolGetDatum(true))); break;
        }
    }
    return 0;
}
