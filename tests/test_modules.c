#include "../include/fyxjn.h"
#include "../include/fyxjn_gate.h"
#include "../include/fyxjn_map.h"
#include "../include/fyxjn_msgpack.h"
#include "../include/fyxjn_patch.h"
#include "../include/fyxjn_query.h"
#include "../include/fyxjn_reliability.h"
#include "../include/fyxjn_repair.h"
#include "../include/fyxjn_sax.h"
#include "../include/fyxjn_schema.h"
#include "../include/fyxjn_view.h"
#include "test.h"

#include <stdlib.h>

/* --- Struct mapping --- */

typedef struct {
    char city[16];
    int zip;
} Address;

typedef struct {
    int id;
    char* name;
    double score;
    bool active;
    int64_t big;
    Address address;
    fyxjn_value* tags;
} User;

static const fyxjn_field address_fields[] = {
    FYXJN_FIELD_STRBUF(Address, city, "city", true),
    FYXJN_FIELD_INT(Address, zip, "zip", false),
};

static const fyxjn_field user_fields[] = {
    FYXJN_FIELD_INT(User, id, "id", true),
    FYXJN_FIELD_STRING(User, name, "name", true),
    FYXJN_FIELD_DOUBLE(User, score, "score", false),
    FYXJN_FIELD_BOOL(User, active, "active", false),
    FYXJN_FIELD_INT64(User, big, "big", false),
    FYXJN_FIELD_OBJECT(User, address, "address", false, address_fields),
    FYXJN_FIELD_VALUE(User, tags, "tags", false),
};

static void test_map(void) {
    User u;
    memset(&u, 0, sizeof(u));
    fyxjn_error err;
    const char* json = "{\"id\":7,\"name\":\"Ada\",\"score\":9.5,\"active\":true,\"big\":9007199254740991,"
                       "\"address\":{\"city\":\"Kinshasa\",\"zip\":243},\"tags\":[\"a\",\"b\"]}";
    CHECK(fyxjn_map_parse(json, user_fields, FYXJN_FIELDS_COUNT(user_fields), &u, &err));
    CHECK(u.id == 7 && u.score == 9.5 && u.active && u.big == 9007199254740991LL);
    CHECK_STR(u.name, "Ada");
    CHECK_STR(u.address.city, "Kinshasa");
    CHECK(u.address.zip == 243);
    CHECK(u.tags && u.tags->as.array.count == 2);
    char* back = fyxjn_struct_to_json(&u, user_fields, FYXJN_FIELDS_COUNT(user_fields), 0);
    fyxjn_result a = fyxjn_parse(json), b = fyxjn_parse(back);
    CHECK(a.is_valid && b.is_valid && fyxjn_equals(a.root, b.root));
    fyxjn_free_value(a.root);
    fyxjn_free_value(b.root);
    free(back);
    fyxjn_map_free(&u, user_fields, FYXJN_FIELDS_COUNT(user_fields));
    CHECK(u.name == NULL && u.tags == NULL);

    memset(&u, 0, sizeof(u));
    CHECK(!fyxjn_map_parse("{\"id\":1}", user_fields, FYXJN_FIELDS_COUNT(user_fields), &u, &err));
    CHECK(err.code == FYXJN_ERR_MISSING_FIELD && strstr(err.message, "name"));
    CHECK(!fyxjn_map_parse("{\"id\":1.5,\"name\":\"x\"}", user_fields, FYXJN_FIELDS_COUNT(user_fields), &u, &err));
    CHECK(err.code == FYXJN_ERR_TYPE_MISMATCH);
    fyxjn_map_free(&u, user_fields, FYXJN_FIELDS_COUNT(user_fields));
    CHECK(!fyxjn_map_parse("{\"id\":1,\"name\":\"x\",\"address\":{\"city\":\"a very long city name\"}}", user_fields,
                          FYXJN_FIELDS_COUNT(user_fields), &u, &err));
    CHECK(err.code == FYXJN_ERR_STRING_LIMIT && strstr(err.message, "address.city"));
    fyxjn_map_free(&u, user_fields, FYXJN_FIELDS_COUNT(user_fields));

    fyxjn_result s = fyxjn_parse("{\"id\":1,\"profile\":{\"nick\":\"x\",\"ratio\":0.5},\"list\":[1]}");
    char* code = fyxjn_generate_struct(s.root, "Account");
    CHECK(code && strstr(code, "} AccountProfile;") && strstr(code, "FYXJN_FIELD_OBJECT(Account, profile, \"profile\", true, AccountProfile_fields)"));
    CHECK(code && strstr(code, "double ratio;") && strstr(code, "fyxjn_value* list;"));
    free(code);
    fyxjn_free_value(s.root);
}

