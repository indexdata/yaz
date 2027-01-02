/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file sortspec.c
 * \brief Implements SortSpec parsing.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <yaz/matchstr.h>

#include <yaz/z-core.h>
#include <yaz/sortspec.h>
#include <yaz/oid_db.h>
#include <yaz/wrbuf.h>
#include <yaz/querytowrbuf.h>
#include "solr-p.h"

#define SORT_SPEC_SPACE " \f\r\n\t\v"

/* SRU 1.1 missing values that are not constants */
static const char *sru_missing_keywords[] = {
    "abort", "highValue", "lowValue", "omit", 0
};

/* A sort field and a missing value are any strings; they may come from a
   remote client. Returns 1 if the string is not empty and has no white
   space, no control characters and none of the special characters. */
static int is_plain(const char *buf, size_t len, const char *special)
{
    for (size_t i = 0; i < len; i++)
        if ((unsigned char) buf[i] <= ' ' || strchr(special, buf[i]))
            return 0;
    return len > 0;
}

/* returns 1 if the string is exactly one double quoted string */
static int is_quoted(const char *buf, size_t len)
{
    size_t i;

    if (len < 2 || *buf != '"')
        return 0;
    for (i = 1; i < len && buf[i] != '"'; i++)
        if (buf[i] == '\\')
            i++;
    return i == len - 1;
}

/* Writes a missing value as one token. CQL and SRU 1.1 sortkeys have the
   same notation for a quoted string. A value that is quoted already is
   written as it is. A keyword is quoted to make it a constant. */
static int put_missing_value(WRBUF w, const Odr_oct *value,
                             const char *special, const char **keywords)
{
    const char *buf = (const char *) value->buf;
    size_t len = value->len;
    int is_keyword = 0;

    for (; keywords && *keywords; keywords++)
        if (len == strlen(*keywords) && !memcmp(buf, *keywords, len))
            is_keyword = 1;
    if (len && memchr(buf, '\0', len))
        return -1;
    if ((is_plain(buf, len, special) && !is_keyword) || is_quoted(buf, len))
        wrbuf_write(w, buf, len);
    else
    {
        wrbuf_putc(w, '"');
        for (size_t i = 0; i < len; i++)
        {
            if (buf[i] == '"' || buf[i] == '\\')
                wrbuf_putc(w, '\\');
            wrbuf_putc(w, buf[i]);
        }
        wrbuf_putc(w, '"');
    }
    return 0;
}

/* Returns next SRU 1.1 sortkeys argument; 0 if there are no more. A comma
   in a quoted string does not end it. */
static char *next_sortkeys_arg(char **cpp)
{
    char *arg = *cpp;
    char *cp = arg;

    if (!arg)
        return 0;
    if (*cp == '"')
        for (cp++; *cp && *cp != '"'; cp++)
            if (*cp == '\\' && cp[1])
                cp++;
    cp += strcspn(cp, ",");
    if (*cp)
    {
        *cp = '\0';
        *cpp = cp + 1;
    }
    else
        *cpp = 0;
    return arg;
}

/* returns next word, whatever its length; 0 if there are no more */
static char *next_word(ODR out, const char **arg)
{
    const char *cp = *arg + strspn(*arg, SORT_SPEC_SPACE);
    size_t len = strcspn(cp, SORT_SPEC_SPACE);

    *arg = cp + len;
    return len ? odr_strdupn(out, cp, len) : 0;
}

