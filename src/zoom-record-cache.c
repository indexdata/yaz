/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file zoom-record-cache.c
 * \brief Implements ZOOM record caching
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <assert.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include "zoom-p.h"
#include "odr-priv.h"

#include <yaz/diagbib1.h>
#include <yaz/record_render.h>

/* text returned by ZOOM_record_get. Lives as long as its record */
struct ZOOM_record_text {
    struct ZOOM_record_text *next;
    size_t len;
    char buf[];
};

struct ZOOM_record_p {
    ODR odr;
    struct ZOOM_record_text *texts;

    Z_NamePlusRecord *npr;
    const char *schema;

    const char *diag_uri;
    const char *diag_message;
    const char *diag_details;
    const char *diag_set;
};

struct ZOOM_record_cache_p {
    struct ZOOM_record_p rec;
    char *elementSetName;
    char *syntax;
    char *schema;
    int pos;
    ZOOM_record_cache next;
};

static size_t record_hash(Odr_int pos, size_t size)
{
    if (pos < 0)
        pos = 0;
    return pos % size;
}

/* doubles the number of buckets, so that chains stay short no matter
   how many records a result set holds */
static void record_hash_grow(ZOOM_resultset r)
{
    size_t i, size = r->record_hash_size * 2;
    ZOOM_record_cache *hash = (ZOOM_record_cache *)
        odr_malloc(r->odr, size * sizeof(*hash));

    for (i = 0; i < size; i++)
        hash[i] = 0;
    for (i = 0; i < r->record_hash_size; i++)
    {
        ZOOM_record_cache rc = r->record_hash[i];
        while (rc)
        {
            ZOOM_record_cache next = rc->next;
            size_t h = record_hash(rc->pos, size);

            rc->next = hash[h];
            hash[h] = rc;
            rc = next;
        }
    }
    r->record_hash = hash;
    r->record_hash_size = size;
}

/* A result set that was released (ZOOM_resultset_release) while a task
   for it was pending has no connection; its records are still cached */
static void put_recv_record_event(ZOOM_resultset r)
{
    if (r->connection)
    {
        ZOOM_Event event = ZOOM_Event_create(ZOOM_EVENT_RECV_RECORD);
        ZOOM_connection_put_event(r->connection, event);
    }
}

static ZOOM_record record_cache_add(ZOOM_resultset r,
                                    Z_NamePlusRecord *npr,
                                    int pos,
                                    const char *syntax,
                                    const char *elementSetName,
                                    const char *schema,
                                    Z_SRW_diagnostic *diag)
{
    ZOOM_record_cache rc = 0;

    put_recv_record_event(r);

    for (rc = r->record_hash[record_hash(pos, r->record_hash_size)]; rc;
         rc = rc->next)
    {
        if (pos == rc->pos
            && yaz_strcmp_null(schema, rc->schema) == 0
            && yaz_strcmp_null(elementSetName,rc->elementSetName) == 0
            && yaz_strcmp_null(syntax, rc->syntax) == 0)
            break;
    }
    if (!rc)
    {
        if (r->record_hash_count >= r->record_hash_size)
            record_hash_grow(r);
        size_t h = record_hash(pos, r->record_hash_size);
        rc = (ZOOM_record_cache) odr_malloc(r->record_odr, sizeof(*rc));
        rc->rec.odr = 0;
        rc->rec.texts = 0;
        rc->elementSetName = odr_strdup_null(r->record_odr, elementSetName);

        rc->syntax = odr_strdup_null(r->record_odr, syntax);

        rc->schema = odr_strdup_null(r->record_odr, schema);

        rc->pos = pos;
        rc->next = r->record_hash[h];
        r->record_hash[h] = rc;
        r->record_hash_count++;
    }

    rc->rec.npr = npr;
    rc->rec.schema = odr_strdup_null(r->record_odr, schema);
    rc->rec.diag_set = 0;
    rc->rec.diag_uri = 0;
    rc->rec.diag_message = 0;
    rc->rec.diag_details = 0;
    if (diag)
    {
        if (diag->uri)
        {
            const char *cp = strrchr(diag->uri, '/');
            if (cp)
                rc->rec.diag_set = odr_strdupn(r->record_odr, diag->uri,
                                               cp - diag->uri);
            else
                rc->rec.diag_set = odr_strdup(r->record_odr, diag->uri);
            rc->rec.diag_uri = odr_strdup(r->record_odr, diag->uri);
        }
        rc->rec.diag_message = odr_strdup_null(r->record_odr, diag->message);
        rc->rec.diag_details = odr_strdup_null(r->record_odr, diag->details);
    }
    return &rc->rec;
}

