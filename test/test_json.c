/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file
 * \brief JSON test
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <yaz/test.h>
#include <yaz/json.h>
#include <yaz/marcdisp.h>
#include <yaz/log.h>
#include <string.h>
#include <stdlib.h>

static int expect(json_parser_t p, const char *input,
                  const char *output)
{
    int ret = 0;

    if (output == 0)
    {
        yaz_log(YLOG_WARN, "output must not be NULL");
        return ret;
    }
    struct json_node *n = json_parser_parse(p, input);
    if (n == 0)
    {
        const char *errmsg = json_parser_get_errmsg(p);
        if (errmsg == 0)
            errmsg = "null";
        if (strncmp(output, "error:", 6) == 0)
        {
            if (strcmp(output + 6, errmsg))
                yaz_log(YLOG_WARN, "expected error '%s' but got error '%s'",
                    output + 6, errmsg);
            else
                ret = 1;
        }
        else
        {
            yaz_log(YLOG_WARN, "expected '%s' but got error '%s'",
                output, errmsg);
        }
    }
    else
    {
        WRBUF result = wrbuf_alloc();
        json_write_wrbuf(n, result);
        if (strcmp(wrbuf_cstr(result), output) == 0)
            ret = 1;
        else
        {
            yaz_log(YLOG_WARN, "expected '%s' but got '%s'",
                    output, wrbuf_cstr(result));
        }
        wrbuf_destroy(result);
        json_remove_node(n);
    }
    return ret;
}

