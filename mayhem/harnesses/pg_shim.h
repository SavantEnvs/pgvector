/*
 * pg_shim.h — the minimal PostgreSQL backend environment pgvector's type code (src/vector.c,
 * halfvec.c, sparsevec.c, bitvec.c and the *utils.c kernels) needs to run outside a server, plus
 * helpers the drivers use to call its SQL-callable (PG_FUNCTION_INFO_V1) entry points the way the
 * executor does.
 *
 * Error model: like a backend with no transaction to abort, ereport(ERROR) ends the process
 * (exit status 1) after printing the message. The fuzz targets are therefore file-input AFL
 * targets (one input per process); no setjmp/longjmp is involved.
 */
#ifndef PGV_PG_SHIM_H
#define PGV_PG_SHIM_H

#include "postgres.h"
#include "fmgr.h"
#include "lib/stringinfo.h"
#include "utils/array.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* port.h redirects the printf family and qsort to PostgreSQL's src/port copies (in the server
 * binary); the drivers and the shim use libc's. */
#undef printf
#undef fprintf
#undef snprintf
#undef vsnprintf
#undef vfprintf
#undef sprintf
#undef vsprintf
#undef qsort

/* SQL-callable functions of the extension (it has no header declaring them). */
#define PGV_FN(name) extern Datum name(PG_FUNCTION_ARGS)
PGV_FN(vector_in); PGV_FN(vector_out); PGV_FN(vector_typmod_in); PGV_FN(vector_recv);
PGV_FN(vector_send); PGV_FN(vector); PGV_FN(array_to_vector); PGV_FN(vector_to_float4);
PGV_FN(halfvec_to_vector); PGV_FN(l2_distance); PGV_FN(vector_l2_squared_distance);
PGV_FN(inner_product); PGV_FN(vector_negative_inner_product); PGV_FN(cosine_distance);
PGV_FN(vector_spherical_distance); PGV_FN(l1_distance); PGV_FN(vector_dims); PGV_FN(vector_norm);
PGV_FN(l2_normalize); PGV_FN(vector_add); PGV_FN(vector_sub); PGV_FN(vector_mul);
PGV_FN(vector_concat); PGV_FN(binary_quantize); PGV_FN(subvector); PGV_FN(vector_cmp);
PGV_FN(vector_accum); PGV_FN(vector_combine); PGV_FN(vector_avg); PGV_FN(sparsevec_to_vector);
PGV_FN(halfvec_in); PGV_FN(halfvec_out); PGV_FN(halfvec_typmod_in); PGV_FN(halfvec_recv);
PGV_FN(halfvec_send); PGV_FN(halfvec); PGV_FN(array_to_halfvec); PGV_FN(halfvec_to_float4);
PGV_FN(vector_to_halfvec); PGV_FN(halfvec_l2_distance); PGV_FN(halfvec_l2_squared_distance);
PGV_FN(halfvec_inner_product); PGV_FN(halfvec_negative_inner_product);
PGV_FN(halfvec_cosine_distance); PGV_FN(halfvec_spherical_distance); PGV_FN(halfvec_l1_distance);
PGV_FN(halfvec_vector_dims); PGV_FN(halfvec_l2_norm); PGV_FN(halfvec_l2_normalize);
PGV_FN(halfvec_add); PGV_FN(halfvec_sub); PGV_FN(halfvec_mul); PGV_FN(halfvec_concat);
PGV_FN(halfvec_binary_quantize); PGV_FN(halfvec_subvector); PGV_FN(halfvec_cmp);
PGV_FN(halfvec_accum); PGV_FN(halfvec_avg); PGV_FN(sparsevec_to_halfvec);
PGV_FN(sparsevec_in); PGV_FN(sparsevec_out); PGV_FN(sparsevec_typmod_in); PGV_FN(sparsevec_recv);
PGV_FN(sparsevec_send); PGV_FN(sparsevec); PGV_FN(vector_to_sparsevec);
PGV_FN(halfvec_to_sparsevec); PGV_FN(array_to_sparsevec); PGV_FN(sparsevec_l2_distance);
PGV_FN(sparsevec_l2_squared_distance); PGV_FN(sparsevec_inner_product);
PGV_FN(sparsevec_negative_inner_product); PGV_FN(sparsevec_cosine_distance);
PGV_FN(sparsevec_l1_distance); PGV_FN(sparsevec_l2_norm); PGV_FN(sparsevec_l2_normalize);
PGV_FN(sparsevec_cmp);
PGV_FN(hamming_distance); PGV_FN(jaccard_distance);

/* Call fn(args...) through a FunctionCallInfo, as the executor does (no NULL arguments). A NULL
 * result is reported through *isnull when isnull != NULL, else it is an error. */
Datum shim_call(PGFunction fn, int nargs, const Datum *args, bool *isnull);
#define CALL1(fn, a) shim_call((fn), 1, (Datum[]){(a)}, NULL)
#define CALL2(fn, a, b) shim_call((fn), 2, (Datum[]){(a), (b)}, NULL)
#define CALL3(fn, a, b, c) shim_call((fn), 3, (Datum[]){(a), (b), (c)}, NULL)

/* Load the extension (_PG_init), once. shim_read_input calls it. */
void shim_init(void);

/* Read the whole input: argv[1] if given, else stdin. Exits 2 on an I/O error. The buffer has a
 * trailing NUL not counted in *len. */
uint8_t *shim_read_input(int argc, char **argv, size_t *len);

/* A palloc'd NUL-terminated copy of p[0..n). */
char *shim_cstring(const uint8_t *p, size_t n);

/* Output a value through its type's *_out function and print it on its own line. */
void shim_print(PGFunction outfn, Datum v);

/* The binary wire round trip PostgreSQL does for COPY BINARY: send, then recv the bytes. */
Datum shim_send_recv(PGFunction sendfn, PGFunction recvfn, Datum v, int32 typmod);

/* A typmod array as the parser builds for `vector(n)`: cstring[] of the given text. */
ArrayType *shim_cstring_array(const char *s);

#endif
