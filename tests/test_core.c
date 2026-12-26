#include "../include/fyxjn.h"
#include "../include/fyxjn_log.h"
#include "test.h"

#include <stdlib.h>

static void test_empty_object(void) {
    fyxjn_result res = fyxjn_parse("{}");
    CHECK(res.is_valid);
    CHECK(res.root && res.root->type == FYXJN_OBJECT && res.root->as.object.count == 0);
    fyxjn_free_value(res.root);
}

static void test_scalars(void) {
    fyxjn_result r = fyxjn_parse("{\"n\": -12.5e2, \"i\": 42, \"t\": true, \"f\": false, \"z\": null, \"s\": \"hi\"}");
    CHECK(r.is_valid);
    CHECK(fyxjn_get_number(r.root, "n") == -1250.0);
    CHECK(fyxjn_get_int(r.root, "i") == 42);
    CHECK(fyxjn_get_bool(r.root, "t") == true);
    CHECK(fyxjn_get_bool(r.root, "f") == false);
    CHECK(fyxjn_get_member(r.root, "z")->type == FYXJN_NULL);
    CHECK_STR(fyxjn_get_string(r.root, "s"), "hi");
    fyxjn_free_value(r.root);
}

static void test_escapes_and_unicode(void) {
    fyxjn_result r = fyxjn_parse("[\"a\\\"b\\\\c\\n\", \"\\u00e9\\u20ac\", \"\\ud83d\\ude00\", \"caf\xc3\xa9\"]");
    CHECK(r.is_valid);
    CHECK_STR(fyxjn_array_get(r.root, 0)->as.string, "a\"b\\c\n");
    CHECK_STR(fyxjn_array_get(r.root, 1)->as.string, "\xc3\xa9\xe2\x82\xac");
    CHECK_STR(fyxjn_array_get(r.root, 2)->as.string, "\xf0\x9f\x98\x80");
    CHECK_STR(fyxjn_array_get(r.root, 3)->as.string, "caf\xc3\xa9");
    char* out = fyxjn_serialize(r.root);
    CHECK_STR(out, "[\"a\\\"b\\\\c\\n\",\"\xc3\xa9\xe2\x82\xac\",\"\xf0\x9f\x98\x80\",\"caf\xc3\xa9\"]");
    free(out);
    fyxjn_serialize_options o = {0, false, true};
    out = fyxjn_serialize_ex(r.root, &o, NULL);
    CHECK(out && strstr(out, "\\ud83d\\ude00") != NULL);
    free(out);
    fyxjn_free_value(r.root);
}

static void test_errors_have_positions(void) {
    fyxjn_result r = fyxjn_parse("{\n  \"a\": 1,\n  \"b\": tru\n}");
    CHECK(!r.is_valid);
    CHECK(r.root == NULL);
    CHECK(r.error.code == FYXJN_ERR_INVALID_LITERAL);
    CHECK(r.error.line == 3);
    CHECK(r.error.column == 8);
    CHECK(r.error_msg != NULL);

    r = fyxjn_parse("[1, 2");
    CHECK(r.error.code == FYXJN_ERR_UNEXPECTED_EOF);
    r = fyxjn_parse("{\"a\":1} x");
    CHECK(r.error.code == FYXJN_ERR_TRAILING_DATA);
    r = fyxjn_parse("[01]");
    CHECK(!r.is_valid);
    r = fyxjn_parse("\"bad \\x escape\"");
    CHECK(r.error.code == FYXJN_ERR_INVALID_ESCAPE);
    r = fyxjn_parse("\"\xff\"");
    CHECK(r.error.code == FYXJN_ERR_INVALID_UTF8);
    r = fyxjn_parse("\"tab\there\"");
    CHECK(r.error.code == FYXJN_ERR_CONTROL_CHAR);
    r = fyxjn_parse("\"\\ud800\"");
    CHECK(r.error.code == FYXJN_ERR_INVALID_UNICODE);
    r = fyxjn_parse(NULL);
    CHECK(r.error.code == FYXJN_ERR_NULL_INPUT);
    CHECK_STR(fyxjn_error_name(FYXJN_ERR_DEPTH_LIMIT), "DEPTH_LIMIT");
}