static void tst1(void)
{
    json_parser_t p = json_parser_create();

    YAZ_CHECK(p);
    if (!p)
        return;

    YAZ_CHECK(expect(p, "", "error:expecting value"));

    YAZ_CHECK(expect(p, " \t\r\n", "error:expecting value"));

    YAZ_CHECK(expect(p, "1234", "1234"));

    YAZ_CHECK(expect(p, "\"\\a\"", "error:invalid character"));

    YAZ_CHECK(expect(p, "\"\\u0061\"", "\"a\""));

    YAZ_CHECK(expect(p, "\"\\u61\"", "error:invalid character"));

    YAZ_CHECK(expect(p, "\"\\u004a\\u004B1\"", "\"JK1\""));

    /* exactly four hex digits; no sign, prefix or blanks */
    YAZ_CHECK(expect(p, "\"\\u+061\"", "error:invalid character"));
    YAZ_CHECK(expect(p, "\"\\u0x61\"", "error:invalid character"));
    YAZ_CHECK(expect(p, "\"\\u 0061\"", "error:invalid character"));
    YAZ_CHECK(expect(p, "\"\\u006g\"", "error:invalid character"));
    YAZ_CHECK(expect(p, "\"\\u006", "error:invalid character"));

    YAZ_CHECK(expect(p, "[ 1234 ]", "[1234]"));

    YAZ_CHECK(expect(p, "[ -12e2 ]", "[-1200]"));

    YAZ_CHECK(expect(p, "[ 12.34e2 ]", "[1234]"));

    YAZ_CHECK(expect(p, "[ 12.34e+2 ]", "[1234]"));

    YAZ_CHECK(expect(p, "[ 12.34E+2 ]", "[1234]"));

    YAZ_CHECK(expect(p, "[ .12 ]", "error:bad token"));

    YAZ_CHECK(expect(p, "[ 01 ]", "error:bad number"));

    YAZ_CHECK(expect(p, "[ -01 ]", "error:bad number"));

    YAZ_CHECK(expect(p, "[ +7 ]", "error:bad token"));

    YAZ_CHECK(expect(p, "[ 7. ]", "error:bad number"));

    YAZ_CHECK(expect(p, "[ fals ]", "error:bad token"));

    YAZ_CHECK(expect(p, "{\"k\":tru}", "error:bad token"));

    YAZ_CHECK(expect(p, "{\"k\":null", "error:missing }"));

    YAZ_CHECK(expect(p, "{\"k\":nullx}", "error:bad token"));

    YAZ_CHECK(expect(p, "{\"k\":-", "error:bad number"));

    YAZ_CHECK(expect(p, "{\"k\":+", "error:bad token"));

    YAZ_CHECK(expect(p, "{\"k\":\"a}", "error:missing \""));

    YAZ_CHECK(expect(p, "{\"k\":\"a", "error:missing \""));

    YAZ_CHECK(expect(p, "{\"k\":\"", "error:missing \""));

    YAZ_CHECK(expect(p, "{", "error:string expected"));

    YAZ_CHECK(expect(p, "{}", "{}"));

    YAZ_CHECK(expect(p, "{}  extra", "error:extra characters"));

    YAZ_CHECK(expect(p, "{\"a\":[1,2,3}", "error:expecting ]"));

    YAZ_CHECK(expect(p, "{\"a\":[1,2,", "error:expecting value"));

    YAZ_CHECK(expect(p, "{\"k\":\"wa\"}", "{\"k\":\"wa\"}"));

    YAZ_CHECK(expect(p, "{\"k\":null}", "{\"k\":null}"));

    YAZ_CHECK(expect(p, "{\"k\":false}", "{\"k\":false}"));

    YAZ_CHECK(expect(p, "{\"k\":true}", "{\"k\":true}"));

    YAZ_CHECK(expect(p, "{\"k\":12}", "{\"k\":12}"));

    YAZ_CHECK(expect(p, "{\"k\":-12}", "{\"k\":-12}"));

    YAZ_CHECK(expect(p, "{\"k\":1.2e6}", "{\"k\":1.2e+06}"));

    YAZ_CHECK(expect(p, "{\"k\":1e3}", "{\"k\":1000}"));

    YAZ_CHECK(expect(p, "{\"k\":\"\"}", "{\"k\":\"\"}"));

    YAZ_CHECK(expect(p, "{\"a\":1,\"b\":2}", "{\"a\":1,\"b\":2}"));

    YAZ_CHECK(expect(p, "{\"a\":1,\"b\":2,\"c\":3}",
                     "{\"a\":1,\"b\":2,\"c\":3}"));

    YAZ_CHECK(expect(p, "{\"a\":[]}", "{\"a\":[]}"));

    YAZ_CHECK(expect(p, "{\"a\":[1]}", "{\"a\":[1]}"));

    YAZ_CHECK(expect(p, "{\"a\":[1,2]}", "{\"a\":[1,2]}"));

    YAZ_CHECK(expect(p, "{\"a\":[1,2,3]}", "{\"a\":[1,2,3]}"));

    YAZ_CHECK(expect(p, "{\"k\":\"\\t\"}", "{\"k\":\"\\t\"}"));
    YAZ_CHECK(expect(p, "{\"k\":\"\t\"}", "error:invalid character"));

    YAZ_CHECK(expect(p, "{\"k\":\"\\n\"}", "{\"k\":\"\\n\"}"));
    YAZ_CHECK(expect(p, "{\"k\":\"\n\"}", "error:invalid character"));

    YAZ_CHECK(expect(p, "{\"k\":\"\\r\"}", "{\"k\":\"\\r\"}"));
    YAZ_CHECK(expect(p, "{\"k\":\"\r\"}", "error:invalid character"));

    YAZ_CHECK(expect(p, "{\"k\":\"\\f\"}", "{\"k\":\"\\f\"}"));
    YAZ_CHECK(expect(p, "{\"k\":\"\f\"}", "error:invalid character"));

    YAZ_CHECK(expect(p, "{\"k\":\"\\b\"}", "{\"k\":\"\\b\"}"));
    YAZ_CHECK(expect(p, "{\"k\":\"\b\"}", "error:invalid character"));

    YAZ_CHECK(expect(p,
                     "{\"k\":\"\\u0001\\u0002\"}",
                     "{\"k\":\"\\u0001\\u0002\"}"));

    json_parser_destroy(p);
}

static void tst2(void)
{
    struct json_node *n, *n1;

    n = json_parse("{\"a\":1,\"b\":2,\"c\":[true,false,null]}", 0);
    YAZ_CHECK(n);
    if (!n)
        return;

    YAZ_CHECK_EQ(json_count_children(n), 3);

    n1 = json_get_object(n, "a");
    YAZ_CHECK(n1 && n1->type == json_node_number && n1->u.number == 1.0);
    YAZ_CHECK_EQ(json_count_children(n1), 0);

    n1 = json_get_object(n, "b");
    YAZ_CHECK(n1 && n1->type == json_node_number && n1->u.number == 2.0);
    YAZ_CHECK_EQ(json_count_children(n1), 0);

    n1 = json_get_object(n, "b");
    YAZ_CHECK(n1 && n1->type == json_node_number && n1->u.number == 2.0);
    YAZ_CHECK_EQ(json_count_children(n1), 0);

    n1 = json_get_object(n, "c");
    YAZ_CHECK(n1 && n1->type == json_node_array);
    YAZ_CHECK_EQ(json_count_children(n1), 3);

    n1 = json_get_elem(json_get_object(n, "c"), 0);
    YAZ_CHECK(n1 && n1->type == json_node_true);

    n1 = json_get_elem(json_get_object(n, "c"), 1);
    YAZ_CHECK(n1 && n1->type == json_node_false);

    n1 = json_get_elem(json_get_object(n, "c"), 2);
    YAZ_CHECK(n1 && n1->type == json_node_null);

    n1 = json_get_elem(json_get_object(n, "c"), 3);
    YAZ_CHECK(n1 == 0);

    json_remove_node(n);
}