/* --- Schema --- */

static void test_schema(void) {
    const char* schema =
        "{\"type\":\"object\",\"required\":[\"name\",\"age\"],\"additionalProperties\":false,"
        "\"properties\":{\"name\":{\"type\":\"string\",\"minLength\":2},"
        "\"age\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":150},"
        "\"email\":{\"type\":\"string\",\"format\":\"email\"},"
        "\"tags\":{\"type\":\"array\",\"items\":{\"type\":\"string\"},\"uniqueItems\":true,\"maxItems\":3},"
        "\"role\":{\"enum\":[\"admin\",\"user\"]},"
        "\"id\":{\"$ref\":\"#/$defs/uuid\"}},"
        "\"$defs\":{\"uuid\":{\"type\":\"string\",\"format\":\"uuid\"}}}";
    fyxjn_schema_report rep;
    fyxjn_error err;
    CHECK(fyxjn_schema_validate_json(schema, "{\"name\":\"Ada\",\"age\":36,\"email\":\"ada@example.org\",\"tags\":[\"x\"],"
                                            "\"role\":\"admin\",\"id\":\"123e4567-e89b-12d3-a456-426614174000\"}", &rep, &err));
    CHECK(rep.total == 0);
    CHECK(!fyxjn_schema_validate_json(schema, "{\"name\":\"A\",\"age\":-1.5,\"email\":\"nope\",\"tags\":[\"x\",\"x\"],"
                                             "\"role\":\"root\",\"id\":\"bad\",\"extra\":1}", &rep, &err));
    CHECK(rep.total >= 7);
    bool saw_min = false, saw_extra = false;
    for (int i = 0; i < rep.count; i++) {
        if (!strcmp(rep.issues[i].keyword, "minLength") && !strcmp(rep.issues[i].path, "$.name")) saw_min = true;
        if (!strcmp(rep.issues[i].keyword, "additionalProperties")) saw_extra = true;
    }
    CHECK(saw_min && saw_extra);
    CHECK(!fyxjn_schema_validate_json(schema, "{\"name\":\"Ada\"}", &rep, &err));
    CHECK(rep.count == 1 && !strcmp(rep.issues[0].keyword, "required"));
    CHECK(fyxjn_schema_validate_json("{\"anyOf\":[{\"type\":\"string\"},{\"type\":\"number\"}]}", "3", NULL, &err));
    CHECK(!fyxjn_schema_validate_json("{\"oneOf\":[{\"type\":\"number\"},{\"type\":\"integer\"}]}", "3", NULL, &err));
    CHECK(fyxjn_schema_validate_json("{\"not\":{\"type\":\"null\"}}", "1", NULL, &err));
    CHECK(fyxjn_schema_validate_json("{\"if\":{\"minimum\":10},\"then\":{\"multipleOf\":5},\"else\":{\"maximum\":3}}", "15", NULL, &err));
    CHECK(!fyxjn_schema_validate_json("{\"if\":{\"minimum\":10},\"then\":{\"multipleOf\":5},\"else\":{\"maximum\":3}}", "7", NULL, &err));
}

/* --- JSONPath --- */

static const char* store =
    "{\"store\":{\"book\":["
    "{\"category\":\"fiction\",\"author\":\"Camus\",\"title\":\"L'Etranger\",\"price\":8.95},"
    "{\"category\":\"fiction\",\"author\":\"Tolkien\",\"title\":\"LOTR\",\"price\":22.99,\"isbn\":\"0-395\"},"
    "{\"category\":\"science\",\"author\":\"Hawking\",\"title\":\"A Brief History\",\"price\":12.5}],"
    "\"bicycle\":{\"color\":\"red\",\"price\":19.95}}}";

