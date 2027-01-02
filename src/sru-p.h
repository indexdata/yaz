/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file sru-p.h
 * \brief SRU private header
 */

void yaz_add_name_value_str(ODR o, char **name, char **value,  int *i,
                            char *a_name, char *val);

void yaz_add_name_value_int(ODR o, char **name, char **value, int *i,
                            char *a_name, Odr_int *val);

char *yaz_negotiate_sru_version(char *input_ver);

void yaz_sru_facet_request(ODR, Z_FacetList **facetList,
                           const char **limit, const char **start,
                           const char **sort);

#if YAZ_HAVE_XML2
#include <yaz/wrbuf.h>
#include <libxml/parser.h>
#include <libxml/tree.h>

int yaz_match_xsd_string(xmlNodePtr ptr, const char *elem, ODR o,
                         char **val);
int yaz_match_xsd_integer(xmlNodePtr ptr, const char *elem, ODR o,
                          Odr_int **val);
int yaz_match_xsd_string_n(xmlNodePtr ptr, const char *elem, ODR o,
                       char **val, int *len);
int yaz_match_xsd_string_n_nmem(xmlNodePtr ptr, const char *elem, NMEM nmem,
                                char **val, int *len);
int yaz_match_xsd_element(xmlNodePtr ptr, const char *elem);

/** \brief appends element as XML that declares the namespaces it inherits
    \param buf buffer that holds elements appended by this function only
    \param ptr element
    \param own size of the elements in buf without inherited declarations;
    to be 0 before the first element
    \retval 0 OK
    \retval -1 failure, such as declarations out of proportion to elements
*/
int yaz_xml_dump_element(xmlBufferPtr buf, xmlNodePtr ptr, size_t *own);

/** \brief returns 0 if ptr is not elem, 1 if content is in val, -1 on error */
int yaz_match_xsd_XML_n2(xmlNodePtr ptr, const char *elem, ODR o,
                         char **val, int *len, int fixup_root);

int yaz_match_xsd_XML_n(xmlNodePtr ptr, const char *elem, ODR o,
                        char **val, int *len);

xmlNodePtr add_xsd_string(xmlNodePtr ptr, const char *elem, const char *val);

void add_xsd_integer(xmlNodePtr ptr, const char *elem, const Odr_int *val);

xmlNodePtr add_xsd_string_n(xmlNodePtr ptr, const char *elem, const char *val,
                            int len);

/** \brief whether an element can be embedded in another document
    \param root root of a document from yaz_xml_parse_memory
    \retval 1 it serializes as well-formed, namespace-well-formed XML
    \retval 0 it does not
*/
int yaz_xml_is_standalone(xmlNodePtr root);

/** \brief moves root element to another document
    \param doc document from yaz_xml_parse_memory. Its root must have passed
    yaz_xml_is_standalone. Can only be freed afterwards
    \param dest the other document
    \returns root, which the caller must link into dest

    xmlDocCopyNode is slow if there are many attributes with a long namespace
*/
xmlNodePtr yaz_xml_move_root(xmlDocPtr doc, xmlDocPtr dest);

/** \brief returns length of the part of text that is XML characters in UTF-8
    \param buf text. Ends at len or at NUL
    \param len length of buf

    Libxml2 does not check text that is put into a tree. It escapes markup
    first and converts to the encoding of the output afterwards, so that
    overlong UTF-8 may end up as markup.
*/
size_t yaz_xml_text_len(const char *buf, size_t len);

/** \brief makes text in w valid for a Libxml2 tree
    \param w text. Each bad byte or character is replaced by U+FFFD
*/
void yaz_xml_fix_text(WRBUF w);

/** \brief creates text node. Bad content is replaced by U+FFFD */
xmlNodePtr yaz_xml_new_text(const char *val, int len);

void add_XML_n(xmlNodePtr ptr, const char *elem, char *val, int len,
               xmlNsPtr ns_ptr);

xmlNodePtr add_xsd_string_ns(xmlNodePtr ptr, const char *elem, const char *val,
                             xmlNsPtr ns_ptr);

void yaz_sru_facet_response(ODR o, Z_FacetList **facetList, xmlNodePtr n);

const char *yaz_element_attribute_value_get(xmlNodePtr ptr,
                                            const char *node_name, const char *attribute_name);
#endif

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

