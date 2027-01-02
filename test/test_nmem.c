/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#if HAVE_SYS_WAIT_H
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <yaz/nmem.h>
#include <yaz/nmem_xml.h>
#include <yaz/test.h>

#if YAZ_HAVE_XML2
#include <libxml/parser.h>
#include <libxml/tree.h>
#endif

void tst_nmem_malloc(void)
{
    int j;
    char *cp;

    {
        char stat_buf[200];
        const char *exp = "<nmem>\n"
            "  <handles>0</handles>\n"
            "  <blocks>0</blocks>\n"
            "  <allocated>0</allocated>\n"
            "</nmem>\n";

        nmem_get_status(stat_buf, sizeof stat_buf);
        YAZ_CHECK(strcmp(exp, stat_buf) == 0);
    }
    NMEM n = nmem_create();
    {
        char stat_buf[200];
        const char *exp = "<nmem>\n"
            "  <handles>1</handles>\n"
            "  <blocks>0</blocks>\n"
            "  <allocated>0</allocated>\n"
            "</nmem>\n";

        nmem_get_status(stat_buf, sizeof stat_buf);
        YAZ_CHECK(strcmp(exp, stat_buf) == 0);
    }
    YAZ_CHECK(n);

    for (j = 1; j<500; j++)
    {
        cp = (char *) nmem_malloc(n, j);
        YAZ_CHECK(cp);
        if ((int) sizeof(long) >= j)
            *(long*) cp = 123L;
        if ((int) sizeof(nmem_int_t) >= j)
            *(nmem_int_t*) cp = 123L;
        if ((int) sizeof(double) >= j)
            *(double*) cp = 12.2;
    }

    for (j = 2000; j<20000; j+= 2000)
    {
        cp = (char *) nmem_malloc(n, j);
        YAZ_CHECK(cp);
    }

    {
        char stat_buf[200];
        const char *exp = "<nmem>\n"
            "  <handles>1</handles>\n"
            "  <blocks>41</blocks>\n"
            "  <allocated>223264</allocated>\n"
            "</nmem>\n";

        nmem_get_status(stat_buf, sizeof stat_buf);
        YAZ_CHECK(strcmp(exp, stat_buf) == 0);
    }
    nmem_destroy(n);

    {
        char stat_buf[200];
        const char *exp = "<nmem>\n"
            "  <handles>0</handles>\n"
            "  <blocks>0</blocks>\n"
            "  <allocated>0</allocated>\n"
            "</nmem>\n";

        nmem_get_status(stat_buf, sizeof stat_buf);
        YAZ_CHECK(strcmp(exp, stat_buf) == 0);
    }
}

/* A huge size must not wrap around and be served from the current block.
   The allocation is fatal, so it is made in a child process. */
void tst_nmem_malloc_huge(void)
{
#if HAVE_SYS_WAIT_H
    pid_t pid = fork();

    YAZ_CHECK(pid != -1);
    if (pid == 0)
    {
        NMEM n = nmem_create();

        nmem_malloc(n, 100);
        nmem_malloc(n, SIZE_MAX - 50);
        _exit(0); /* not reached, unless the size wrapped around */
    }
    if (pid > 0)
    {
        int status = 0;

        YAZ_CHECK_EQ(waitpid(pid, &status, 0), pid);
        YAZ_CHECK(!WIFEXITED(status) || WEXITSTATUS(status) != 0);
    }
#endif
}

void tst_nmem_malloc_zero(void)
{
    NMEM n = nmem_create();
    char *full = (char *) nmem_malloc(n, 4104); /* fills its own block */
    char *zero1 = (char *) nmem_malloc(n, 0);
    char *zero2 = (char *) nmem_malloc(n, 0);
    char *next = (char *) nmem_malloc(n, 1);

    YAZ_CHECK(zero1 != full + 4104);
    YAZ_CHECK(zero1 != zero2);
    YAZ_CHECK(zero2 != next);
    nmem_destroy(n);
}

