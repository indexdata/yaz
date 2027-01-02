/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file thread_create.h
 * \brief Implements thread creation wrappers
 */
#ifndef YAZ_THREAD_CREATE_H
#define YAZ_THREAD_CREATE_H

#include <stddef.h>
#include <time.h>
#include <yaz/yconfig.h>

YAZ_BEGIN_CDECL

/** \brief Thread Identifier opaque pointer */
typedef struct yaz_thread *yaz_thread_t;

/** \brief create thread
    \param start_routine thread handler
    \param arg user data to be passed to handler
    \returns thread_id identifier if successful; NULL on failure

    With POSIX threads the thread runs on a stack of the system's default
    size, or of 2 MB where that default is smaller, which is enough for the
    deepest nesting the YAZ decoders and query parsers accept.
 */
YAZ_EXPORT yaz_thread_t yaz_thread_create(void *(*start_routine)(void *p), void *arg);

/** \brief join thread
    \param tp thread_id reference .. Will be 0 upon completion
    \param value_ptr ref pointer to routine result (0 if not needed)
*/
YAZ_EXPORT void yaz_thread_join(yaz_thread_t *tp, void **value_ptr);

/** \brief detach thread
    \param tp thread_id reference .. Will be 0 upon completion
*/
YAZ_EXPORT void yaz_thread_detach(yaz_thread_t *tp);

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

