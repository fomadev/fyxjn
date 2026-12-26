/*
 * MessagePack binary serialization: 30-50% smaller than JSON text and much
 * faster to decode. Ideal for FyxJn-to-FyxJn communication.
 */
#ifndef FYXJN_MSGPACK_H
#define FYXJN_MSGPACK_H

#include <stdint.h>

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Encodes a value. Returns a heap buffer (caller frees) and its length. */
uint8_t* fyxjn_msgpack_encode(const fyxjn_value* v, size_t* out_len);

/* Decodes a MessagePack buffer. Binary payloads become strings. */
fyxjn_value* fyxjn_msgpack_decode(const uint8_t* data, size_t len, fyxjn_error* err);

/* Converts JSON text straight to MessagePack and back. */
uint8_t* fyxjn_json_to_msgpack(const char* json, size_t len, size_t* out_len, fyxjn_error* err);
char*    fyxjn_msgpack_to_json(const uint8_t* data, size_t len, fyxjn_error* err);

#ifdef __cplusplus
}
#endif

#endif
