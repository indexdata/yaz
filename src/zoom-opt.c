/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file zoom-opt.c
 * \brief Implements ZOOM options handling
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <assert.h>
#include <limits.h>
#include "zoom-p.h"

#include <yaz/xmalloc.h>
#include <yaz/snprintf.h>

struct ZOOM_options_entry {
    char *name;
    char *value;
    int len;                  /* of `value', which may contain NULs */
    struct ZOOM_options_entry *next;
};

struct ZOOM_options_p {
    YAZ_MUTEX mutex;          /* for refcount only */
    int refcount;
    void *callback_handle;
    ZOOM_options_callback callback_func;
    struct ZOOM_options_entry *entries;
    ZOOM_options parent1;
    ZOOM_options parent2;
};

static void set_value(struct ZOOM_options_entry **e,
                      const char *value, int len)
{
    (*e)->value = 0;
    (*e)->len = 0;
    if (value)
    {
        (*e)->value = (char *) xmalloc((size_t) len + 1);
        memcpy((*e)->value, value, len);
        (*e)->value[len] = '\0';
        (*e)->len = len;
    }
}

static void append_entry(struct ZOOM_options_entry **e,
                         const char *name, const char *value, int len)
{
    *e = (struct ZOOM_options_entry *) xmalloc(sizeof(**e));
    (*e)->name = xstrdup(name);
    set_value(e, value, len);
    (*e)->next = 0;
}

/* copies made so far. Options may be reached by more than one path, since
   each has two parents, but are only copied once */
struct options_copies {
    struct {
        ZOOM_options src;
        ZOOM_options dst;
    } *ar;
    size_t num;
    size_t max;
};

static ZOOM_options options_dup(ZOOM_options src, int with_callbacks,
                                struct options_copies *copies)
{
    if (!src)
        return 0;
    else
    {
        for (size_t i = 0; i < copies->num; i++)
            if (copies->ar[i].src == src)
            {
                ZOOM_options_addref(copies->ar[i].dst);
                return copies->ar[i].dst;
            }

        ZOOM_options dst = ZOOM_options_create();
        struct ZOOM_options_entry *src_e = src->entries;
        struct ZOOM_options_entry **dst_e = &dst->entries;

        while(src_e)
        {
            append_entry(dst_e, src_e->name, src_e->value, src_e->len);
            dst_e = &(*dst_e)->next;
            src_e = src_e->next;
        }
        if (with_callbacks)
        {
            dst->callback_func = src->callback_func;
            dst->callback_handle = src->callback_handle;
        }
        if (copies->num == copies->max)
        {
            copies->max = copies->max ? 2 * copies->max : 8;
            copies->ar = xrealloc(copies->ar,
                                  copies->max * sizeof(*copies->ar));
        }
        copies->ar[copies->num].src = src;
        copies->ar[copies->num].dst = dst;
        copies->num++;

        dst->parent1 = options_dup(src->parent1, with_callbacks, copies);
        dst->parent2 = options_dup(src->parent2, with_callbacks, copies);
        return dst;
    }
}

ZOOM_API(ZOOM_options)
    ZOOM_options_dup(ZOOM_options src)
{
    struct options_copies copies = {0, 0, 0};
    ZOOM_options dst = options_dup(src, 0, &copies);

    xfree(copies.ar);
    return dst;
}

/* Replaces the parents of opt with copies that nobody else refers to.
   Returns options that hold the old parents. Destroy it when values that
   were returned from them are no longer in use */
ZOOM_options ZOOM_options_detach(ZOOM_options opt)
{
    ZOOM_options parent1 = opt->parent1;
    ZOOM_options parent2 = opt->parent2;
    ZOOM_options old = ZOOM_options_create_with_parent2(parent1, parent2);
    struct options_copies copies = {0, 0, 0};

    opt->parent1 = options_dup(parent1, 1, &copies);
    opt->parent2 = options_dup(parent2, 1, &copies);
    xfree(copies.ar);
    ZOOM_options_destroy(parent1);
    ZOOM_options_destroy(parent2);
    return old;
}

ZOOM_API(ZOOM_options)
    ZOOM_options_create_with_parent(ZOOM_options parent)
{
    return ZOOM_options_create_with_parent2(parent, 0);
}

ZOOM_API(ZOOM_options)
    ZOOM_options_create(void)
{
    return ZOOM_options_create_with_parent(0);
}


ZOOM_API(ZOOM_options)
    ZOOM_options_create_with_parent2(ZOOM_options parent1,
                                     ZOOM_options parent2)
{
    ZOOM_options opt = (ZOOM_options) xmalloc(sizeof(*opt));

    opt->mutex = 0;
    yaz_mutex_create(&opt->mutex);
    opt->refcount = 1;
    opt->callback_func = 0;
    opt->callback_handle = 0;
    opt->entries = 0;
    opt->parent1= parent1;
    if (parent1)
        ZOOM_options_addref(parent1);
    opt->parent2= parent2;
    if (parent2)
        ZOOM_options_addref(parent2);
    return opt;
}


