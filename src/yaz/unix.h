/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file unix.h
 * \brief Header for UNIX domain socket COMSTACK
 */

#ifndef UNIX_H
#define UNIX_H

#ifndef _WIN32

#include <yaz/comstack.h>

YAZ_BEGIN_CDECL

YAZ_EXPORT struct sockaddr_un *unix_strtoaddr(const char *str);
YAZ_EXPORT COMSTACK unix_type(int s, int flags, int protocol, void *vp);

YAZ_END_CDECL

#endif

#endif
/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