Z_SortKeySpecList *yaz_sort_spec(ODR out, const char *arg)
{
    char *sort_string, *sort_flags;
    Z_SortKeySpecList *sksl = (Z_SortKeySpecList *)
        odr_malloc(out, sizeof(*sksl));
    const int max_specs = 20;

    sksl->num_specs = 0;
    sksl->specs = (Z_SortKeySpec **)
        odr_malloc(out, sizeof(*sksl->specs) * max_specs);

    while ((sort_string = next_word(out, &arg)) &&
           (sort_flags = next_word(out, &arg)))
    {
        char *sort_string_sep;
        Z_SortKeySpec *sks;
        Z_SortKey *sk;

        if (sksl->num_specs == max_specs)
            return 0;
        sks = (Z_SortKeySpec *) odr_malloc(out, sizeof(*sks));
        sk = (Z_SortKey *) odr_malloc(out, sizeof(*sk));

        sksl->specs[sksl->num_specs++] = sks;
        sks->sortElement = (Z_SortElement *)
            odr_malloc(out, sizeof(*sks->sortElement));
        sks->sortElement->which = Z_SortElement_generic;
        sks->sortElement->u.generic = sk;

        if ((sort_string_sep = strchr(sort_string, '=')))
        {
            int i = 0;
            sk->which = Z_SortKey_sortAttributes;
            sk->u.sortAttributes = (Z_SortAttributes *)
                odr_malloc(out, sizeof(*sk->u.sortAttributes));
            sk->u.sortAttributes->id = odr_oiddup(out, yaz_oid_attset_bib_1);
            sk->u.sortAttributes->list = (Z_AttributeList *)
                odr_malloc(out, sizeof(*sk->u.sortAttributes->list));
            sk->u.sortAttributes->list->attributes = (Z_AttributeElement **)
                odr_malloc(out, 10 *
                            sizeof(*sk->u.sortAttributes->list->attributes));
            while (i < 10 && sort_string && sort_string_sep)
            {
                Z_AttributeElement *el = (Z_AttributeElement *)
                    odr_malloc(out, sizeof(*el));
                sk->u.sortAttributes->list->attributes[i] = el;
                el->attributeSet = 0;
                el->attributeType = odr_intdup(out, atoi(sort_string));
                el->which = Z_AttributeValue_numeric;
                el->value.numeric =
                    odr_intdup(out, odr_atoi(sort_string_sep + 1));
                i++;
                sort_string = strchr(sort_string, ',');
                if (sort_string)
                {
                    sort_string++;
                    sort_string_sep = strchr(sort_string, '=');
                }
            }
            sk->u.sortAttributes->list->num_attributes = i;
        }
        else
        {
            sk->which = Z_SortKey_sortField;
            sk->u.sortField = odr_strdup (out, sort_string);
        }
        sks->sortRelation = odr_intdup(out, Z_SortKeySpec_ascending);
        sks->caseSensitivity = odr_intdup(out, Z_SortKeySpec_caseInsensitive);

        sks->which = Z_SortKeySpec_null;
        sks->u.null = odr_nullval ();

        for (int i = 0; sort_flags[i]; i++)
        {
            switch (sort_flags[i])
            {
            case 'd':
            case 'D':
            case '>':
                *sks->sortRelation = Z_SortKeySpec_descending;
                break;
            case 'a':
            case 'A':
            case '<':
                *sks->sortRelation = Z_SortKeySpec_ascending;
                break;
            case 'i':
            case 'I':
                *sks->caseSensitivity = Z_SortKeySpec_caseInsensitive;
                break;
            case 'S':
            case 's':
                *sks->caseSensitivity = Z_SortKeySpec_caseSensitive;
                break;
            case '!':
                sks->which = Z_SortKeySpec_abort;
                sks->u.abort = odr_nullval();
                break;
            case '=':
                sks->which = Z_SortKeySpec_missingValueData;
                sks->u.missingValueData = (Odr_oct*)
                    odr_malloc(out, sizeof(Odr_oct));
                i++;
                sks->u.missingValueData->len = (int) strlen(sort_flags + i);
                sks->u.missingValueData->buf = odr_strdup(out, sort_flags + i);
                i += sks->u.missingValueData->len - 1;
                break;
            }
        }
    }
    if (!sksl->num_specs)
        return 0;
    return sksl;
}

int yaz_sort_spec_to_cql(Z_SortKeySpecList *sksl, WRBUF w)
{
    for (int i = 0; i < sksl->num_specs; i++)
    {
        Z_SortKeySpec *sks = sksl->specs[i];

        if (sks->sortElement->which != Z_SortElement_generic)
            return -1;

        Z_SortKey *sk = sks->sortElement->u.generic;
        if (i)
            wrbuf_puts(w, " ");
        else
            wrbuf_puts(w, " SORTBY ");
        if (sk->which == Z_SortKey_sortAttributes)
            return -1;
        else if (sk->which == Z_SortKey_sortField)
        {
            if (!is_plain(sk->u.sortField, strlen(sk->u.sortField),
                          "()=<>/\"\\"))
                return -1;
            wrbuf_puts(w, sk->u.sortField);
        }
        else
            return -1;
        switch (*sks->sortRelation)
        {
        case Z_SortKeySpec_ascending:
            wrbuf_puts(w, "/ascending");
            break;
        case Z_SortKeySpec_descending:
            wrbuf_puts(w, "/descending");
            break;
        default:
            return -1;
        }
        switch (*sks->caseSensitivity)
        {
        case Z_SortKeySpec_caseSensitive:
            wrbuf_puts(w, "/respectCase");
            break;
        case Z_SortKeySpec_caseInsensitive:
            wrbuf_puts(w, "/ignoreCase");
            break;
        }
        switch (sks->which)
        {
        case Z_SortKeySpec_null:
            break;
        case Z_SortKeySpec_abort:
            wrbuf_puts(w, "/missingFail");
            break;
        case Z_SortKeySpec_missingValueData:
            wrbuf_puts(w, "/missingValue=");
            if (put_missing_value(w, sks->u.missingValueData,
                                  "()=<>/\"\\", 0))
                return -1;
            break;
        }
    }
    return 0;
}

