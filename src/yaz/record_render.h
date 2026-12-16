/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file record_render.h
 * \brief Record render header
 */

#ifndef YAZ_RECORD_RENDER_H
#define YAZ_RECORD_RENDER_H

#include <stddef.h>
#include <yaz/yconfig.h>
#include <yaz/z-core.h>
#include <yaz/wrbuf.h>

YAZ_BEGIN_CDECL

/** \brief render records (ZOOM style)
    \param npr record structure to be rendered (Z39.50)
    \param schema for record (if known)
    \param wrbuf Working WRBUF
    \param type_spec format spec
    \param len length of returned buffer
    \retval !=0 buffer
    \retval =0 record could not be rendered

    txml; charset=marc-8
    xml; charset=utf-8
    txml; charset=marc-8; base64=/rec/my/text()
*/
YAZ_EXPORT
const char *yaz_record_render(Z_NamePlusRecord *npr, const char *schema,
                              WRBUF wrbuf,
                              const char *type_spec, int *len);

YAZ_END_CDECL

#endif
/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

