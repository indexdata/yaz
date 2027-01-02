/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file thread_create.c
 * \brief Implements thread creation wrappers
 *
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stddef.h>
#include <yaz/xmalloc.h>
#include <yaz/log.h>
#include <yaz/thread_create.h>

#if YAZ_POSIX_THREADS
#include <pthread.h>
/* Nested BER and queries within our limits (ODR_MAX_STACK etc.) need about
   550 KB of stack. The default is less for some C libraries, as musl */
#define YAZ_THREAD_MIN_STACK (2 * 1024 * 1024)
#endif
#ifdef _WIN32
#include <windows.h>
#include <process.h>
#endif

struct yaz_thread {
#if YAZ_POSIX_THREADS
    pthread_t id;
#else
#ifdef _WIN32
    HANDLE handle;
    void *(*routine)(void *p);
#endif
    void *data;
#endif
};

#if defined(_WIN32) && !YAZ_POSIX_THREADS
unsigned int __stdcall win32_routine(void *p)
{
    yaz_thread_t t = (yaz_thread_t) p;
    void *userdata = t->data;
    t->data = t->routine(userdata);
    _endthreadex(0);
    return 0;
}
#endif

yaz_thread_t yaz_thread_create(void *(*start_routine)(void *p), void *arg)
{
    yaz_thread_t t = xmalloc(sizeof(*t));
#if YAZ_POSIX_THREADS
    pthread_attr_t attr;
    int r = pthread_attr_init(&attr);

    if (!r)
    {
        size_t stack_size;

        r = pthread_attr_getstacksize(&attr, &stack_size);
        if (!r && stack_size < YAZ_THREAD_MIN_STACK)
            r = pthread_attr_setstacksize(&attr, YAZ_THREAD_MIN_STACK);
        if (!r)
            r = pthread_create(&t->id, &attr, start_routine, arg);
        pthread_attr_destroy(&attr);
    }
    if (r)
    {
        xfree(t);
        t = 0;
        errno = r;
    }
#else
#ifdef _WIN32
    /* we create a wrapper on windows and pass yaz_thread struct to that */
    unsigned threadID;
    uintptr_t ex_ret;
    t->data = arg; /* use data for both input and output */
    t->routine = start_routine;
    ex_ret = _beginthreadex(NULL, 0, win32_routine, t, 0, &threadID);
    if (ex_ret == -1L)
    {
        xfree(t);
        t = 0;
    }
    t->handle = (HANDLE) ex_ret;
#else
    t->data = start_routine(arg);
#endif
#endif
    return t;
}

void yaz_thread_join(yaz_thread_t *tp, void **value_ptr)
{
    if (*tp)
    {
#ifdef YAZ_POSIX_THREADS
        pthread_join((*tp)->id, value_ptr);
#else
#ifdef _WIN32
        WaitForSingleObject((*tp)->handle, INFINITE);
        CloseHandle((*tp)->handle);
#endif
        if (value_ptr)
            *value_ptr = (*tp)->data;
#endif
        xfree(*tp);
        *tp = 0;
    }
}

void yaz_thread_detach(yaz_thread_t *tp)
{
    if (*tp)
    {
#ifdef YAZ_POSIX_THREADS
        pthread_detach((*tp)->id);
#else
#ifdef _WIN32
        CloseHandle((*tp)->handle);
#endif
#endif
        xfree(*tp);
        *tp = 0;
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

