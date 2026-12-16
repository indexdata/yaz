/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/** \file mime.h
    \brief Small utility to manage MIME types
*/

#ifndef MIME_H
#define MIME_H

typedef struct yaz_mime_info *yaz_mime_types;

yaz_mime_types yaz_mime_types_create(void);
void yaz_mime_types_add(yaz_mime_types t, const char *suffix,
                        const char *mime_type);
const char *yaz_mime_lookup_suffix(yaz_mime_types t, const char *suffix);
const char *yaz_mime_lookup_fname(yaz_mime_types t, const char *fname);
void yaz_mime_types_destroy(yaz_mime_types t);

#endif

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
