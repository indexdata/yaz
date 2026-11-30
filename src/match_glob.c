/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file
 * \brief Glob expression match
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include <yaz/xmalloc.h>
#include <yaz/wrbuf.h>
#include <yaz/match_glob.h>

int yaz_match_glob(const char *glob, const char *text)
{
    return yaz_match_glob2(glob, text, 0);
}

int yaz_match_glob2(const char *glob, const char *text, int case_insensitive)
{
    const char *glob_star = 0; /* glob after most recent '*' */
    const char *text_star = 0; /* text where that '*' currently ends */

    while (*text)
    {
        if (*glob == '*')
        {
            glob_star = ++glob;
            text_star = text;
        }
        else if (*glob && (*glob == '?' ||
                           (case_insensitive ?
                            tolower(*(const unsigned char *) glob) ==
                            tolower(*(const unsigned char *) text) :
                            *glob == *text)))
        {
            glob++;
            text++;
        }
        else if (glob_star)
        {
            /* mismatch: let the most recent '*' take one more character.
               Earlier ones need not be retried: what precedes the most
               recent '*' matched at the earliest possible position, so
               no other position leaves more text for the rest */
            glob = glob_star;
            text = ++text_star;
        }
        else
            return 0;
    }
    while (*glob == '*')
        glob++;
    return *glob == '\0';
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