void ZOOM_record_cache_add(ZOOM_resultset r, Z_NamePlusRecord *npr,
                           int pos,
                           const char *syntax, const char *elementSetName,
                           const char *schema,
                           Z_SRW_diagnostic *diag)
{
    record_cache_add(r, npr, pos, syntax, elementSetName, schema, diag);
    ZOOM_memcached_add(r, npr, pos, syntax, elementSetName, schema, diag);
}

ZOOM_record ZOOM_record_cache_lookup_i(ZOOM_resultset r, Odr_int pos,
                                       const char *syntax,
                                       const char *elementSetName,
                                       const char *schema)
{
    if (pos > INT_MAX)
        return 0;
    ZOOM_record_cache rc;
    for (rc = r->record_hash[record_hash(pos, r->record_hash_size)]; rc;
         rc = rc->next)
    {
        if (pos == rc->pos)
        {
            if (yaz_strcmp_null(schema, rc->schema))
                continue;
            if (yaz_strcmp_null(elementSetName,rc->elementSetName))
                continue;
            if (yaz_strcmp_null(syntax, rc->syntax))
                continue;
            return &rc->rec;
        }
    }
    return 0;
}

ZOOM_record ZOOM_record_cache_lookup(ZOOM_resultset r, int pos,
                                     const char *syntax,
                                     const char *elementSetName,
                                     const char *schema)
{
    ZOOM_record rec = ZOOM_record_cache_lookup_i(r, pos, syntax,
                                                 elementSetName, schema);
    if (rec)
    {
        put_recv_record_event(r);
        return rec;
    }
    Z_NamePlusRecord *npr =
        ZOOM_memcached_lookup(r, pos, syntax, elementSetName, schema);
    if (npr)
        return record_cache_add(r, npr, pos, syntax, elementSetName,
                                schema, 0);
    return 0;
}

ZOOM_API(ZOOM_record)
    ZOOM_record_clone(ZOOM_record srec)
{
    ODR odr_enc = odr_createmem(ODR_ENCODE);
    if (!z_NamePlusRecord(odr_enc, &srec->npr, 0, 0))
    {
        odr_destroy(odr_enc);
        return 0;
    }
    int size;
    char *buf = odr_getbuf(odr_enc, &size, 0);

    ZOOM_record nrec = (ZOOM_record) xmalloc(sizeof(*nrec));
    nrec->odr = odr_createmem(ODR_DECODE);
    nrec->texts = 0;
    odr_setbuf(nrec->odr, buf, size, 0);
    if (!z_NamePlusRecord(nrec->odr, &nrec->npr, 0, 0))
    {
        odr_destroy(odr_enc);
        /* a partially decoded record must not be returned */
        ZOOM_record_destroy(nrec);
        return 0;
    }

    nrec->schema = odr_strdup_null(nrec->odr, srec->schema);
    nrec->diag_uri = odr_strdup_null(nrec->odr, srec->diag_uri);
    nrec->diag_message = odr_strdup_null(nrec->odr, srec->diag_message);
    nrec->diag_details = odr_strdup_null(nrec->odr, srec->diag_details);
    nrec->diag_set = odr_strdup_null(nrec->odr, srec->diag_set);
    odr_destroy(odr_enc);
    return nrec;
}

