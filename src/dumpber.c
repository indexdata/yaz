/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file dumpber.c
 * \brief Implements BER dumping
 */

#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdio.h>
#include <stdarg.h>
#include <yaz/log.h>
#include <yaz/snprintf.h>
#include "odr-priv.h"

/* prints to f; a NULL f means the YAZ log */
static void dump_printf(FILE *f, const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    if (f)
        vfprintf(f, fmt, ap);
    else
    {
        yaz_log_lock();
        f = yaz_log_file(); /* only valid while the log lock is held */
        if (f)
            vfprintf(f, fmt, ap);
        yaz_log_unlock();
    }
    va_end(ap);
}

static int do_dumpBER(FILE *f, const char *buf, int len, int level, int offset)
{
    int res, ll, zclass, tag, cons, lenlen, taglen;
    const char *b = buf;
    char level_str[80];

    if (level >= 15)
        yaz_snprintf(level_str, sizeof level_str, "level=%-6d%*s", level, 18, "");
    else
        yaz_snprintf(level_str, sizeof level_str, "%*s", level * 2, "");

    if (level > ODR_MAX_STACK)
    {
        dump_printf(f, "%5d: %s : Too many nested levels\n",
                    offset, level_str);
        return 0;
    }
    if (!len)
        return 0;
    if (len >= 2 && !buf[0] && !buf[1])
        return 0;
    if ((res = ber_dectag(b, &zclass, &tag, &cons, len)) <= 0)
        return 0;
    if (res > len)
    {
        dump_printf(f, "%5d: %s : Unexpected end of buffer\n",
                    offset, level_str);
        return 0;
    }
    dump_printf(f, "%5d: %s", offset, level_str);
    if (zclass == ODR_UNIVERSAL)
    {
        static char *nl[] =
        {
            "[Univ 0]", "BOOLEAN", "INTEGER", "BIT STRING", "OCTET STRING",
            "NULL", "OID", "OBJECT DESCRIPTOR", "EXTERNAL", "REAL",
            "ENUM", "[UNIV 11]", "[UNIV 12]", "[UNIV 13]", "[UNIV 14]",
            "[UNIV 15]", "SEQUENCE", "SET", "NUMERICSTRING", "PRINTABLESTRING",
            "[UNIV 20]", "[UNIV 21]", "[UNIV 22]", "[UNIV 23]", "[UNIV 24]",
            "GRAPHICSTRING", "VISIBLESTRING", "GENERALSTRING", "[UNIV 28]"
        };

        if (tag >= 0 && tag < 28)
            dump_printf(f, "%s", nl[tag]);
        else
            dump_printf(f, "[UNIV %d]", tag);
    }
    else if (zclass == ODR_CONTEXT)
        dump_printf(f, "[%d]", tag);
    else
        dump_printf(f, "[%d:%d]", zclass, tag);
    b += res;
    taglen = res;
    len -= res;
    if ((res = ber_declen(b, &ll, len)) <= 0)
    {
        dump_printf(f, "\n%sBad length\n", level_str);
        return 0;
    }
    lenlen = res;
    b += res;
    len -= res;
    if (ll >= 0)
        dump_printf(f, " len=%d", ll);
    else
        dump_printf(f, " len=?");
    dump_printf(f, " tl=%d, ll=%d cons=%d\n", taglen, lenlen, cons);
    if (!cons)
    {
        if (ll < 0 || ll > len)
        {
            dump_printf(f, "%sBad length on primitive type. ll=%d len=%d\n",
                        level_str, ll, len);
            return 0;
        }
        return (int) (ll + (b - buf));
    }
    if (ll >= 0)
    {
        if (ll > len)
        {
            dump_printf(f, "%sBad length of constructed type ll=%d len=%d\n",
                        level_str, ll, len);
            return 0;
        }
        len = ll;
    }
    /* constructed - cycle through children */
    while ((ll == -1 && len >= 2) || (ll >= 0 && len))
    {
        if (ll == -1 && *b == 0 && *(b + 1) == 0)
            break;
        if (!(res = do_dumpBER(f, b, len, level + 1, offset + (int) (b - buf))))
        {
            dump_printf(f, "%s Dump of content element failed\n", level_str);
            return 0;
        }
        b += res;
        len -= res;
        if (len < 0)
        {
            dump_printf(f, "%sBad length\n", level_str);
            return 0;
        }
    }
    if (ll == -1)
    {
        if (len < 2)
        {
            dump_printf(f, "%sBuffer too short in indefinite length\n",
                        level_str);
            return 0;
        }
        return (int) ((b - buf) + 2);
    }
    return (int) (b - buf);
}

int odr_dumpBER(FILE *f, const char *buf, int len)
{
    return do_dumpBER(f, buf, len, 0, 0);
}

int odr_dumpBER_log(const char *buf, int len)
{
    return do_dumpBER(0, buf, len, 0, 0);
}
/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