static int append_check(const char *a, const char *b, const char *exp)
{
    WRBUF w = wrbuf_alloc();
    struct json_node *n_a, *n_b;
    int ret = 0;

    n_a = json_parse(a, 0);
    n_b = json_parse(b, 0);
    json_append_array(json_get_object(n_a, "a"),
                      json_detach_object(n_b, "b"));

    json_write_wrbuf(n_a, w);

    if (!strcmp(wrbuf_cstr(w), exp))
        ret = 1;
    wrbuf_destroy(w);
    json_remove_node(n_a);
    json_remove_node(n_b);
    return ret;
}

static void tst3(void)
{
    YAZ_CHECK(append_check("{\"a\":[1,2,3]}", "{\"b\":[5,6,7]}",
                           "{\"a\":[1,2,3,5,6,7]}"));

    YAZ_CHECK(append_check("{\"a\":[]}", "{\"b\":[5,6,7]}",
                           "{\"a\":[5,6,7]}"));

    YAZ_CHECK(append_check("{\"a\":[1,2,3]}", "{\"b\":[]}",
                           "{\"a\":[1,2,3]}"));
}

static void tst_flat_array(size_t count, int malformed)
{
    char *s = malloc(count * 2 + 3);
    char *p = s;
    YAZ_CHECK(s);
    if (!s)
        return;
    *p++ = '[';
    for (size_t i = 0; i < count; i++) {
        *p++ = '0';
        *p++ = ',';
    }
    if (!malformed && count)
        p--;
    *p++ = ']';
    *p = 0;
    struct json_node *n = json_parse(s, 0);
    if (malformed)
    {
        YAZ_CHECK(n == 0);
    }
    else
    {
        struct json_node *n2 = json_clone_node(n);
        WRBUF result = wrbuf_alloc();

        YAZ_CHECK(n);
        YAZ_CHECK(n2);
        if (n2)
        {
            json_write_wrbuf(n2, result);
            YAZ_CHECK(!strcmp(wrbuf_cstr(result), s));
        }
        wrbuf_destroy(result);
        json_remove_node(n2);
    }
    json_remove_node(n);
    free(s);
}

static void tst_subst_once(void)
{
    json_parser_t parser = json_parser_create();
    struct json_node *value = json_parse("{\"x\":true}", 0);
    YAZ_CHECK(value);
    json_parser_subst(parser, 1, value);
    YAZ_CHECK(expect(parser, "[%1]", "[{\"x\":true}]"));
    YAZ_CHECK(expect(parser, "%1", "{\"x\":true}"));
    json_parser_destroy(parser);
}

static void tst_subst_twice(void)
{
    json_parser_t parser = json_parser_create();
    struct json_node *value = json_parse("{\"x\":true}", 0);
    YAZ_CHECK(value);
    json_parser_subst(parser, 1, value);
    YAZ_CHECK(expect(parser, "[%1,%1]",
                     "[{\"x\":true},{\"x\":true}]"));
    json_parser_destroy(parser);
}

static void tst_subst_replace(void)
{
    json_parser_t parser = json_parser_create();
    struct json_node *value1 = json_parse("true", 0);
    struct json_node *value2 = json_parse("false", 0);

    YAZ_CHECK(value1);
    YAZ_CHECK(value2);
    json_parser_subst(parser, 1, value1);
    json_parser_subst(parser, 1, value2);
    YAZ_CHECK(expect(parser, "%1", "false"));
    json_parser_destroy(parser);
}

static void tst_clone(void)
{
    const char *json = "{\"a\":[1,\"x\",null],\"b\":true}";
    struct json_node *n = json_parse(json, 0);
    WRBUF result = wrbuf_alloc();

    YAZ_CHECK(n);
    struct json_node *n2 = json_clone_node(n);
    YAZ_CHECK(n2);
    json_remove_node(n);
    if (n2)
    {
        json_write_wrbuf(n2, result);
        YAZ_CHECK(!strcmp(wrbuf_cstr(result), json));
    }
    json_remove_node(n2);
    wrbuf_destroy(result);
    YAZ_CHECK(!json_clone_node(0));
}