static void test_query(void) {
    fyxjn_result r = fyxjn_parse(store);
    fyxjn_error err;
    CHECK(fyxjn_query_count(r.root, "$.store.book[*].author", &err) == 3);
    CHECK(fyxjn_query_count(r.root, "$..price", &err) == 4);
    const fyxjn_value* first = fyxjn_query_first(r.root, "$.store.book[?(@.price < 10)].title", &err);
    CHECK(first && !strcmp(first->as.string, "L'Etranger"));
    CHECK(fyxjn_query_count(r.root, "$..book[?(@.isbn)]", &err) == 1);
    CHECK(fyxjn_query_count(r.root, "$..book[?(@.category == 'fiction' && @.price > 10)]", &err) == 1);
    CHECK(fyxjn_query_count(r.root, "$..book[?(@.author == 'Camus' || @.author == 'Hawking')]", &err) == 2);
    CHECK(fyxjn_query_count(r.root, "$..book[?(!(@.price > 10))]", &err) == 1);
    first = fyxjn_query_first(r.root, "$.store.book[-1].author", &err);
    CHECK(first && !strcmp(first->as.string, "Hawking"));
    CHECK(fyxjn_query_count(r.root, "$.store.book[0:2]", &err) == 2);
    first = fyxjn_query_first(r.root, "$.store.book[::-1].author", &err);
    CHECK(first && !strcmp(first->as.string, "Hawking"));
    CHECK(fyxjn_query_count(r.root, "$['store']['bicycle']['color']", &err) == 1);
    CHECK(fyxjn_query_count(r.root, "$.store.book[0,2].title", &err) == 2);
    CHECK(fyxjn_query_count(r.root, "$.store.*", &err) == 2);
    CHECK(fyxjn_query_count(r.root, "$..book[?(@.price > $.store.bicycle.price)]", &err) == 1);
    fyxjn_value* all = fyxjn_query(r.root, "$..author", &err);
    CHECK(all && all->as.array.count == 3);
    fyxjn_free_value(all);
    CHECK(fyxjn_query(r.root, "$.store[", &err) == NULL && err.code == FYXJN_ERR_INVALID_QUERY);
    fyxjn_free_value(r.root);
}

/* --- Patch / diff --- */

static void test_patch(void) {
    fyxjn_result a = fyxjn_parse("{\"name\":\"Ada\",\"langs\":[\"c\",\"go\"],\"meta\":{\"v\":1,\"old\":true},\"a/b\":1}");
    fyxjn_result b = fyxjn_parse("{\"name\":\"Ada L.\",\"langs\":[\"c\",\"go\",\"rust\"],\"meta\":{\"v\":2},\"new\":null,\"a/b\":1}");
    CHECK(fyxjn_pointer_get(a.root, "/langs/1") && !strcmp(fyxjn_pointer_get(a.root, "/langs/1")->as.string, "go"));
    CHECK(fyxjn_pointer_get(a.root, "/a~1b") != NULL);
    CHECK(fyxjn_pointer_get(a.root, "") == a.root);
    fyxjn_value* patch = fyxjn_diff(a.root, b.root);
    CHECK(patch && patch->as.array.count == 5);
    fyxjn_value* doc = fyxjn_clone(a.root);
    fyxjn_error err;
    CHECK(fyxjn_patch_apply(&doc, patch, &err));
    CHECK(fyxjn_equals(doc, b.root));
    fyxjn_free_value(doc);
    fyxjn_free_value(patch);

    fyxjn_value* md = fyxjn_merge_diff(a.root, b.root);
    fyxjn_value* merged = fyxjn_merge_patch(fyxjn_clone(a.root), md);
    CHECK(fyxjn_equals(fyxjn_get_member(merged, "meta"), fyxjn_get_member(b.root, "meta")));
    CHECK(fyxjn_get_member(merged, "langs")->as.array.count == 3);
    fyxjn_free_value(merged);
    fyxjn_free_value(md);

    fyxjn_result ops = fyxjn_parse("[{\"op\":\"test\",\"path\":\"/name\",\"value\":\"Ada\"},"
                                 "{\"op\":\"move\",\"from\":\"/meta/v\",\"path\":\"/version\"},"
                                 "{\"op\":\"copy\",\"from\":\"/langs/0\",\"path\":\"/langs/-\"},"
                                 "{\"op\":\"remove\",\"path\":\"/meta/old\"}]");
    doc = fyxjn_clone(a.root);
    CHECK(fyxjn_patch_apply(&doc, ops.root, &err));
    CHECK(fyxjn_get_number(doc, "version") == 1);
    CHECK(fyxjn_get_member(doc, "langs")->as.array.count == 3);
    CHECK(fyxjn_get_member(fyxjn_get_member(doc, "meta"), "old") == NULL);
    fyxjn_free_value(ops.root);

    ops = fyxjn_parse("[{\"op\":\"replace\",\"path\":\"/name\",\"value\":\"X\"},{\"op\":\"test\",\"path\":\"/name\",\"value\":\"Y\"}]");
    fyxjn_value* before = fyxjn_clone(doc);
    CHECK(!fyxjn_patch_apply(&doc, ops.root, &err) && err.code == FYXJN_ERR_TEST_FAILED);
    CHECK(fyxjn_equals(before, doc)); /* Atomic: unchanged on failure */
    fyxjn_free_value(before);
    fyxjn_free_value(ops.root);
    fyxjn_free_value(doc);
    fyxjn_free_value(a.root);
    fyxjn_free_value(b.root);
}