static void ZOOM_record_release(ZOOM_record rec)
{
    if (!rec)
        return;

    while (rec->texts)
    {
        struct ZOOM_record_text *t = rec->texts;
        rec->texts = t->next;
        xfree(t);
    }

    if (rec->odr)
        odr_destroy(rec->odr);
}

ZOOM_API(void)
    ZOOM_resultset_cache_reset(ZOOM_resultset r)
{
    for (size_t i = 0; i<r->record_hash_size; i++)
    {
        for (ZOOM_record_cache rc = r->record_hash[i]; rc; rc = rc->next)
        {
            ZOOM_record_release(&rc->rec);
        }
        r->record_hash[i] = 0;
    }
    r->record_hash_count = 0;
    /* Free cache entries and the records they refer to. */
    odr_reset(r->record_odr);
}

/* returns a copy of buf that the record owns. An existing copy is reused,
   so that the record does not grow if the same text is asked for again */
static const char *record_keep_text(ZOOM_record rec,
                                    const char *buf, size_t len)
{
    struct ZOOM_record_text *t;

    for (t = rec->texts; t; t = t->next)
        if (t->len == len && !memcmp(t->buf, buf, len))
            return t->buf;
    t = (struct ZOOM_record_text *) xmalloc(sizeof(*t) + len + 1);
    memcpy(t->buf, buf, len);
    t->buf[len] = '\0';
    t->len = len;
    t->next = rec->texts;
    rec->texts = t;
    return t->buf;
}

ZOOM_API(const char *)
    ZOOM_record_get(ZOOM_record rec, const char *type_spec, int *len)
{
    if (len)
        *len = 0; /* default return */

    if (!rec || !rec->npr)
        return 0;

    /* The result is either part of the record or made in w. That depends
       on the record syntax, which the server decides, so the caller can not
       tell. Make both valid for as long as the record */
    WRBUF w = wrbuf_alloc();
    const char *ret =
        yaz_record_render(rec->npr, rec->schema, w, type_spec, len);
    if (ret == wrbuf_buf(w))
        ret = record_keep_text(rec, ret, wrbuf_len(w));
    wrbuf_destroy(w);
    return ret;
}

ZOOM_API(int)
    ZOOM_record_error(ZOOM_record rec, const char **cp,
                      const char **addinfo, const char **diagset)
{
    if (!rec)
        return 0;

    Z_NamePlusRecord *npr = rec->npr;
    if (rec->diag_uri)
    {
        if (cp)
            *cp = rec->diag_message;
        if (addinfo)
            *addinfo = rec->diag_details;
        if (diagset)
            *diagset = rec->diag_set;
        return ZOOM_uri_to_code(rec->diag_uri);
    }
    if (npr && npr->which == Z_NamePlusRecord_surrogateDiagnostic)
    {
        Z_DiagRec *diag_rec = npr->u.surrogateDiagnostic;
        int error = YAZ_BIB1_UNSPECIFIED_ERROR;
        const char *add = 0;

        if (diag_rec->which == Z_DiagRec_defaultFormat)
        {
            Z_DefaultDiagFormat *ddf = diag_rec->u.defaultFormat;
            oid_class oclass;

            error = odr_int_to_int(*ddf->condition);
            switch (ddf->which)
            {
            case Z_DefaultDiagFormat_v2Addinfo:
                add = ddf->u.v2Addinfo;
                break;
            case Z_DefaultDiagFormat_v3Addinfo:
                add = ddf->u.v3Addinfo;
                break;
            }
            if (diagset)
                *diagset =
                    yaz_oid_to_string(yaz_oid_std(),
                                      ddf->diagnosticSetId, &oclass);
        }
        else
        {
            if (diagset)
                *diagset = "Bib-1";
        }
        if (addinfo)
            *addinfo = add ? add : "";
        if (cp)
            *cp = diagbib1_str(error);
        return error;
    }
    return 0;
}

ZOOM_API(void)
    ZOOM_record_destroy(ZOOM_record rec)
{
    ZOOM_record_release(rec);
    xfree(rec);
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

