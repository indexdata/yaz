/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file
 * \brief Header for errno utilities
 */
#ifndef YAZ_ERRNO_H
#define YAZ_ERRNO_H

#include <yaz/yconfig.h>
#include <stddef.h>

YAZ_BEGIN_CDECL

/** \brief returns errno
    \returns errno value
*/
YAZ_EXPORT int yaz_errno(void);

/** \brief sets errno to value
    \param v errno value
*/
YAZ_EXPORT void yaz_set_errno(int v);

/** \brief returns system error description string
    \param buf buffer for result
    \param bufsz maximum number of bytes to store
*/
YAZ_EXPORT void yaz_strerror(char *buf, size_t bufsz);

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