/* --- MessagePack --- */

static void test_msgpack(void) {
    const char* json = "{\"int\":1,\"neg\":-100000,\"big\":4294967296,\"f\":0.5,\"d\":3.14159,\"s\":\"hello\","
                       "\"long\":\"0123456789012345678901234567890123456789\",\"arr\":[true,false,null],\"obj\":{}}";
    size_t n;
    fyxjn_error err;
    uint8_t* bin = fyxjn_json_to_msgpack(json, strlen(json), &n, &err);
    CHECK(bin != NULL && n < strlen(json));
    char* back = fyxjn_msgpack_to_json(bin, n, &err);
    fyxjn_result a = fyxjn_parse(json), b = fyxjn_parse(back);
    CHECK(b.is_valid && fyxjn_equals(a.root, b.root));
    fyxjn_free_value(a.root);
    fyxjn_free_value(b.root);
    free(back);
    CHECK(fyxjn_msgpack_decode(bin, n - 1, &err) == NULL && err.code == FYXJN_ERR_MSGPACK);
    free(bin);
    const uint8_t fixmap[] = {0x81, 0xA1, 'a', 0x93, 0x01, 0xFF, 0xCB, 0x40, 0x09, 0x21, 0xFB, 0x54, 0x44, 0x2D, 0x18};
    fyxjn_value* v = fyxjn_msgpack_decode(fixmap, sizeof(fixmap), &err);
    CHECK(v && fyxjn_path_number(v, "a[1]", 0) == -1);
    CHECK(v && fyxjn_path_number(v, "a[2]", 0) > 3.14159 && fyxjn_path_number(v, "a[2]", 0) < 3.1416);
    fyxjn_free_value(v);
}

/* --- Zero-copy view --- */

static void test_view(void) {
    const char* json = "{\"user\":{\"name\":\"Ada\",\"langs\":[\"c\",\"go\"],\"esc\":\"a\\nb\"},\"n\":42.5,\"ok\":true}";
    fyxjn_tok toks[32];
    fyxjn_view v;
    memset(&v, 0, sizeof(v));
    fyxjn_error err;
    CHECK(fyxjn_view_parse(&v, json, strlen(json), toks, 32, &err)); /* Zero heap allocation */
    size_t name = fyxjn_view_path(&v, "user.name");
    CHECK(name != FYXJN_VIEW_NONE && fyxjn_view_eq(&v, name, "Ada"));
    size_t len;
    const char* raw = fyxjn_view_raw(&v, name, &len);
    CHECK(raw >= json && raw < json + strlen(json) && len == 3); /* Points into the original buffer */
    CHECK(fyxjn_view_number(&v, fyxjn_view_path(&v, "n")) == 42.5);
    CHECK(fyxjn_view_bool(&v, fyxjn_view_path(&v, "ok")));
    size_t go = fyxjn_view_path(&v, "user.langs[1]");
    CHECK(fyxjn_view_eq(&v, go, "go"));
    char buf[16];
    CHECK(fyxjn_view_string(&v, fyxjn_view_path(&v, "user.esc"), buf, sizeof(buf)) == 3 && !strcmp(buf, "a\nb"));
    CHECK(fyxjn_view_eq(&v, fyxjn_view_path(&v, "user.esc"), "a\nb"));
    fyxjn_value* sub = fyxjn_view_to_value(&v, fyxjn_view_path(&v, "user"));
    CHECK(sub && fyxjn_size(fyxjn_get_member(sub, "langs")) == 2);
    fyxjn_free_value(sub);
    fyxjn_tok tiny[3];
    memset(&v, 0, sizeof(v));
    CHECK(!fyxjn_view_parse(&v, json, strlen(json), tiny, 3, &err) && err.code == FYXJN_ERR_ELEMENT_LIMIT);
    memset(&v, 0, sizeof(v));
    CHECK(fyxjn_view_parse(&v, json, strlen(json), NULL, 0, &err) && v.count > 3);
    fyxjn_view_free(&v);
    memset(&v, 0, sizeof(v));
    CHECK(!fyxjn_view_parse(&v, "{\"a\":}", 6, NULL, 0, &err));
}

