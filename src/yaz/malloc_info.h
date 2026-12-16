/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file malloc_info.h
 * \brief Malloc info reporting via WRBUF
 */

#ifndef YAZ_MALLOC_INFO_H
#define YAZ_MALLOC_INFO_H

#include <yaz/wrbuf.h>

YAZ_BEGIN_CDECL

/** \brief malloc_info to WRBUF
    \param b buffer
    \returns 0 if successful
    \returns -1 on error
    \returns -2 if not supported
*/
YAZ_EXPORT int wrbuf_malloc_info(WRBUF b);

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

