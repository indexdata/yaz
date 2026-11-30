/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file cqlstdio.c
 * \brief Implements query stream reading using FILE handle.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <yaz/cql.h>

struct cql_stdio_info {
    FILE *f;
    int eol;
};

/* the query is one line of the file. For the parser a newline is white
   space, so the line has to end here */
static int getbyte_stream(void *client_data)
{
    struct cql_stdio_info *si = (struct cql_stdio_info *) client_data;
    int c;

    if (si->eol)
        return 0;
    c = fgetc(si->f);
    if (c == EOF || c == '\n')
    {
        si->eol = 1;
        return 0;
    }
    return c;
}

static void ungetbyte_stream(int c, void *client_data)
{
    struct cql_stdio_info *si = (struct cql_stdio_info *) client_data;

    if (c == 0)
        c = EOF;
    ungetc(c, si->f);
}

int cql_parser_stdio(CQL_parser cp, FILE *f)
{
    struct cql_stdio_info si;

    si.f = f;
    si.eol = 0;

    return cql_parser_stream(cp, getbyte_stream, ungetbyte_stream, &si);
}


/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

