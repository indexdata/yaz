/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/** \file querytowrbuf.c
    \brief Convert Z39.50 Z_Query to PQF (as WRBUF string)
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdio.h>
#include <assert.h>

#include <yaz/logrpn.h>
#include <yaz/querytowrbuf.h>
#include <yaz/oid_db.h>

/* The result is used as a C string, so a NUL would end it */
static void write_escape_nul(WRBUF b, const char *buf, size_t len)
{
    const char *cp;

    while (len > 0 && (cp = (const char *) memchr(buf, '\0', len)))
    {
        wrbuf_write(b, buf, cp - buf);
        wrbuf_puts(b, "\\x00");
        len -= cp + 1 - buf;
        buf = cp + 1;
    }
    wrbuf_write(b, buf, len);
}

void yaz_encode_pqf_term(WRBUF b, const char *term, int len)
{
    yaz_encode_pqf_term2(b, term, len < 0 ? 0 : len);
}

void yaz_encode_pqf_term2(WRBUF b, const char *term, size_t len)
{
    size_t i;
    for (i = 0; i < len; i++)
        if (strchr(" \"{", term[i])) /* true for NUL as well */
            break;
    if (len > 0 && i == len)
    {
        if (term[0] == '@')
            wrbuf_putc(b, '\\');
        for (i = 0; i < len; i++)
        {
            if (term[i] == '\\')
                wrbuf_putc(b, '\\');
            wrbuf_putc(b, term[i]);
        }
    }
    else
    {
        size_t start = 0;

        wrbuf_putc(b, '"');
        for (i = 0; i < len; i++)
            if (term[i] == '"' || term[i] == '\\')
            {
                write_escape_nul(b, term + start, i - start);
                wrbuf_putc(b, '\\');
                start = i;
            }
        write_escape_nul(b, term + start, len - start);
        wrbuf_putc(b, '"');
    }
    wrbuf_putc(b, ' ');
}

static void yaz_attribute_element_to_wrbuf(WRBUF b,
                                           const Z_AttributeElement *element)
{
    int i;
    WRBUF w = wrbuf_alloc();

    wrbuf_puts(b, "@attr ");
    if (element->attributeSet)
    {
        char oid_name_str[OID_STR_MAX];
        const char *setname = yaz_oid_to_string_buf(element->attributeSet,
                                                    0, oid_name_str);
        if (setname)
        {
            wrbuf_puts(b, setname);
            wrbuf_puts(b, " ");
        }
    }
    wrbuf_printf(w, ODR_INT_PRINTF "=", *element->attributeType);
    switch (element->which)
    {
    case Z_AttributeValue_numeric:
        wrbuf_printf(w, ODR_INT_PRINTF, *element->value.numeric);
        break;
    case Z_AttributeValue_complex:
        for (i = 0; i < element->value.complex->num_list; i++)
        {
            if (i)
                wrbuf_puts(w, ",");
            if (element->value.complex->list[i]->which ==
                Z_StringOrNumeric_string)
                wrbuf_puts(w, element->value.complex->list[i]->u.string);
            else if (element->value.complex->list[i]->which ==
                     Z_StringOrNumeric_numeric)
                wrbuf_printf(w, ODR_INT_PRINTF,
                             *element->value.complex->list[i]->u.numeric);
        }
        break;
    default:
        wrbuf_puts(w, "@attr 1=unknown");
    }
    /* type=value is one PQF token, whatever a string value holds */
    yaz_encode_pqf_term2(b, wrbuf_buf(w), wrbuf_len(w));
    wrbuf_destroy(w);
}

static const char *complex_op_name(const Z_Operator *op)
{
    switch (op->which)
    {
    case Z_Operator_and:
        return "and";
    case Z_Operator_or:
        return "or";
    case Z_Operator_and_not:
        return "not";
    case Z_Operator_prox:
        return "prox";
    default:
        return "unknown complex operator";
    }
}