/* --- SAX streaming --- */

typedef struct { int objects, numbers, docs; double sum; } sax_counts;
static bool c_obj(void* u) { ((sax_counts*)u)->objects++; return true; }
static bool c_num(void* u, double v, const char* r, size_t n) { (void)r; (void)n; ((sax_counts*)u)->numbers++; ((sax_counts*)u)->sum += v; return true; }
static bool c_doc(void* u) { ((sax_counts*)u)->docs++; return true; }

static void test_sax(void) {
    sax_counts c;
    memset(&c, 0, sizeof(c));
    fyxjn_sax_handler h;
    memset(&h, 0, sizeof(h));
    h.on_object_start = c_obj;
    h.on_number = c_num;
    h.on_document_end = c_doc;
    fyxjn_sax_options o;
    memset(&o, 0, sizeof(o));
    o.multi_document = true;
    o.max_token_size = 256;
    fyxjn_sax* s = fyxjn_sax_create(&h, &c, &o);
    const char* stream = "{\"sensor\":\"t1\",\"v\":21.5}\n{\"sensor\":\"t2\",\"v\":-3}\n{\"s\":\"\\u00e9\\ud83d\\ude00\",\"v\":1e2}\n";
    /* Feed one byte at a time: every token crosses chunk boundaries. */
    bool ok = true;
    for (size_t i = 0; ok && stream[i]; i++) ok = fyxjn_sax_feed(s, stream + i, 1);
    CHECK(ok && fyxjn_sax_finish(s));
    CHECK(c.docs == 3 && c.objects == 3 && c.numbers == 3 && c.sum == 118.5);
    CHECK(fyxjn_sax_memory(s) < 4096); /* Constant footprint */
    fyxjn_sax_destroy(s);

    fyxjn_error err;
    CHECK(fyxjn_sax_validate("[1,[2,{\"a\":[true,null]}]]", 25, NULL, &err));
    CHECK(!fyxjn_sax_validate("[1,2", 4, NULL, &err) && err.code == FYXJN_ERR_UNEXPECTED_EOF);
    CHECK(!fyxjn_sax_validate("{\"a\" 1}", 7, NULL, &err) && err.code == FYXJN_ERR_UNEXPECTED_CHAR);
    CHECK(!fyxjn_sax_validate("[\"\xc3\x28\"]", 6, NULL, &err) && err.code == FYXJN_ERR_INVALID_UTF8);
    CHECK(!fyxjn_sax_validate("{} {}", 5, NULL, &err) && err.code == FYXJN_ERR_TRAILING_DATA);
    memset(&o, 0, sizeof(o));
    o.max_depth = 3;
    CHECK(!fyxjn_sax_validate("[[[[1]]]]", 9, &o, &err) && err.code == FYXJN_ERR_DEPTH_LIMIT);
}

/* --- Repair --- */

static void check_repair(const char* in, const char* expected, unsigned kind) {
    fyxjn_repair_report rep;
    size_t n;
    char* out = fyxjn_repair(in, strlen(in), &n, &rep);
    CHECK_STR(out, expected);
    if (!out || strcmp(out, expected)) printf("      repair(%s) -> %s\n", in, out ? out : "(null)");
    CHECK(kind == 0 || (rep.kinds & kind));
    free(out);
}

