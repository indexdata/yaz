/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file base64.h
 * \brief Header for Base64 utilities
 */

#ifndef YAZ_BASE64_H
#define YAZ_BASE64_H

#include <yaz/yconfig.h>

YAZ_BEGIN_CDECL

/** \brief encodes Base64 string
    \param in input string
    \param out resulting Base64 string

    The out buffer should at least be of size:

    (strlen(in)*8) / 6 + 12
*/
YAZ_EXPORT
void yaz_base64encode(const char *in, char *out);

/** \brief decodes Base64 string
    \param in input Base64 encoded string
    \param out result string
    \retval 0 OK
    \retval -1 invalid character

    The out buffer should at least be of size:

    strlen(in) + 1

    The out buffer is null-terminated in all cases. On failure it holds
    what was decoded before the invalid character.
*/
YAZ_EXPORT
int yaz_base64decode(const char *in, char *out);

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