static void yaz_attributes_to_wrbuf(WRBUF w, const Z_AttributeList *al)
{
    for (int i = 0; i < al->num_attributes; i++)
        yaz_attribute_element_to_wrbuf(w, al->attributes[i]);
}

static void yaz_apt_to_wrbuf(WRBUF b, const Z_AttributesPlusTerm *zapt)
{
    yaz_attributes_to_wrbuf(b, zapt->attributes);
    switch (zapt->term->which)
    {
    case Z_Term_general:
        yaz_encode_pqf_term(b, (const char *)zapt->term->u.general->buf,
                            zapt->term->u.general->len);
        break;
    case Z_Term_characterString:
        wrbuf_puts(b, "@term string ");
        yaz_encode_pqf_term2(b, zapt->term->u.characterString,
                            strlen(zapt->term->u.characterString));
        break;
    case Z_Term_numeric:
        wrbuf_printf(b, "@term numeric " ODR_INT_PRINTF " ",
                     *zapt->term->u.numeric);
        break;
    case Z_Term_null:
        wrbuf_puts(b, "@term null x ");
        break;
    default:
        wrbuf_printf(b, "@term null unknown%d ", zapt->term->which);
    }
}

static void yaz_rpnstructure_to_wrbuf(WRBUF b, const Z_RPNStructure *zs)
{
    if (zs->which == Z_RPNStructure_complex)
    {
        Z_Operator *op = zs->u.complex->roperator;
        wrbuf_printf(b, "@%s ", complex_op_name(op) );
        if (op->which== Z_Operator_prox)
        {
            if (!op->u.prox->exclusion)
                wrbuf_putc(b, 'n');
            else if (*op->u.prox->exclusion)
                wrbuf_putc(b, '1');
            else
                wrbuf_putc(b, '0');

            wrbuf_printf(b, " " ODR_INT_PRINTF " %d "
                         ODR_INT_PRINTF " ", *op->u.prox->distance,
                         *op->u.prox->ordered,
                         *op->u.prox->relationType);

            switch(op->u.prox->which)
            {
            case Z_ProximityOperator_known:
                wrbuf_putc(b, 'k');
                break;
            case Z_ProximityOperator_private:
                wrbuf_putc(b, 'p');
                break;
            default:
                wrbuf_printf(b, "%d", op->u.prox->which);
            }
            if (op->u.prox->u.known)
                wrbuf_printf(b, " " ODR_INT_PRINTF " ", *op->u.prox->u.known);
            else
                wrbuf_printf(b, " 0 ");
        }
        yaz_rpnstructure_to_wrbuf(b,zs->u.complex->s1);
        yaz_rpnstructure_to_wrbuf(b,zs->u.complex->s2);
    }
    else if (zs->which == Z_RPNStructure_simple)
    {
        if (zs->u.simple->which == Z_Operand_APT)
            yaz_apt_to_wrbuf(b, zs->u.simple->u.attributesPlusTerm);
        else if (zs->u.simple->which == Z_Operand_resultSetId)
        {
            wrbuf_printf(b, "@set ");
            yaz_encode_pqf_term2(b, zs->u.simple->u.resultSetId,
                                 strlen(zs->u.simple->u.resultSetId));
        }
        else
            wrbuf_puts(b, "\"(unknown simple structure)\" ");
    }
    else
        wrbuf_puts(b, "\"(unknown structure)\" ");
}

void yaz_rpnquery_to_wrbuf(WRBUF b, const Z_RPNQuery *rpn)
{
    if (rpn->attributeSetId)
    {
        char oid_name_str[OID_STR_MAX];
        const char *oid_name = yaz_oid_to_string_buf(rpn->attributeSetId,
                                                     0, oid_name_str);
        if (oid_name)
            wrbuf_printf(b, "@attrset %s ", oid_name);
    }
    yaz_rpnstructure_to_wrbuf(b, rpn->RPNStructure);
    wrbuf_chop_right(b);
}

