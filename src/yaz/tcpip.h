/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file tcpip.h
 * \brief Header for TCP/IP + SSL COMSTACK.
 */

#ifndef TCPIP_H
#define TCPIP_H

#include <yaz/comstack.h>

YAZ_BEGIN_CDECL

YAZ_EXPORT COMSTACK tcpip_type(int s, int flags, int protocol, void *vp);
YAZ_EXPORT COMSTACK ssl_type(int s, int flags, int protocol, void *vp);
YAZ_EXPORT COMSTACK yaz_tcpip_create(int s, int flags, int protocol,
                                     const char *connect_host);
YAZ_EXPORT COMSTACK yaz_tcpip_create2(int s, int flags, int protocol,
                                      const char *connect_host,
                                      const char *bind_host);
YAZ_EXPORT COMSTACK yaz_tcpip_create3(int s, int flags, int protocol,
                                      const char *connect_host,
                                      const char *connect_auth,
                                      const char *bind_host);
YAZ_EXPORT COMSTACK yaz_ssl_create(int s, int flags, int protocol,
                                   const char *connect_host,
                                   const char *connect_auth,
                                   const char *bind_host);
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

