/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file atoi.h
 * \brief ASCII to integer conversion
 */

#ifndef YAZ_ATOI_H
#define YAZ_ATOI_H

#include <yaz/yconfig.h>

YAZ_BEGIN_CDECL

/** \brief like atoi(3) except that it reads exactly len characters
    \param buf buffer to read
    \param len number of bytes to consider (being digits)
    \returns value
 */
YAZ_EXPORT int atoi_n(const char *buf, int len);

/** \brief like atoi_n but checks for proper formatting
    \param buf buffer to read values from
    \param size size of buffer
    \param val value of decimal number (if successful)
    \retval 0 no value found (non-digits found)
    \retval 1 value found and *val holds value
*/
YAZ_EXPORT
int atoi_n_check(const char *buf, int size, int *val);

/** \brief string to int conversion, with base
    \param base numerical base (2-36)
    \param ptr buffer to read
    \param len number of bytes to consider (being digits)
    \param val value of decimal number (if successful)
    \returns number of bytes read if successful, or -1 on error (overflow or invalid base)
    The function stops at first digit not valid for base.
    In particular, if no digits are found, 0 is returned and *val is set to 0.
 */
YAZ_EXPORT
int yaz_atoi(int base, const char *ptr, int len, int *val);

/** \brief string to unsigned long conversion, with base
    \param base numerical base (2-36)
    \param ptr buffer to read
    \param len maximum number of bytes to read
    \param val value of number (if successful)
    \returns number of bytes read if successful, or -1 on error (overflow or invalid base)
    The function stops at first digit not valid for base.
    In particular, if no digits are found, 0 is returned and *val is set to 0.
 */
YAZ_EXPORT
int yaz_atoul(int base, const char *ptr, int len, unsigned long *val);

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

