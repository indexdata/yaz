/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file comstack-p.h
 * \brief Private Header for COMSTACK
 */

#ifndef COMSTACK_P_H
#define COMSTACK_P_H

#include <yaz/comstack.h>

/* Host/port parsing buffer size, including the terminating NUL. */
#define YAZ_TCPIP_HOST_PORT_BUFSIZE 512

YAZ_BEGIN_CDECL

const char *yaz_tcpip_get_error_details(COMSTACK cs);
int yaz_tcpip_set_head_only(COMSTACK cs, int head_only);
#ifndef _WIN32
int yaz_unix_set_head_only(COMSTACK cs, int head_only);
#endif

/* check_ip_tcpd with the local address too, so that rules may name the server's
   address, host name or port. local may be NULL */
int yaz_check_ip_tcpd(const char *daemon_name,
                      const char *addr, int len, int type,
                      const char *local, int local_len);

/* How far yaz_cs_complete got with a message that is being received. */
struct yaz_cs_complete_state {
    int off;   /* BER: end of the last complete element
                  HTTP: start, within a chunked body, of the first
                  incomplete chunk */
    int level; /* BER: number of open indefinite-length elements */
};

/* Prepares st for a new message. */
void yaz_cs_complete_reset(struct yaz_cs_complete_state *st);

/*
 * As cs_complete_auto, or cs_complete_auto_head if head_only is non-zero,
 * but resumes where the previous call stopped rather than examine all of
 * buf again.  buf must start with the bytes that were given in that call.
 * Resets st when the result is non-zero.
 */
int yaz_cs_complete(const char *buf, int len, int head_only,
                    struct yaz_cs_complete_state *st);

/*
 * Parses an HTTP chunked body.
 *
 * Returns the number of bytes consumed, 0 if the body is incomplete, or -1
 * if it is malformed.  If content_buf is non-NULL, it must have room for len
 * bytes and the chunk payload is copied to it.  content_len, when non-NULL,
 * receives the payload length on success.  resume, when non-NULL, holds the
 * offset of the chunk to start with and receives the offset of the first
 * chunk that is incomplete; it can not be combined with content_buf.
 */
int yaz_http_parse_chunks(const char *buf, int len, char *content_buf,
                          int *content_len, int *resume);

/* Return the body offset, 0 for incomplete headers, or -1 for malformed
 * headers. content_len retains its caller-supplied default if absent. */
int yaz_http_parse_headers(const char *buf, int len, int off,
                           int *content_len, int *chunked);

/* Returns 1 if other is uri with HTTPS instead of HTTP: same host, and the
 * same port or 443 instead of 80. Otherwise 0. */
int yaz_http_tls_upgrade(const char *uri, const char *other);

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