static void test_repair(void) {
    check_repair("{a: 1, b: 'two', c: [1, 2,],}", "{\"a\":1,\"b\":\"two\",\"c\":[1,2]}", FYXJN_FIX_UNQUOTED_KEY);
    check_repair("{\"a\": 1 \"b\": 2}", "{\"a\":1,\"b\":2}", FYXJN_FIX_MISSING_COMMA);
    check_repair("// config\n{\"debug\": True, \"x\": None, /* c */ \"y\": undefined}", "{\"debug\":true,\"x\":null,\"y\":null}",
                 FYXJN_FIX_COMMENT | FYXJN_FIX_LITERAL);
    check_repair("{\"items\": [1, 2, {\"deep\": \"unterminated", "{\"items\":[1,2,{\"deep\":\"unterminated\"}]}", FYXJN_FIX_UNCLOSED);
    check_repair("[+1, .5, 007, 0x1F, 5.]", "[1,0.5,7,31,5]", FYXJN_FIX_NUMBER);
    check_repair("```json\n{\"ok\": true}\n```", "{\"ok\":true}", FYXJN_FIX_CODE_FENCE);
    check_repair("{\"a\" \"b\"}", "{\"a\":\"b\"}", FYXJN_FIX_MISSING_COLON);
    check_repair("{\"a\": }", "{\"a\":null}", FYXJN_FIX_MISSING_VALUE);
    check_repair("[1, 2}", "[1,2]", FYXJN_FIX_BRACKET);
    check_repair("{\"line\": \"a\nb\"}", "{\"line\":\"a\\nb\"}", FYXJN_FIX_ESCAPE);
    check_repair("{\"status\": ok}", "{\"status\":\"ok\"}", FYXJN_FIX_QUOTES);
    check_repair("{\"valid\": 1}", "{\"valid\":1}", 0);
    fyxjn_repair_report rep;
    fyxjn_result r = fyxjn_parse_lenient("{name: 'FyxJn', tags: ['fast' 'small']}", 37, &rep);
    CHECK(r.is_valid && fyxjn_size(fyxjn_get_member(r.root, "tags")) == 2 && rep.fixes > 0);
    fyxjn_free_value(r.root);
    CHECK(fyxjn_repair("   ", 3, NULL, NULL) == NULL);
}

/* --- Guardian --- */

static void test_gate(void) {
    fyxjn_gate_policy p = fyxjn_gate_policy_strict();
    fyxjn_gate_verdict v;
    const char* ok = "{\"user\":\"ada\",\"n\":[1,2,3]}";
    CHECK(fyxjn_gate_check(ok, strlen(ok), &p, &v) && v.allowed);
    CHECK(!fyxjn_gate_check("[1,2]", 5, &p, &v) && !strcmp(v.reason, "root_type"));
    char bomb[64];
    memset(bomb, '[', 30);
    memset(bomb + 30, ']', 30);
    bomb[0] = '{';
    p.require_object_root = false;
    CHECK(!fyxjn_gate_check(bomb + 1, 59, &p, &v) && !strcmp(v.reason, "depth_limit"));
    CHECK(!fyxjn_gate_check("{\"a\":\"\xc0\xaf\"}", 10, &p, &v) && !strcmp(v.reason, "invalid_utf8"));
    CHECK(!fyxjn_gate_check("{\"a\":1}\0x", 9, &p, &v) && !strcmp(v.reason, "control_char"));
    p.max_size = 8;
    CHECK(!fyxjn_gate_check(ok, strlen(ok), &p, &v) && !strcmp(v.reason, "size_limit"));
    CHECK(!fyxjn_gate_check("{\"a\":", 5, NULL, &v) && !strcmp(v.reason, "empty_or_truncated"));
    CHECK(fyxjn_gate_check("\xEF\xBB\xBF{}", 5, NULL, &v) && v.body_offset == 3);
}

/* --- Reliability --- */

static void test_reliability(void) {
    const char* json = "{\"patient\":\"x\",\"bpm\":[72,75,71],\"ok\":true}";
    fyxjn_result r = fyxjn_parse_verified(json, strlen(json), NULL);
    CHECK(r.is_valid);
    fyxjn_result plain = fyxjn_parse(json);
    CHECK(fyxjn_checksum(r.root) == fyxjn_checksum(plain.root));
    fyxjn_result bad = fyxjn_parse_verified("{\"a\":", 5, NULL);
    CHECK(!bad.is_valid && bad.error.code != FYXJN_ERR_INTEGRITY);

    fyxjn_tmr* t = fyxjn_tmr_create(r.root);
    bool repaired;
    CHECK(fyxjn_equals(fyxjn_tmr_read(t, &repaired), plain.root) && !repaired);
    fyxjn_path_number(t->replica[1], "bpm[0]", 0);
    fyxjn_array_get(fyxjn_get_member(t->replica[1], "bpm"), 0)->as.number = 999; /* Simulated bit-flip */
    const fyxjn_value* voted = fyxjn_tmr_read(t, &repaired);
    CHECK(repaired && fyxjn_equals(voted, plain.root) && fyxjn_equals(t->replica[1], plain.root) && t->repairs == 1);
    fyxjn_get_member(t->replica[0], "ok")->as.boolean = false;
    fyxjn_object_set_null(t->replica[2], "patient");
    CHECK(fyxjn_tmr_read(t, &repaired) == NULL); /* No majority left */
    fyxjn_tmr_free(t);
    fyxjn_free_value(r.root);
    fyxjn_free_value(plain.root);
}

