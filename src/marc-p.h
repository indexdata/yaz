/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file marc-p.h
 * \brief MARC private header
 */

/* Most bytes to inspect for one character. MARC-8 may have an escape sequence
   before it, and danMARC has @hhhh for it and for each combining character */
#define YAZ_MARC_CHAR_MAX 16

/** \brief returns size in bytes of first character before conversion
    \param mt handle
    \param buf text
    \param len length of buf; at least 1
    \returns size between 1 and len; 1 if buf does not start with a character
*/
size_t yaz_marc_sizeof_char_n(yaz_marc_t mt, const char *buf, size_t len);

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