void ZOOM_options_addref(ZOOM_options opt)
{
    yaz_mutex_enter(opt->mutex);
    (opt->refcount)++;
    yaz_mutex_leave(opt->mutex);
}

ZOOM_API(ZOOM_options_callback)
    ZOOM_options_set_callback (
    ZOOM_options opt,
    ZOOM_options_callback callback_func,
    void *callback_handle)
{
    assert(opt);
    ZOOM_options_callback callback_old = opt->callback_func;
    opt->callback_func = callback_func;
    opt->callback_handle = callback_handle;
    return callback_old;
}

ZOOM_API(void)
    ZOOM_options_destroy(ZOOM_options opt)
{
    if (!opt)
        return;
    yaz_mutex_enter(opt->mutex);
    int refcount = --(opt->refcount);
    yaz_mutex_leave(opt->mutex);
    if (refcount == 0)
    {
        ZOOM_options_destroy(opt->parent1);
        ZOOM_options_destroy(opt->parent2);
        struct ZOOM_options_entry *e = opt->entries;
        while (e)
        {
            struct ZOOM_options_entry *e0 = e;
            xfree(e->name);
            xfree(e->value);
            e = e->next;
            xfree(e0);
        }
        yaz_mutex_destroy(&opt->mutex);
        xfree(opt);
    }
}


ZOOM_API(void)
    ZOOM_options_setl(ZOOM_options opt, const char *name, const char *value,
                      int len)
{
    struct ZOOM_options_entry **e = &opt->entries;
    while (*e)
    {
        if (!strcmp((*e)->name, name))
        {
            xfree((*e)->value);
            set_value(e, value, len);
            return;
        }
        e = &(*e)->next;
    }
    append_entry(e, name, value, len);
}

ZOOM_API(void)
    ZOOM_options_set(ZOOM_options opt, const char *name, const char *value)
{
    size_t len = 0;
    if (value)
    {
        len = strlen(value);
        if (len > INT_MAX)
            len = INT_MAX;
    }
    ZOOM_options_setl(opt, name, value, (int) len);
}

ZOOM_API(const char *)
    ZOOM_options_getl(ZOOM_options opt, const char *name, int *lenp)
{
    const char *v = 0;
    if (!opt)
        return 0;
    if (opt->callback_func)
    {
        v = (*opt->callback_func)(opt->callback_handle, name);
        if (v)
        {
            size_t len = strlen(v);
            if (len > INT_MAX)
                len = INT_MAX;
            *lenp = (int) len;
        }
    }
    if (!v)
    {
        for (struct ZOOM_options_entry *e = opt->entries; e; e = e->next)
            if (!strcmp(e->name, name))
            {
                v = e->value;
                *lenp = e->len;
                break;
            }
    }
    if (!v)
        v = ZOOM_options_getl(opt->parent1, name, lenp);
    if (!v)
        v = ZOOM_options_getl(opt->parent2, name, lenp);
    return v;
}

ZOOM_API(const char *)
    ZOOM_options_get(ZOOM_options opt, const char *name)
{
    int dummy;
    return ZOOM_options_getl(opt, name, &dummy);
}

ZOOM_API(int)
    ZOOM_options_get_bool(ZOOM_options opt, const char *name, int defa)
{
    const char *v = ZOOM_options_get(opt, name);

    if (!v)
        return defa;
    if (!strcmp(v, "1") || !strcmp(v, "T"))
        return 1;
    return 0;
}

ZOOM_API(int)
    ZOOM_options_get_int(ZOOM_options opt, const char *name, int defa)
{
    const char *v = ZOOM_options_get(opt, name);

    if (!v || !*v)
        return defa;
    return atoi(v);
}

ZOOM_API(void)
ZOOM_options_set_int(ZOOM_options opt, const char *name, int value)
{
    char s[40];

    yaz_snprintf(s, sizeof(s), "%d", value);
    ZOOM_options_set(opt, name, s);
}

void ZOOM_options_set_odr_int(ZOOM_options opt, const char *name, Odr_int value)
{
    char s[40];

    yaz_snprintf(s, sizeof(s), ODR_INT_PRINTF, value);
    ZOOM_options_set(opt, name, s);
}

/* Removes the options whose names start with prefix, but not from parents */
void ZOOM_options_remove_prefix(ZOOM_options opt, const char *prefix)
{
    struct ZOOM_options_entry **e = &opt->entries;

    while (*e)
    {
        struct ZOOM_options_entry *this_e = *e;

        if (!strncmp(this_e->name, prefix, strlen(prefix)))
        {
            *e = this_e->next;
            xfree(this_e->name);
            xfree(this_e->value);
            xfree(this_e);
        }
        else
            e = &this_e->next;
    }
}


/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