static void test_jdos_limits(void) {
    char deep[2100];
    for (int i = 0; i < 1000; i++) deep[i] = '[';
    for (int i = 0; i < 1000; i++) deep[1000 + i] = ']';
    deep[2000] = '\0';
    fyxjn_result r = fyxjn_parse(deep);
    CHECK(!r.is_valid && r.error.code == FYXJN_ERR_DEPTH_LIMIT);

    fyxjn_parse_options o = fyxjn_parse_options_default();
    o.max_depth = 2000;
    r = fyxjn_parse_ex(deep, strlen(deep), &o);
    CHECK(r.is_valid);
    fyxjn_free_value(r.root);

    o = fyxjn_parse_options_default();
    o.max_elements = 3;
    r = fyxjn_parse_ex("[1,2,3,4]", 9, &o);
    CHECK(r.error.code == FYXJN_ERR_ELEMENT_LIMIT);
    o.max_elements = 0;
    o.max_string_length = 4;
    r = fyxjn_parse_ex("\"hello\"", 7, &o);
    CHECK(r.error.code == FYXJN_ERR_STRING_LIMIT);
    o.max_string_length = 0;
    o.max_input_size = 4;
    r = fyxjn_parse_ex("[1,2,3]", 7, &o);
    CHECK(r.error.code == FYXJN_ERR_SIZE_LIMIT);
    o.max_input_size = 0;
    o.flags = FYXJN_PARSE_REJECT_DUPLICATE_KEYS;
    r = fyxjn_parse_ex("{\"a\":1,\"a\":2}", 13, &o);
    CHECK(r.error.code == FYXJN_ERR_DUPLICATE_KEY);
}

static void test_relaxed_mode(void) {
    const char* txt = "{ // comment\n \"a\": [1, 2,], /* block */ \"b\": 2, }";
    fyxjn_result r = fyxjn_parse(txt);
    CHECK(!r.is_valid);
    fyxjn_parse_options o = fyxjn_parse_options_default();
    o.flags = FYXJN_PARSE_RELAXED;
    r = fyxjn_parse_ex(txt, strlen(txt), &o);
    CHECK(r.is_valid);
    CHECK(fyxjn_size(fyxjn_get_member(r.root, "a")) == 2);
    fyxjn_free_value(r.root);
}

static void test_builder_and_path(void) {
    fyxjn_value* root = fyxjn_new_object();
    fyxjn_value* user = fyxjn_new_object();
    fyxjn_object_set_string(user, "name", "Ada");
    fyxjn_object_set_number(user, "age", 36);
    fyxjn_value* tags = fyxjn_new_array();
    for (int i = 0; i < 10; i++) fyxjn_array_push(tags, fyxjn_new_number(i));
    fyxjn_object_set(user, "tags", tags);
    fyxjn_object_set(root, "user", user);
    CHECK_STR(fyxjn_path_string(root, "user.name", NULL), "Ada");
    CHECK(fyxjn_path_number(root, "user.tags[9]", -1) == 9);
    CHECK(fyxjn_path_number(root, "user.tags[-1]", -1) == 9);
    CHECK(fyxjn_get_path(root, "user.missing") == NULL);
    CHECK(fyxjn_path_bool(root, "user.name", true) == true);
    fyxjn_object_set_string(user, "name", "Grace");
    CHECK_STR(fyxjn_path_string(root, "$.user.name", NULL), "Grace");
    CHECK(fyxjn_array_insert(tags, 0, fyxjn_new_string("first")));
    CHECK(fyxjn_size(tags) == 11);
    CHECK(fyxjn_array_remove(tags, 0));
    CHECK(fyxjn_object_remove(user, "age"));
    CHECK(fyxjn_get_member(user, "age") == NULL);

    fyxjn_value* copy = fyxjn_clone(root);
    CHECK(fyxjn_equals(root, copy));
    fyxjn_object_set_bool(copy, "extra", true);
    CHECK(!fyxjn_equals(root, copy));
    fyxjn_free_value(copy);
    fyxjn_free_value(root);
}

