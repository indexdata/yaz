/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file thread_id.h
 * \brief Header for Mutex functions
 */
#ifndef YAZ_THREAD_ID_H
#define YAZ_THREAD_ID_H

#include <stddef.h>
#include <yaz/yconfig.h>

YAZ_BEGIN_CDECL

/** \brief format current thread as printable C-string
    \param buf buffer for string
    \param buf_max maximum number of bytes (including trailing \\0)
 */

YAZ_EXPORT
void yaz_thread_id_cstr(char *buf, size_t buf_max);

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