int yaz_sort_spec_to_type7(Z_SortKeySpecList *sksl, WRBUF pqf)
{
    for (int i = 0; i < sksl->num_specs; i++)
    {
        Z_SortKeySpec *sks = sksl->specs[i];

        if (sks->sortElement->which != Z_SortElement_generic)
            return -1;

        Z_SortKey *sk = sks->sortElement->u.generic;

        wrbuf_insert(pqf, 0, "@or ", 4);

        if (sk->which == Z_SortKey_sortAttributes)
        {
            for (int j = 0; j < sk->u.sortAttributes->list->num_attributes; j++)
            {
                Z_AttributeElement *el =
                    sk->u.sortAttributes->list->attributes[j];
                if (el->which != Z_AttributeValue_numeric)
                    return -1;
                wrbuf_printf(pqf, " @attr " ODR_INT_PRINTF "=" ODR_INT_PRINTF,
                             *el->attributeType, *el->value.numeric);
            }
        }
        else if (sk->which == Z_SortKey_sortField)
        {
            /* sortField is any string; keep it a single PQF token */
            WRBUF w = wrbuf_alloc();

            wrbuf_puts(w, "1=");
            wrbuf_puts(w, sk->u.sortField);
            wrbuf_puts(pqf, " @attr ");
            yaz_encode_pqf_term2(pqf, wrbuf_buf(w), wrbuf_len(w));
            wrbuf_cut_right(pqf, 1); /* blank after the token */
            wrbuf_destroy(w);
        }
        else
            return -1;
        switch (*sks->sortRelation)
        {
        case Z_SortKeySpec_ascending:
            wrbuf_puts(pqf, " @attr 7=1 ");
            break;
        case Z_SortKeySpec_descending:
            wrbuf_puts(pqf, " @attr 7=2 ");
            break;
        default:
            return -1; /* no type-7 equivalent */
        }
        wrbuf_printf(pqf, "%d", i);
    }
    return 0;
}

int yaz_sort_spec_to_srw_sortkeys(Z_SortKeySpecList *sksl, WRBUF w)
{
    for (int i = 0; i < sksl->num_specs; i++)
    {
        Z_SortKeySpec *sks = sksl->specs[i];

        if (sks->sortElement->which != Z_SortElement_generic)
            return -1;

        Z_SortKey *sk = sks->sortElement->u.generic;

        if (i)
            wrbuf_puts(w, " ");

        if (sk->which == Z_SortKey_sortAttributes)
            return -1;
        else if (sk->which == Z_SortKey_sortField)
        {
            if (!is_plain(sk->u.sortField, strlen(sk->u.sortField),
                          ",\"\\"))
                return -1;
            wrbuf_puts(w, sk->u.sortField);
        }
        else
            return -1;
        wrbuf_puts(w, ",,"); /* path is absent */
        switch (*sks->sortRelation)
        {
        case Z_SortKeySpec_ascending:
            wrbuf_puts(w, "1");
            break;
        case Z_SortKeySpec_descending:
            wrbuf_puts(w, "0");
            break;
        default:
            /* without @attr 7 the key would be an ordinary search term */
            return -1;
        }
        wrbuf_puts(w, ",");
        switch (*sks->caseSensitivity)
        {
        case Z_SortKeySpec_caseSensitive:
            wrbuf_puts(w, "1");
            break;
        case Z_SortKeySpec_caseInsensitive:
            wrbuf_puts(w, "0");
            break;
        default:
            return -1;
        }
        wrbuf_puts(w, ",");
        switch (sks->which)
        {
        case Z_SortKeySpec_null:
            wrbuf_puts(w, "highValue");
            break;
        case Z_SortKeySpec_abort:
            wrbuf_puts(w, "abort");
            break;
        case Z_SortKeySpec_missingValueData:
            /* servers split sortkeys at each blank, also a quoted one */
            if (sks->u.missingValueData->len &&
                !is_plain((const char *) sks->u.missingValueData->buf,
                          sks->u.missingValueData->len, ""))
                return -1;
            if (put_missing_value(w, sks->u.missingValueData, ",\"\\",
                                  sru_missing_keywords))
                return -1;
            break;
        }
    }
    return 0;
}