static void test_serializer(void) {
    fyxjn_result r = fyxjn_parse("{\"b\":[1,2.5,1e300,-0.1],\"a\":{\"x\":null},\"e\":[],\"o\":{}}");
    CHECK(r.is_valid);
    char* s = fyxjn_serialize(r.root);
    CHECK_STR(s, "{\"b\":[1,2.5,1e+300,-0.1],\"a\":{\"x\":null},\"e\":[],\"o\":{}}");
    free(s);
    fyxjn_serialize_options o = {0, true, false};
    s = fyxjn_serialize_ex(r.root, &o, NULL);
    CHECK(s && strncmp(s, "{\"a\":", 5) == 0);
    free(s);
    s = fyxjn_serialize_pretty(r.root, 2);
    CHECK(s && strstr(s, "\n  \"a\": {\n    \"x\": null\n  }") != NULL);
    /* Round trip */
    fyxjn_result back = fyxjn_parse(s);
    CHECK(back.is_valid && fyxjn_equals(back.root, r.root));
    fyxjn_free_value(back.root);
    free(s);
    fyxjn_free_value(r.root);

    fyxjn_value* n = fyxjn_new_number(0.1 + 0.2);
    s = fyxjn_serialize(n);
    fyxjn_result rt = fyxjn_parse(s);
    CHECK(rt.is_valid && rt.root->as.number == 0.1 + 0.2);
    fyxjn_free_value(rt.root);
    free(s);
    fyxjn_free_value(n);
}

static void test_arena(void) {
    fyxjn_arena* a = fyxjn_arena_create(256);
    fyxjn_parse_options o = fyxjn_parse_options_default();
    o.arena = a;
    const char* doc = "{\"list\":[1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20],\"s\":\"text\"}";
    fyxjn_result r = fyxjn_parse_ex(doc, strlen(doc), &o);
    CHECK(r.is_valid);
    CHECK(fyxjn_path_number(r.root, "list[19]", 0) == 20);
    CHECK(fyxjn_arena_used(a) > 0);
    fyxjn_value* extra = fyxjn_new_null();
    CHECK(!fyxjn_array_push(fyxjn_get_member(r.root, "list"), extra)); /* Arena trees are read-only */
    fyxjn_free_value(extra);
    fyxjn_free_value(r.root); /* No-op for arena trees */
    fyxjn_arena_reset(a);
    CHECK(fyxjn_arena_used(a) == 0);
    fyxjn_arena_destroy(a);
}

static int log_hits = 0;
static void sink(fyxjn_log_level l, const char* m, const char* msg, void* u) {
    (void)l; (void)m; (void)u;
    if (strstr(msg, "hello 7")) log_hits++;
}

static void test_logging(void) {
    fyxjn_log_level prev = fyxjn_log_get_level();
    fyxjn_log_set_sink(sink, NULL);
    fyxjn_log_set_level(FYXJN_LOG_INFO);
    FYXJN_DEBUG("test", "hello %d", 7); /* Filtered out */
    FYXJN_INFO("test", "hello %d", 7);
    fyxjn_log_set_sink(NULL, NULL);
    fyxjn_log_set_level(prev);
    CHECK(log_hits == 1);
    fyxjn_log_level lv;
    CHECK(fyxjn_log_level_parse("Warn", &lv) && lv == FYXJN_LOG_WARN);
    CHECK(!fyxjn_log_level_parse("loud", &lv));
}

static void test_simd_long_strings(void) {
    /* Long strings exercise the 16-byte SIMD paths, escapes land on block edges. */
    char buf[600];
    size_t k = 0;
    buf[k++] = '"';
    for (int i = 0; i < 500; i++) buf[k++] = (char)('a' + i % 26);
    buf[k++] = '\\';
    buf[k++] = 'n';
    buf[k++] = '"';
    buf[k] = '\0';
    fyxjn_result r = fyxjn_parse(buf);
    CHECK(r.is_valid && strlen(r.root->as.string) == 501 && r.root->as.string[500] == '\n');
    fyxjn_free_value(r.root);
    char ws[200];
    memset(ws, ' ', sizeof(ws));
    memcpy(ws + 150, "[true]", 6);
    ws[156] = '\0';
    r = fyxjn_parse(ws);
    CHECK(r.is_valid);
    fyxjn_free_value(r.root);
}