static void tst_pretty(void)
{
    const char *json = "[1,\"x\",true,false,null,{\"a\":2},[3]]";
    const char *expected =
        "[\n"
        "  1,\n"
        "  \"x\",\n"
        "  true,\n"
        "  false,\n"
        "  null,\n"
        "  {\n"
        "    \"a\": 2\n"
        "  },\n"
        "  [\n"
        "    3\n"
        "  ]\n"
        "]";
    struct json_node *n = json_parse(json, 0);
    WRBUF result = wrbuf_alloc();

    YAZ_CHECK(n);
    if (n)
    {
        json_write_wrbuf_pretty(n, result);
        YAZ_CHECK(!strcmp(wrbuf_cstr(result), expected));
    }
    wrbuf_destroy(result);
    json_remove_node(n);
}

static void check_marc_json(const char *fields, const char *expected_fields)
{
    const char *inputs[] = { fields, expected_fields };
    WRBUF outputs[2];
    WRBUF input = wrbuf_alloc();
    yaz_marc_t mt = yaz_marc_create();
    for (int i = 0; i < 2; i++)
    {
        outputs[i] = wrbuf_alloc();
        wrbuf_rewind(input);
        wrbuf_printf(input, "{\"leader\":\"00000nam a22000000a 4500\","
                     "\"fields\":%s}", inputs[i]);
        struct json_node *n = json_parse(wrbuf_cstr(input), 0);
        YAZ_CHECK(n != 0);
        yaz_marc_reset(mt);
        if (n)
        {
            YAZ_CHECK_EQ(yaz_marc_read_json_node(mt, n), 0);
            YAZ_CHECK_EQ(yaz_marc_write_json(mt, outputs[i]), 0);
            json_remove_node(n);
        }
    }
    YAZ_CHECK(!strcmp(wrbuf_cstr(outputs[0]), wrbuf_cstr(outputs[1])));
    wrbuf_destroy(outputs[0]);
    wrbuf_destroy(outputs[1]);
    wrbuf_destroy(input);
    yaz_marc_destroy(mt);
}

static void tst_marc_empty_containers(void)
{
    check_marc_json("[{\"245\":{\"ind1\":\"1\",\"ind2\":\"0\","
                    "\"subfields\":[{}]}}]",
                    "[{\"245\":{\"ind1\":\"1\",\"ind2\":\"0\"}}]");
    check_marc_json("[{\"245\":{\"subfields\":[]}}]", "[{\"245\":{\"subfields\":null}}]");
    check_marc_json("[{\"245\":{}}]", "[]");
    check_marc_json("[{}, {\"245\":{}}, {\"001\":\"id\"}]", "[{\"001\":\"id\"}]");
    check_marc_json("[{\"245\":{\"ind1\":\"1\",\"ind2\":\"0\","
                    "\"subfields\":[{}, {\"a\":\"title\"}, {}, {\"b\":\"subtitle\"}, {}]}},"
                    "{\"001\":\"id\"}]",
                    "[{\"245\":{\"ind1\":\"1\",\"ind2\":\"0\","
                    "\"subfields\":[{\"a\":\"title\"}, {\"b\":\"subtitle\"}]}},"
                    "{\"001\":\"id\"}]");
    check_marc_json("[{\"245\":{\"subfields\":[{}, null, [], 1, \"x\", {\"a\":42}]}}]",
                    "[{\"245\":{\"subfields\":null}}]");
    check_marc_json("[]", "[]");
}