int yaz_sort_spec_to_solr_sortkeys(Z_SortKeySpecList *sksl, WRBUF w)
{
    for (int i = 0; i < sksl->num_specs; i++)
    {
        Z_SortKeySpec *sks = sksl->specs[i];

        if (sks->sortElement->which != Z_SortElement_generic)
            return -1;

        Z_SortKey *sk = sks->sortElement->u.generic;

        if (i)
            wrbuf_puts(w, ",");

        if (sk->which == Z_SortKey_sortAttributes)
            return -1;
        else if (sk->which == Z_SortKey_sortField)
        {
            /* not a list of keys, a function query or a parameter */
            if (!yaz_solr_is_field_name(sk->u.sortField) ||
                strpbrk(sk->u.sortField, ",$"))
                return -1;
            wrbuf_puts(w, sk->u.sortField);
        }
        else
            return -1;
        switch (*sks->sortRelation)
        {
        case Z_SortKeySpec_ascending:
            wrbuf_puts(w, " asc");
            break;
        case Z_SortKeySpec_descending:
            wrbuf_puts(w, " desc");
            break;
        default:
            return -1;
        }
    }
    return 0;
}


int yaz_srw_sortkeys_to_sort_spec(const char *srw_sortkeys, WRBUF w)
{
    /* sru sortkey layout: path,schema,ascending,caseSensitive,missingValue */
    /* see cql_sortby_to_sortkeys of YAZ. */
    char **sortspec;
    int num_sortspec = 0;
    NMEM nmem = nmem_create();
    int ret = 0;

    if (srw_sortkeys)
        nmem_strsplit_blank(nmem, srw_sortkeys, &sortspec, &num_sortspec);
    for (int i = 0; i < num_sortspec; i++)
    {
        char *arg[5] = { 0 };
        char *cp = sortspec[i];
        int ascending = 1;
        int case_sensitive = 0;
        const char *missing = 0;

        for (int j = 0; j < 5; j++)
            arg[j] = next_sortkeys_arg(&cp);

        if (arg[2] && arg[2][0])
            ascending = atoi(arg[2]);
        if (arg[3] && arg[3][0])
            case_sensitive = atoi(arg[3]);
        if (arg[4] && arg[4][0])
            missing = arg[4];

        if (i)
            wrbuf_puts(w, " ");

        /* In a sort spec '=' makes an attribute list. A quoted path is not
           supported: it could be taken for the name without the quotes */
        if (!is_plain(arg[0], strlen(arg[0]), "=\"\\") ||
            (missing && !is_plain(missing, strlen(missing), "")) ||
            (missing && *missing == '"' &&
             !is_quoted(missing, strlen(missing))))
        {
            ret = -1;
            break;
        }

        wrbuf_puts(w, arg[0]); /* field */
        wrbuf_puts(w, " ");

        wrbuf_puts(w, ascending ? "a" : "d");
        wrbuf_puts(w, case_sensitive ? "s" : "i");
        if (missing)
        {
            if (!strcmp(missing, "omit")) {
                ;
            }
            else if (!strcmp(missing, "abort"))
                wrbuf_puts(w, "!");
            else if (!strcmp(missing, "lowValue")) {
                ;
            }
            else if (!strcmp(missing, "highValue")) {
                ;
            }
            else
            {
                wrbuf_puts(w, "=");
                if (*missing != '"')
                    wrbuf_puts(w, missing);
                else
                    for (missing++; missing[1]; missing++)
                    {
                        if (*missing == '\\')
                            missing++;
                        wrbuf_putc(w, *missing);
                    }
            }
        }
    }
    nmem_destroy(nmem);
    return ret;
}

int yaz_solr_sortkeys_to_sort_spec(const char *solr_sortkeys, WRBUF w)
{
    /* Solr sortkey layout: field order[, field order] */
    /* see cql_sortby_to_sortkeys of YAZ. */
    char **sortspec;
    int num_sortspec = 0;
    NMEM nmem = nmem_create();
    int ret = 0;

    if (solr_sortkeys)
        nmem_strsplit(nmem, ",", solr_sortkeys, &sortspec, &num_sortspec);
    for (int i = 0; i < num_sortspec; i++)
    {
        char **arg;
        int num_arg;
        char order = 'a';
        int case_sensitive = 0;
        nmem_strsplitx(nmem, " ", sortspec[i], &arg, &num_arg, 0);

        if (num_arg != 2)
        {
            ret = -1;
            break;
        }

        if (!yaz_matchstr(arg[1], "asc"))
                order = 'a';
        else if (!yaz_matchstr(arg[1], "desc"))
            order = 'd';
        else
        {
            ret = -1;
            break;
        }

        if (i)
            wrbuf_puts(w, " ");

        /* in a sort spec '=' makes an attribute list */
        if (!is_plain(arg[0], strlen(arg[0]), "="))
        {
            ret = -1;
            break;
        }

        wrbuf_puts(w, arg[0]); /* field */
        wrbuf_puts(w, " ");

        wrbuf_putc(w, order);
        wrbuf_puts(w, case_sensitive ? "s" : "i");
    }
    nmem_destroy(nmem);
    return ret;
}


/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

