/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file
 * \brief Internal header for yaz-ztest
 */

#include <yaz/proto.h>

Z_GenericRecord *dummy_grs_record(int num, ODR o);
char *dummy_marc_record(int num, ODR odr);
char *dummy_xml_record(int num, ODR odr, const char *esn);
char *dummy_json_record(int num, ODR odr, const char *esn);
Z_OPACRecord *dummy_opac(int num, ODR odr, const char *marc_input);

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