static void check_marc_jsonlines(const char *fields)
{
    WRBUF input = wrbuf_alloc();
    WRBUF pretty = wrbuf_alloc();
    WRBUF expected = wrbuf_alloc();
    WRBUF result = wrbuf_alloc();
    yaz_marc_t mt = yaz_marc_create();

    wrbuf_printf(input, "{\"leader\":\"00000nam a22000000a 4500\","
                 "\"fields\":%s}", fields);
    struct json_node *n = json_parse(wrbuf_cstr(input), 0);
    YAZ_CHECK(n != 0);
    if (n)
    {
        YAZ_CHECK_EQ(yaz_marc_read_json_node(mt, n), 0);
        json_remove_node(n);
        YAZ_CHECK_EQ(yaz_marc_write_json(mt, pretty), 0);
        n = json_parse(wrbuf_cstr(pretty), 0);
        YAZ_CHECK(n != 0);
        if (n)
        {
            json_write_wrbuf(n, expected);
            wrbuf_putc(expected, '\n');
            json_remove_node(n);
        }

        YAZ_CHECK_EQ(yaz_marc_write_jsonlines(mt, result), 0);
        YAZ_CHECK(!strcmp(wrbuf_cstr(result), wrbuf_cstr(expected)));
        YAZ_CHECK(strchr(wrbuf_cstr(result), '\n') ==
                  wrbuf_cstr(result) + wrbuf_len(result) - 1);
        YAZ_CHECK(strchr(wrbuf_cstr(result), '\r') == 0);

        /* Mode dispatch appends a second record, without collection framing. */
        yaz_marc_enable_collection(mt);
        yaz_marc_xml(mt, YAZ_MARC_JSONLINES);
        YAZ_CHECK_EQ(yaz_marc_write_mode(mt, result), 0);
        YAZ_CHECK_EQ(yaz_marc_write_trailer(mt, result), 0);
        YAZ_CHECK_EQ(wrbuf_len(result), 2 * wrbuf_len(expected));
        YAZ_CHECK(!strcmp(wrbuf_cstr(result) + wrbuf_len(expected),
                          wrbuf_cstr(expected)));
    }
    yaz_marc_destroy(mt);
    wrbuf_destroy(input);
    wrbuf_destroy(pretty);
    wrbuf_destroy(expected);
    wrbuf_destroy(result);
}

static void tst_marc_jsonlines(void)
{
    YAZ_CHECK_EQ(yaz_marc_decode_formatstr("jsonlines"), YAZ_MARC_JSONLINES);
    check_marc_jsonlines("[]");
    check_marc_jsonlines("[{\"001\":\"  id \\n\\r\\t\\\"\\\\  \"},"
                         "{\"245\":{\"ind1\":\" \",\"ind2\":\"0\","
                         "\"subfields\":[{\"a\":\"  caf\\u00e9  \"},"
                         "{\"a\":\"line\\nbreak\"}]}},"
                         "{\"245\":{\"ind1\":\"1\",\"ind2\":\" \","
                         "\"subfields\":[]}}]");
}

/* a handle that is reused must hold the last record read only */
static void tst_marc_handle_reuse(void)
{
    const char *records[] = {
        "{\"leader\":\"00000nam a22000000a 4500\","
        "\"fields\":[{\"001\":\"first\"}]}",
        "{\"leader\":\"00000nam a22000000a 4500\","
        "\"fields\":[{\"001\":\"second\"}]}"
    };
    WRBUF reused = wrbuf_alloc();
    WRBUF fresh = wrbuf_alloc();
    yaz_marc_t mt = yaz_marc_create();
    yaz_marc_t mt_fresh = yaz_marc_create();
    for (int i = 0; i < 2; i++)
    {
        struct json_node *n = json_parse(records[i], 0);
        YAZ_CHECK(n != 0);
        if (n)
        {
            wrbuf_rewind(reused);
            YAZ_CHECK_EQ(yaz_marc_read_json_node(mt, n), 0);
            YAZ_CHECK_EQ(yaz_marc_write_json(mt, reused), 0);
            if (i == 1)
            {
                YAZ_CHECK_EQ(yaz_marc_read_json_node(mt_fresh, n), 0);
                YAZ_CHECK_EQ(yaz_marc_write_json(mt_fresh, fresh), 0);
            }
            json_remove_node(n);
        }
    }
    YAZ_CHECK(strstr(wrbuf_cstr(reused), "second") != 0);
    YAZ_CHECK(strstr(wrbuf_cstr(reused), "first") == 0);
    YAZ_CHECK(!strcmp(wrbuf_cstr(reused), wrbuf_cstr(fresh)));

    /* a failed read leaves no earlier record behind either */
    wrbuf_rewind(reused);
    YAZ_CHECK_EQ(yaz_marc_read_json_node(mt, 0), -1);
    YAZ_CHECK_EQ(yaz_marc_write_json(mt, reused), -1);

    wrbuf_destroy(reused);
    wrbuf_destroy(fresh);
    yaz_marc_destroy(mt);
    yaz_marc_destroy(mt_fresh);
}

int main (int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    tst_marc_empty_containers();
    tst_marc_jsonlines();
    tst_marc_handle_reuse();
    tst1();
    tst2();
    tst3();
    tst_pretty();
    tst_clone();
    tst_subst_once();
    tst_subst_twice();
    tst_subst_replace();
    tst_flat_array(10000, 0);
    tst_flat_array(10000, 1);
    YAZ_CHECK_TERM;
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
