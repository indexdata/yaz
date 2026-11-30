/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <yaz/test.h>
#include <yaz/match_glob.h>
#include <stdlib.h>
#include <string.h>

void tst1(void)
{
    YAZ_CHECK_EQ(yaz_match_glob("a", "a"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("", ""), 1);
    YAZ_CHECK_EQ(yaz_match_glob("a", ""), 0);
    YAZ_CHECK_EQ(yaz_match_glob("", "a"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("a", "b"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("b", "a"), 0);

    YAZ_CHECK_EQ(yaz_match_glob("?", "a"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("a", "?"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("?", "aa"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("?a", "aa"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("a?", "aa"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("??", "aa"), 1);

    YAZ_CHECK_EQ(yaz_match_glob("*", ""), 1);
    YAZ_CHECK_EQ(yaz_match_glob("*", "a"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("**", "a"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("*a", "a"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("a*", "a"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("b*", "a"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("*b", "a"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("**b", "a"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("*b*", "a"), 0);

    YAZ_CHECK_EQ(yaz_match_glob("*:w", "title:w"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("title:w", "title:w"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("title:*", "title:w"), 1);

    YAZ_CHECK_EQ(yaz_match_glob2("*:W", "title:w", 0), 0);
    YAZ_CHECK_EQ(yaz_match_glob2("title:w", "title:W", 0), 0);
    YAZ_CHECK_EQ(yaz_match_glob2("*:W", "title:w", 1), 1);
    YAZ_CHECK_EQ(yaz_match_glob2("title:w", "title:W", 1), 1);
}

void tst2(void)
{
    size_t i;
    size_t n = 128 * 1024;
    char *text = (char *) malloc(n + 4);

    YAZ_CHECK_EQ(yaz_match_glob("*a*b*", "ab"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("*a*b*", "ba"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("*a*b*", "xaxbx"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("*a*b", "abab"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("*a*b", "abba"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("a*b*a", "aba"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("a*b*a", "abab"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("a*?b", "aab"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("a*?b", "ab"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("*ab*ab", "abab"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("*ab*ab", "aab"), 0);
    YAZ_CHECK_EQ(yaz_match_glob("*aab", "aaab"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("a**", "a"), 1);
    YAZ_CHECK_EQ(yaz_match_glob("a*?", "a"), 0);

    YAZ_CHECK_EQ(yaz_match_glob2("*marc*xml*",
                                 "info:srw/schema/1/MARCXML-v1.1", 1), 1);
    YAZ_CHECK_EQ(yaz_match_glob2("*marc*xml*", "xmlmarc", 1), 0);

    /* must not take time quadratic in the length of text */
    YAZ_CHECK(text);
    if (!text)
        return;
    for (i = 0; i < n; i++)
        text[i] = "marc"[i & 3];
    text[n] = '\0';
    YAZ_CHECK_EQ(yaz_match_glob2("*marc*xml*", text, 1), 0);
    strcpy(text + n, "xml");
    YAZ_CHECK_EQ(yaz_match_glob2("*marc*xml*", text, 1), 1);
    free(text);
}

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);

    tst1();
    tst2();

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