void yaz_query_to_wrbuf(WRBUF b, const Z_Query *q)
{
    assert(q);
    assert(b);
    switch (q->which)
    {
    case Z_Query_type_1:
    case Z_Query_type_101:
        wrbuf_puts(b,"RPN ");
        yaz_rpnquery_to_wrbuf(b, q->u.type_1);
        break;
    case Z_Query_type_2:
        wrbuf_puts(b, "CCL ");
        write_escape_nul(b, q->u.type_2->buf, q->u.type_2->len);
        break;
    case Z_Query_type_100:
        wrbuf_puts(b, "Z39.58 ");
        write_escape_nul(b, q->u.type_100->buf, q->u.type_100->len);
        break;
    case Z_Query_type_104:
        if (q->u.type_104->which == Z_External_CQL)
        {
            wrbuf_puts(b, "CQL ");
            wrbuf_puts(b, q->u.type_104->u.cql);
        }
        else
            wrbuf_printf(b,"UNKNOWN type 104 query %d", q->u.type_104->which);
    }
}

void yaz_scan_to_wrbuf(WRBUF b, const Z_AttributesPlusTerm *zapt,
                       const Odr_oid *attrbute_set)
{
    /* should print attr set here */
    wrbuf_puts(b, "RPN ");
    yaz_apt_to_wrbuf(b, zapt);
}

void wrbuf_diags(WRBUF b, int num_diagnostics, Z_DiagRec **diags)
{
    /* we only dump the first diag - that keeps the log cleaner. */
    wrbuf_puts(b," ERROR ");
    if (diags[0]->which != Z_DiagRec_defaultFormat)
        wrbuf_puts(b,"(diag not in default format?)");
    else
    {
        Z_DefaultDiagFormat *e = diags[0]->u.defaultFormat;
        if (e->condition)
            wrbuf_printf(b, ODR_INT_PRINTF " ",*e->condition);
        else
            wrbuf_puts(b, "?? ");
        if ((e->which==Z_DefaultDiagFormat_v2Addinfo) && (e->u.v2Addinfo))
            wrbuf_puts(b, e->u.v2Addinfo);
        else if ((e->which==Z_DefaultDiagFormat_v3Addinfo) && (e->u.v3Addinfo))
            wrbuf_puts(b, e->u.v3Addinfo);
        wrbuf_puts(b, " ");
    }
}

static void yaz_facet_attribute_to_wrbuf(WRBUF w,
                                         const Z_AttributeElement *element)
{
    WRBUF attr = wrbuf_alloc();
    const char *prefix = 0;

    /* the reader takes a value of digits only, or an empty one, for an
       integer: a string like that needs an escape to stay a string */
    if (element->which == Z_AttributeValue_complex &&
        element->value.complex->num_list == 1 &&
        element->value.complex->list[0]->which == Z_StringOrNumeric_string)
    {
        const char *s = element->value.complex->list[0]->u.string;

        if (!s[strspn(s, "0123456789")])
            prefix = *s ? "\\x3" : "\\x00";
    }
    yaz_attribute_element_to_wrbuf(attr, element);
    for (const char *cp = wrbuf_cstr(attr); *cp; cp++)
    {
        /* the reader splits at every comma, also a quoted one */
        if (*cp == ',')
            wrbuf_puts(w, "\\x2c");
        else
            wrbuf_putc(w, *cp);
        if (*cp == '=' && prefix)
            wrbuf_puts(w, prefix);
    }
    wrbuf_destroy(attr);
}

void yaz_facet_list_to_wrbuf(WRBUF w, const Z_FacetList *fl)
{
    for (int i = 0; i < fl->num; i++)
    {
        Z_AttributeList *al = fl->elements[i]->attributes;

        if (i)
            wrbuf_puts(w, ", ");
        for (int j = 0; j < al->num_attributes; j++)
            yaz_facet_attribute_to_wrbuf(w, al->attributes[j]);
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

