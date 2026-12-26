/*
 * Heuristic JSON repair ("fuzzy parsing").
 *
 * Turns almost-JSON into valid JSON instead of rejecting a critical
 * transaction for a cosmetic mistake: comments, single quotes, unquoted
 * keys and values, missing or trailing commas, missing colons, unclosed
 * strings and brackets, Python/JavaScript literals (True, None, undefined,
 * NaN), sloppy numbers (+1, .5, 007, 0x1F), raw control characters,
 * mismatched brackets and Markdown code fences.
 */
#ifndef FYXJN_REPAIR_H
#define FYXJN_REPAIR_H

#include "fyxjn.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FYXJN_FIX_COMMENT        (1u << 0)
#define FYXJN_FIX_QUOTES         (1u << 1)
#define FYXJN_FIX_UNQUOTED_KEY   (1u << 2)
#define FYXJN_FIX_TRAILING_COMMA (1u << 3)
#define FYXJN_FIX_MISSING_COMMA  (1u << 4)
#define FYXJN_FIX_MISSING_COLON  (1u << 5)
#define FYXJN_FIX_UNCLOSED       (1u << 6)
#define FYXJN_FIX_LITERAL        (1u << 7)
#define FYXJN_FIX_NUMBER         (1u << 8)
#define FYXJN_FIX_ESCAPE         (1u << 9)
#define FYXJN_FIX_GARBAGE        (1u << 10)
#define FYXJN_FIX_MISSING_VALUE  (1u << 11)
#define FYXJN_FIX_TRAILING_DATA  (1u << 12)
#define FYXJN_FIX_BRACKET        (1u << 13)
#define FYXJN_FIX_BOM            (1u << 14)
#define FYXJN_FIX_CODE_FENCE     (1u << 15)
#define FYXJN_FIX_KIND_COUNT     16

typedef struct {
    int fixes;      /* Number of individual corrections */
    unsigned kinds; /* Bitmask of FYXJN_FIX_* */
} fyxjn_repair_report;

/* Returns repaired, compact JSON (caller frees) or NULL when nothing is salvageable. */
char* fyxjn_repair(const char* text, size_t len, size_t* out_len, fyxjn_repair_report* report);

/* Repairs then parses. */
fyxjn_result fyxjn_parse_lenient(const char* text, size_t len, fyxjn_repair_report* report);

const char* fyxjn_repair_kind_name(unsigned kind_bit); /* "trailing_comma" */
fyxjn_value* fyxjn_repair_report_to_value(const fyxjn_repair_report* report);

#ifdef __cplusplus
}
#endif

#endif