static void test_foreach(void) {
    fyxjn_result r = fyxjn_parse("{\"a\":[1,2,3,4],\"b\":true,\"c\":null}");
    CHECK(r.is_valid);
    double sum = 0;
    int seen = 0;
    FYXJN_ARRAY_FOREACH(fyxjn_get_member(r.root, "a"), item) {
        if (item->as.number == 4) break; /* break leaves the whole loop */
        sum += item->as.number;
        seen++;
    }
    CHECK(sum == 6 && seen == 3);
    int members = 0;
    FYXJN_OBJECT_FOREACH(r.root, pair) {
        if (!strcmp(pair->key, "b")) continue;
        members++;
    }
    CHECK(members == 2);
    int none = 0;
    FYXJN_ARRAY_FOREACH(r.root, item) { (void)item; none++; }  /* Not an array */
    FYXJN_OBJECT_FOREACH((fyxjn_value*)NULL, pair) { (void)pair; none++; }
    CHECK(none == 0);
    fyxjn_free_value(r.root);
}

static void test_utf8_validate(void) {
    size_t bad = 99;
    CHECK(fyxjn_utf8_validate("", 0, &bad) && bad == 0);
    CHECK(fyxjn_utf8_validate("caf\xc3\xa9 \xe2\x82\xac \xf0\x9f\x98\x80", 14, NULL));
    CHECK(!fyxjn_utf8_validate("\xc0\xaf", 2, &bad) && bad == 0);     /* Overlong '/' */
    CHECK(!fyxjn_utf8_validate("a\xed\xa0\x80", 4, &bad) && bad == 1); /* UTF-16 surrogate */
    CHECK(!fyxjn_utf8_validate("\xf4\x90\x80\x80", 4, &bad));        /* Above U+10FFFF */
    CHECK(!fyxjn_utf8_validate("ab\xe2\x82", 4, &bad) && bad == 2);   /* Truncated */
    /* The SIMD ASCII fast path must still catch an error after 16+ clean bytes. */
    char buf[64];
    memset(buf, 'x', sizeof(buf));
    buf[37] = (char)0xff;
    CHECK(!fyxjn_utf8_validate(buf, sizeof(buf), &bad) && bad == 37);
    buf[37] = 'x';
    CHECK(fyxjn_utf8_validate(buf, sizeof(buf), &bad));
    /* The parser rejects the same bytes inside strings. */
    fyxjn_result r = fyxjn_parse("[\"xxxxxxxxxxxxxxxxxxxxxxxx\xed\xa0\x80\"]");
    CHECK(!r.is_valid && r.error.code == FYXJN_ERR_INVALID_UTF8);
}

static void test_log_context(void) {
    const char *rid, *tid;
    fyxjn_log_set_context("req-1", "4bf92f3577b34da6a3ce929d0e0e4736");
    fyxjn_log_get_context(&rid, &tid);
    CHECK_STR(rid, "req-1");
    CHECK_STR(tid, "4bf92f3577b34da6a3ce929d0e0e4736");
    fyxjn_log_set_context(NULL, NULL);
    fyxjn_log_get_context(&rid, &tid);
    CHECK(rid == NULL && tid == NULL);
}

void suite_core(void) {
    RUN(test_empty_object);
    RUN(test_scalars);
    RUN(test_escapes_and_unicode);
    RUN(test_errors_have_positions);
    RUN(test_jdos_limits);
    RUN(test_relaxed_mode);
    RUN(test_builder_and_path);
    RUN(test_serializer);
    RUN(test_arena);
    RUN(test_logging);
    RUN(test_simd_long_strings);
    RUN(test_foreach);
    RUN(test_utf8_validate);
    RUN(test_log_context);
}
