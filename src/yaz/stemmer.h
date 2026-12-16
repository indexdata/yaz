/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file stemmer.h
 * \brief Header for the stemming API.
 *
 * Simple wrapper to hide underlying implementation.
 */

#ifndef YAZ_STEMMER_H
#define YAZ_STEMMER_H

#include <yaz/yconfig.h>
#include <yaz/xmltypes.h>
#include "icu_I18N.h"
#include <yaz/log.h>

#include <unicode/ustring.h>  /* some more string fcns*/
#include <unicode/uchar.h>    /* char names           */


YAZ_BEGIN_CDECL

typedef struct yaz_stemmer_t *yaz_stemmer_p;

YAZ_EXPORT
yaz_stemmer_p yaz_stemmer_create(const char *locale, const char *rule, UErrorCode *status);

YAZ_EXPORT
yaz_stemmer_p yaz_stemmer_clone(yaz_stemmer_p stemmer);

YAZ_EXPORT
void yaz_stemmer_stem(yaz_stemmer_p stemmer, struct icu_buf_utf16 *dst, struct icu_buf_utf16* src, UErrorCode *status);

YAZ_EXPORT
void yaz_stemmer_destroy(yaz_stemmer_p stemmer);

#endif

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