void tst_nmem_strsplit(void)
{
    NMEM nmem = nmem_create();
    int num = 0;
    char **array = 0;

    nmem_strsplit(nmem, ",", "", &array, &num);
    YAZ_CHECK(num == 0);

    nmem_strsplitx(nmem, ",", "", &array, &num, 0);
    YAZ_CHECK(num == 1);
    YAZ_CHECK(num > 0 && !strcmp(array[0], ""));

    nmem_strsplit(nmem, ",", ",,", &array, &num);
    YAZ_CHECK(num == 0);

    nmem_strsplitx(nmem, ",", ",,", &array, &num, 0);
    YAZ_CHECK(num == 3);
    YAZ_CHECK(num > 0 && !strcmp(array[0], ""));
    YAZ_CHECK(num > 1 && !strcmp(array[1], ""));
    YAZ_CHECK(num > 2 && !strcmp(array[2], ""));

    nmem_strsplit(nmem, ",", ",a,b,,cd", &array, &num);
    YAZ_CHECK(num == 3);
    YAZ_CHECK(num > 0 && !strcmp(array[0], "a"));
    YAZ_CHECK(num > 1 && !strcmp(array[1], "b"));
    YAZ_CHECK(num > 2 && !strcmp(array[2], "cd"));

    nmem_strsplitx(nmem, ",", ",a,b,,cd", &array, &num, 0);
    YAZ_CHECK(num == 5);
    YAZ_CHECK(num > 0 && !strcmp(array[0], ""));
    YAZ_CHECK(num > 1 && !strcmp(array[1], "a"));
    YAZ_CHECK(num > 2 && !strcmp(array[2], "b"));
    YAZ_CHECK(num > 3 && !strcmp(array[3], ""));
    YAZ_CHECK(num > 4 && !strcmp(array[4], "cd"));

    nmem_strsplit_escape(nmem, ",", ",a,b,,cd", &array, &num, 0, '\\');
    YAZ_CHECK(num == 5);
    YAZ_CHECK(num > 0 && !strcmp(array[0], ""));
    YAZ_CHECK(num > 1 && !strcmp(array[1], "a"));
    YAZ_CHECK(num > 2 && !strcmp(array[2], "b"));
    YAZ_CHECK(num > 3 && !strcmp(array[3], ""));
    YAZ_CHECK(num > 4 && !strcmp(array[4], "cd"));

    nmem_strsplit_escape(nmem, ",", ",a,b\\,,cd", &array, &num, 0, '\\');
    YAZ_CHECK(num == 4);
    YAZ_CHECK(num > 0 && !strcmp(array[0], ""));
    YAZ_CHECK(num > 1 && !strcmp(array[1], "a"));
    YAZ_CHECK(num > 2 && !strcmp(array[2], "b,"));
    YAZ_CHECK(num > 3 && !strcmp(array[3], "cd"));

    nmem_strsplit_escape(nmem, ",", "\\,a,b\\,,c\\d", &array, &num, 0, '\\');
    YAZ_CHECK(num == 3);
    YAZ_CHECK(num > 0 && !strcmp(array[0], ",a"));
    YAZ_CHECK(num > 1 && !strcmp(array[1], "b,"));
    YAZ_CHECK(num > 2 && !strcmp(array[2], "cd"));

    nmem_strsplit_escape2(nmem, ",", "\\,a,b\\,\\,c\\\\\\|d",
                          &array, &num, 0, '\\', 1);
    YAZ_CHECK(num == 2);
    YAZ_CHECK(num > 0 && !strcmp(array[0], ",a"));
    YAZ_CHECK(num > 1 && !strcmp(array[1], "b,,c\\|d"));


    nmem_strsplit_escape2(nmem, ",", "\\,a,b\\,\\,c\\\\\\|d",
                          &array, &num, 0, '\\', 0);
    YAZ_CHECK(num == 2);
    YAZ_CHECK(num > 0 && !strcmp(array[0], "\\,a"));
    YAZ_CHECK(num > 1 && !strcmp(array[1], "b\\,\\,c\\\\\\|d"));

    /* escape char at end of string is literal; must not skip the NUL */
    nmem_strsplit_escape(nmem, ",", "a\\\0,b", &array, &num, 0, '\\');
    YAZ_CHECK(num == 1);
    YAZ_CHECK(num > 0 && !strcmp(array[0], "a\\"));

    nmem_strsplit_escape(nmem, ",", "a,b\\\0,c", &array, &num, 1, '\\');
    YAZ_CHECK(num == 2);
    YAZ_CHECK(num > 0 && !strcmp(array[0], "a"));
    YAZ_CHECK(num > 1 && !strcmp(array[1], "b\\"));

    nmem_strsplit_escape2(nmem, ",", "a,b\\\0,c", &array, &num, 0, '\\', 0);
    YAZ_CHECK(num == 2);
    YAZ_CHECK(num > 0 && !strcmp(array[0], "a"));
    YAZ_CHECK(num > 1 && !strcmp(array[1], "b\\"));

    nmem_destroy(nmem);
}

void tst_nmem_printf(void)
{
    NMEM nmem = nmem_create();

    char *s =
        nmem_printf(nmem, "This is a test: %d %.2f %s", 42, 3.14, "hello");
    YAZ_CHECK(s);
    YAZ_CHECK(strcmp(s, "This is a test: 42 3.14 hello") == 0);

    /* output beyond 4 kB comes back whole */
    s = nmem_printf(nmem, "This is a test: %5000s", "x");
    YAZ_CHECK(s);
    YAZ_CHECK_EQ(5016, (int)strlen(s));
    YAZ_CHECK_EQ('x', s[5015]);

    nmem_destroy(nmem);
}

void tst_nmem_text_node_cdata(void)
{
#if YAZ_HAVE_XML2
    NMEM nmem = nmem_create();
    const char *xml = "<a>AB<b/>CD<b>x</b><!-- y -->EF<b/></a>";
    xmlDoc *doc = xmlParseMemory(xml, strlen(xml));

    YAZ_CHECK(doc);
    if (doc)
    {
        xmlNode *ptr = xmlDocGetRootElement(doc);
        char *s;

        /* text is split in three nodes; elements and comments are skipped */
        s = nmem_text_node_cdata(ptr->children, nmem);
        YAZ_CHECK(s && !strcmp(s, "ABCDEF"));

        s = nmem_text_node_cdata(ptr->children->next, nmem);
        YAZ_CHECK(s && !strcmp(s, "CDEF"));

        s = nmem_text_node_cdata(ptr->last, nmem);
        YAZ_CHECK(s && !strcmp(s, ""));

        s = nmem_text_node_cdata(0, nmem);
        YAZ_CHECK(s && !strcmp(s, ""));

        xmlFreeDoc(doc);
    }
    nmem_destroy(nmem);
#endif
}

int main (int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    tst_nmem_malloc();
    tst_nmem_malloc_zero();
    tst_nmem_malloc_huge();
    tst_nmem_strsplit();
    tst_nmem_printf();
    tst_nmem_text_node_cdata();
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

