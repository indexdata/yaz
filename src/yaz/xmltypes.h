/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file xmltypes.h
 * \brief Define xmlNode and xmlDocPtr if Libxml2 is present
 */
#ifndef YAZ_XMLTYPES_H
#define YAZ_XMLTYPES_H

#if YAZ_HAVE_XML2
#include <libxml/tree.h>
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

