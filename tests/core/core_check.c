/*
 * Links against libfyxjn_core.a alone: proves the core engine builds and runs with no
 * network code, no runtime layer and no vendor/mongoose.
 */
#include "fyxjn.h"
#include "fyxjn_query.h"
#include "fyxjn_schema.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

#define EXPECT(cond)                                                     \
    do {                                                                 \
        if (!(cond)) {                                                   \
            failures++;                                                  \
            printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                \
    } while (0)

int main(void) {
    EXPECT(strcmp(fyxjn_version(), FYXJN_VERSION) == 0);
    EXPECT(strstr(fyxjn_build_features(), "http") == NULL);

    fyxjn_result r = fyxjn_parse("{\"b\":[1,2,3],\"a\":\"x\"}");
    EXPECT(r.is_valid);
    if (r.is_valid) {
        char* out = fyxjn_serialize(r.root);
        EXPECT(out != NULL && strcmp(out, "{\"b\":[1,2,3],\"a\":\"x\"}") == 0);
        free(out);
        EXPECT(strcmp(fyxjn_path_string(r.root, "a", "?"), "x") == 0);
        fyxjn_free_value(r.root);
    }

    fyxjn_result bad = fyxjn_parse("{\"a\":");
    EXPECT(!bad.is_valid);

    printf("core-only check: %s (FyxJn %s, features: %s)\n", failures ? "FAILED" : "ok",
           fyxjn_version(), fyxjn_build_features());
    return failures ? 1 : 0;
}
