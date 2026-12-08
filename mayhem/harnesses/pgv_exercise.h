/* pgv_exercise.h — what every SQL consumer of a stored value of each type does with it. */
#ifndef PGV_EXERCISE_H
#define PGV_EXERCISE_H
#include "pgv_common.h"
#include "catalog/pg_type.h"

/* Output, COPY BINARY round trip, the unary functions, and the casts to the other types. */
static void
pgv_exercise(int ti, Datum v)
{
    const PgvType *t = &pgv_types[ti];
    Datum back;

    shim_print(t->out, v);
    back = shim_send_recv(t->send, t->recv, v, -1);
    shim_print(t->out, back);
    switch (ti)
    {
        case 0:
            pgv_printf8("norm", CALL1(vector_norm, v));
            pgv_printf8("dims", Float8GetDatum(DatumGetInt32(CALL1(vector_dims, v))));
            pgv_printf8("l2", CALL2(l2_distance, v, back));
            pgv_printf8("cos", CALL2(cosine_distance, v, back));
            pgv_printf8("ip", CALL2(inner_product, v, back));
            pgv_printf8("l1", CALL2(l1_distance, v, back));
            shim_print(vector_out, CALL1(l2_normalize, v));
            CALL1(binary_quantize, v);
            {
                Datum arr = CALL1(vector_to_float4, v);
                Datum again = CALL3(array_to_vector, arr, Int32GetDatum(-1), BoolGetDatum(false));
                shim_print(vector_out, again);
            }
            shim_print(sparsevec_out, CALL3(vector_to_sparsevec, v, Int32GetDatum(-1), BoolGetDatum(false)));
            shim_print(halfvec_out, CALL3(vector_to_halfvec, v, Int32GetDatum(-1), BoolGetDatum(false)));
            break;
        case 1:
            pgv_printf8("norm", CALL1(halfvec_l2_norm, v));
            pgv_printf8("l2", CALL2(halfvec_l2_distance, v, back));
            pgv_printf8("cos", CALL2(halfvec_cosine_distance, v, back));
            pgv_printf8("ip", CALL2(halfvec_inner_product, v, back));
            pgv_printf8("l1", CALL2(halfvec_l1_distance, v, back));
            shim_print(halfvec_out, CALL1(halfvec_l2_normalize, v));
            CALL1(halfvec_binary_quantize, v);
            {
                Datum arr = CALL1(halfvec_to_float4, v);
                Datum again = CALL3(array_to_halfvec, arr, Int32GetDatum(-1), BoolGetDatum(false));
                shim_print(halfvec_out, again);
            }
            shim_print(sparsevec_out, CALL3(halfvec_to_sparsevec, v, Int32GetDatum(-1), BoolGetDatum(false)));
            shim_print(vector_out, CALL3(halfvec_to_vector, v, Int32GetDatum(-1), BoolGetDatum(false)));
            break;
        case 2:
            pgv_printf8("norm", CALL1(sparsevec_l2_norm, v));
            pgv_printf8("l2", CALL2(sparsevec_l2_distance, v, back));
            pgv_printf8("cos", CALL2(sparsevec_cosine_distance, v, back));
            pgv_printf8("ip", CALL2(sparsevec_inner_product, v, back));
            pgv_printf8("l1", CALL2(sparsevec_l1_distance, v, back));
            shim_print(sparsevec_out, CALL1(sparsevec_l2_normalize, v));
            shim_print(vector_out, CALL3(sparsevec_to_vector, v, Int32GetDatum(-1), BoolGetDatum(false)));
            shim_print(halfvec_out, CALL3(sparsevec_to_halfvec, v, Int32GetDatum(-1), BoolGetDatum(false)));
            break;
    }
}
#endif