/* Regression (found by fuzz_patch): replacing the root used an unterminated path buffer. */
static void test_diff_root_replace(void) {
    fyxjn_value* a = fyxjn_new_number(1);
    fyxjn_value* b = fyxjn_new_bool(true);
    fyxjn_value* d = fyxjn_diff(a, b);
    CHECK(d && d->as.array.count == 1);
    CHECK(d && !strcmp(fyxjn_path_string(d, "[0].op", ""), "replace"));
    CHECK(d && !strcmp(fyxjn_path_string(d, "[0].path", "?"), ""));
    fyxjn_error err;
    CHECK(d && fyxjn_patch_apply(&a, d, &err) && fyxjn_equals(a, b));
    fyxjn_free_value(d);
    fyxjn_free_value(a);
    fyxjn_free_value(b);
}

/* Regression (found by fuzz_patch): pointer tokens were capped at 511 bytes. */
static void test_patch_long_keys(void) {
    char key[601];
    for (int i = 0; i < 600; i++) key[i] = "a~/b"[i % 4];
    key[600] = '\0';
    fyxjn_value* from = fyxjn_new_object();
    fyxjn_object_set_number(from, key, 1);
    fyxjn_object_set_number(from, "keep", 2);
    fyxjn_value* to = fyxjn_new_object();
    fyxjn_object_set_number(to, "keep", 2);
    fyxjn_object_set_bool(to, key, true);
    fyxjn_value* d = fyxjn_diff(from, to);
    fyxjn_error err;
    CHECK(d && fyxjn_patch_apply(&from, d, &err) && fyxjn_equals(from, to));
    fyxjn_free_value(d);
    d = fyxjn_diff(to, NULL);
    CHECK(d == NULL);
    fyxjn_value* empty = fyxjn_new_object();
    d = fyxjn_diff(to, empty); /* remove of the long key */
    CHECK(d && fyxjn_patch_apply(&from, d, &err) && fyxjn_equals(from, empty));
    fyxjn_free_value(d);
    fyxjn_free_value(empty);
    fyxjn_free_value(from);
    fyxjn_free_value(to);
}

/* Regression (found by fuzz_msgpack): maps used as keys of maps grew exponentially. */
static void test_msgpack_container_keys(void) {
    fyxjn_error err;
    uint8_t nested[64];
    for (int i = 0; i < 40; i++) nested[i] = 0x81; /* map{ map{ map{ ... */
    nested[40] = 0xC0;
    CHECK(fyxjn_msgpack_decode(nested, 41, &err) == NULL && err.code == FYXJN_ERR_MSGPACK);
    const uint8_t array_key[] = {0x81, 0x91, 0x01, 0x02};      /* {[1]: 2} */
    CHECK(fyxjn_msgpack_decode(array_key, sizeof(array_key), &err) == NULL);
    const uint8_t scalar_keys[] = {0x83, 0x07, 0xA1, 'a', 0xC3, 0x01, 0xC0, 0x02}; /* {7:"a", true:1, nil:2} */
    fyxjn_value* v = fyxjn_msgpack_decode(scalar_keys, sizeof(scalar_keys), &err);
    CHECK(v && !strcmp(fyxjn_get_string(v, "7"), "a") && fyxjn_get_number(v, "true") == 1 &&
          fyxjn_get_number(v, "null") == 2);
    fyxjn_free_value(v);
}

void suite_modules(void) {
    RUN(test_msgpack_container_keys);
    RUN(test_patch_long_keys);
    RUN(test_diff_root_replace);
    RUN(test_map);
    RUN(test_schema);
    RUN(test_query);
    RUN(test_patch);
    RUN(test_msgpack);
    RUN(test_view);
    RUN(test_sax);
    RUN(test_repair);
    RUN(test_gate);
    RUN(test_reliability);
}
