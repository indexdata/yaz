/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file ccl_stop_words.c
 * \brief Removes stop words from terms in RPN tree
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdio.h>
#include <string.h>
#include <yaz/ccl.h>
#include <yaz/nmem.h>

struct ccl_stop_info {
    char *qualname;
    char *term;
    struct ccl_stop_info *next;
};

struct ccl_stop_words {
    char *blank_chars;
    NMEM nmem; /* memory for removed items */
    struct ccl_stop_info *removed_items;
    struct ccl_stop_info **last_item; /* where next removed item goes */
    struct ccl_stop_info *info_item; /* item of last ccl_stop_words_info */
    int info_idx; /* index of info_item */
};

static void append_removed_item(ccl_stop_words_t csw,
                                const char *qname,
                                const char *t, size_t len)
{
    struct ccl_stop_info *csi = (struct ccl_stop_info *)
        nmem_malloc(csw->nmem, sizeof(*csi));
    if (qname)
        csi->qualname = nmem_strdup(csw->nmem, qname);
    else
        csi->qualname = 0;

    csi->term = (char *) nmem_malloc(csw->nmem, len+1);
    memcpy(csi->term, t, len);
    csi->term[len] = '\0';
    csi->next = 0;

    *csw->last_item = csi;
    csw->last_item = &csi->next;
}

static void reset_removed_items(ccl_stop_words_t csw)
{
    csw->removed_items = 0;
    csw->last_item = &csw->removed_items;
    csw->info_item = 0;
    csw->info_idx = 0;
}

ccl_stop_words_t ccl_stop_words_create(void)
{
    NMEM nmem = nmem_create();
    ccl_stop_words_t csw = (ccl_stop_words_t) xmalloc(sizeof(*csw));
    csw->nmem = nmem;
    reset_removed_items(csw);
    csw->blank_chars = xstrdup(" \r\n\t");
    return csw;
}

void ccl_stop_words_destroy(ccl_stop_words_t csw)
{
    if (csw)
    {
        nmem_destroy(csw->nmem);
        xfree(csw->blank_chars);
        xfree(csw);
    }
}

struct ccl_rpn_node *ccl_remove_stop_r(ccl_stop_words_t csw,
                                       CCL_bibset bibset,
                                       struct ccl_rpn_node *p)
{
    struct ccl_rpn_node *left, *right;
    switch (p->kind)
    {
    case CCL_RPN_AND:
    case CCL_RPN_OR:
    case CCL_RPN_NOT:
    case CCL_RPN_PROX:
        left = ccl_remove_stop_r(csw, bibset, p->u.p[0]);
        right = ccl_remove_stop_r(csw, bibset, p->u.p[1]);
        if (!left && p->kind == CCL_RPN_NOT)
        {
            /* NOT is not symmetric: with nothing left to exclude from,
               the excluded operand must not become the query */
            ccl_rpn_delete(right);
            right = 0;
        }
        /* a child may have been deleted or replaced by its own child */
        p->u.p[0] = left;
        p->u.p[1] = right;
        if (!left || !right)
        {
            /* we must delete our binary node and return child (if any) */
            p->u.p[0] = 0;
            p->u.p[1] = 0;
            ccl_rpn_delete(p);
            if (left)
                return left;
            else
                return right;
        }
        break;
    case CCL_RPN_SET:
        break;
    case CCL_RPN_TERM:
        if (p->u.t.term)
        {
            char *cp = p->u.t.term;
            char *dst = cp;

            /* Compact in one pass. Keep blanks before a removed word,
               but discard the word and its following blanks, as before. */
            while (*cp)
            {
                char *word;
                size_t len;

                while (*cp && strchr(csw->blank_chars, *cp))
                    *dst++ = *cp++;
                word = cp;
                while (*cp && !strchr(csw->blank_chars, *cp))
                    cp++;
                len = cp - word;
                if (!len)
                    break;
                if (ccl_search_stop(bibset, p->u.t.qual, word, len))
                {
                    append_removed_item(csw, p->u.t.qual, word, len);
                    while (*cp && strchr(csw->blank_chars, *cp))
                        cp++;
                }
                else
                {
                    memmove(dst, word, len);
                    dst += len;
                }
            }
            *dst = '\0';
        }
        /* chop right blanks .. and see if term it gets empty */
        if (p->u.t.term && csw->removed_items)
        {
            char *cp = p->u.t.term + strlen(p->u.t.term);
            while (1)
            {
                if (cp == p->u.t.term)
                {
                    /* term is empty / blank */
                    ccl_rpn_delete(p);
                    return 0;
                }
                if (!strchr(csw->blank_chars, cp[-1]))
                    break;
                /* chop right */
                cp[-1] = 0;
                --cp;
            }
        }
        break;
    }
    return p;
}

int ccl_stop_words_tree(ccl_stop_words_t csw,
                        CCL_bibset bibset, struct ccl_rpn_node **t)
{
    /* remove list items */
    nmem_reset(csw->nmem);
    reset_removed_items(csw);

    struct ccl_rpn_node *r = ccl_remove_stop_r(csw, bibset, *t);
    *t = r;
    if (csw->removed_items)
        return 1;
    return 0;
}

int ccl_stop_words_info(ccl_stop_words_t csw, int idx,
                        const char **qualname, const char **term)
{
    struct ccl_stop_info *csi = csw->removed_items;
    int i = 0;
    if (csw->info_item && idx >= csw->info_idx)
    {
        /* continue from the item of the last call */
        csi = csw->info_item;
        i = csw->info_idx;
    }
    while (csi && i < idx)
    {
        csi = csi->next;
        i++;
    }
    if (csi)
    {
        csw->info_item = csi;
        csw->info_idx = i;
        *qualname = csi->qualname;
        *term = csi->term;
        return 1;
    }
    return 0;
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

