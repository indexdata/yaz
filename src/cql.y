/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/* bison parser for CQL grammar. */
%require "2.4"
%{
/**
 * \file cql.c
 * \brief Implements CQL parser.
 *
 * This is a reentrant Bison parser.
 * The original source file is cql.y.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif
#include <stdio.h>
#include <stdlib.h>
/* avoid that bison stuff defines malloc/free - already in stdlib.h */
#ifdef _MSC_VER
#define _STDLIB_H 1
#endif
#include <string.h>
#include <yaz/yaz-iconv.h>
#include <yaz/xmalloc.h>
#include <yaz/nmem.h>
#include <yaz/cql.h>

    /** Node in the LALR parse tree. */
    typedef struct {
        /** Inhereted attribute: relation */
        struct cql_node *rel;
        /** Synthesized attribute: CQL node */
        struct cql_node *cql;
        /** Synthesized attribute: nesting depth of CQL node */
        int depth;
        /** string buffer with token */
        char *buf;
        /** length of token */
        size_t len;
        /** size of buffer (len <= size) */
        size_t size;
    } token;

    struct cql_parser {
        int (*getbyte)(void *client_data);
        void (*ungetbyte)(int b, void *client_data);
        void *client_data;
        int last_error;
        int last_pos;
        struct cql_node *top;
        NMEM nmem;
        int strict;
        /** relation modifiers copied to search terms in this query */
        int modifiers;
        /** number of prefix assignments in effect at current position */
        int prefixes;
        /** sum of the URI lengths of those prefix assignments */
        size_t uri_bytes;
        /** bytes of shared strings (index, relation, modifiers, URIs)
            added up for every search term of this query */
        size_t shared_bytes;
    };

/** Max number of nested prefix assignments. Each one makes a pass
    over the query it applies to (cql_apply_prefix). */
#define CQL_MAX_PREFIXES 20

#define YYSTYPE token

int yylex(YYSTYPE *lval, void *vp);
int yyerror(void *lval, char *msg);
static struct cql_node *term_node(CQL_parser cp, struct cql_node *rel);

%}


%lex-param {void *parm}
%parse-param {void *parm}
%define api.pure
%initial-action {
    /* Bison 3.8.2 sets this counter without otherwise using it. */
    (void) yynerrs;
}
%token PREFIX_NAME SIMPLE_STRING AND OR NOT PROX GE LE NE EXACT SORTBY

%%

top: {
    $$.rel = cql_node_mk_sc(((CQL_parser) parm)->nmem,
                            "cql.serverChoice", "=", 0);
    ((CQL_parser) parm)->top = 0;
} cqlQuery1 sortby {
    cql_node_destroy($$.rel);
    if ($3.cql)
    {
        $3.cql->u.sort.search = $2.cql;
        ((CQL_parser) parm)->top = $3.cql;
    } else {
        ((CQL_parser) parm)->top = $2.cql;
    }
}
;

sortby: /* empty */
  { $$.cql = 0; }
| SORTBY sortSpec {
    $$.cql = $2.cql;
 };

sortSpec: sortSpec singleSpec {
    $$.cql = $1.cql;
    $$.cql->u.sort.next = $2.cql;
 }
| singleSpec
{
    $$.cql = $1.cql;
};

singleSpec: index modifiers {
    $$.cql = cql_node_mk_sort(((CQL_parser) parm)->nmem, $1.buf, $2.cql);
 }
;

cqlQuery1: cqlQuery
| cqlQuery error {
    cql_node_destroy($1.cql);
    $$.cql = 0;
}
;

cqlQuery:
  scopedClause
 |
  '>' searchTerm '=' searchTerm {
    $$.rel = $0.rel;
    /* the URI is given once, but is copied to (and in XCQL written for)
       each search clause in its scope, so bound its length */
    if (strlen($4.buf) > CQL_MAX_URI_LEN)
        YYABORT;
    if (++((CQL_parser) parm)->prefixes > CQL_MAX_PREFIXES)
        YYABORT;
    ((CQL_parser) parm)->uri_bytes += strlen($4.buf);
  } cqlQuery {
    ((CQL_parser) parm)->prefixes--;
    ((CQL_parser) parm)->uri_bytes -= strlen($4.buf);
    $$.cql = cql_apply_prefix(((CQL_parser) parm)->nmem,
                              $6.cql, $2.buf, $4.buf);
    $$.depth = $6.depth;
  }
| '>' searchTerm {
      $$.rel = $0.rel;
      if (strlen($2.buf) > CQL_MAX_URI_LEN)
          YYABORT;
      if (++((CQL_parser) parm)->prefixes > CQL_MAX_PREFIXES)
          YYABORT;
      ((CQL_parser) parm)->uri_bytes += strlen($2.buf);
  } cqlQuery {
    ((CQL_parser) parm)->prefixes--;
    ((CQL_parser) parm)->uri_bytes -= strlen($2.buf);
    $$.cql = cql_apply_prefix(((CQL_parser) parm)->nmem,
                              $4.cql, 0, $2.buf);
    $$.depth = $4.depth;
   }
;

scopedClause:
  searchClause
|
  scopedClause boolean modifiers {
      $$.rel = $0.rel;
  } searchClause {
      struct cql_node *cn = cql_node_mk_boolean(((CQL_parser) parm)->nmem,
                                                $2.buf);

      /* the tree is walked recursively, so bound its depth */
      $$.depth = 1 + ($1.depth > $5.depth ? $1.depth : $5.depth);
      if ($$.depth > CQL_MAX_DEPTH)
          YYABORT;
      cn->u.boolean.modifiers = $3.cql;
      cn->u.boolean.left = $1.cql;
      cn->u.boolean.right = $5.cql;

      $$.cql = cn;
  }
;

searchClause:
  '(' {
      $$.rel = $0.rel;

  } cqlQuery ')' {
      $$.cql = $3.cql;
      $$.depth = $3.depth;
  }
|
searchTerm extraTerms {
      struct cql_node *st = term_node((CQL_parser) parm, $0.rel);
      if (!st)
          YYABORT;
      st->u.st.extra_terms = $2.cql;
      st->u.st.term = nmem_strdup(((CQL_parser)parm)->nmem, $1.buf);
      $$.cql = st;
      $$.depth = 0;
  }
|
  index relation modifiers {
      $$.rel = cql_node_mk_sc(((CQL_parser) parm)->nmem, $1.buf, $2.buf, 0);
      $$.rel->u.st.modifiers = $3.cql;
  } searchClause {
      $$.cql = $5.cql;
      $$.depth = $5.depth;
      cql_node_destroy($4.rel);
  }
;

extraTerms:
SIMPLE_STRING extraTerms {
    struct cql_node *st = cql_node_mk_sc(((CQL_parser) parm)->nmem,
                                         /* index */ 0, /* rel */ 0, $1.buf);
    st->u.st.extra_terms = $2.cql;
    $$.cql = st;
}
|
{ $$.cql = 0; }
;


/* unary NOT search SIMPLE_STRING here .. */

boolean:
  AND | OR | NOT | PROX ;

modifiers: modifiers '/' searchTerm
{
    struct cql_node *mod = cql_node_mk_sc(((CQL_parser)parm)->nmem,
                                          $3.buf, 0, 0);

    /* the modifier list is walked recursively, too */
    $$.depth = $1.depth + 1;
    if ($$.depth > CQL_MAX_DEPTH)
        YYABORT;
    mod->u.st.modifiers = $1.cql;
    $$.cql = mod;
}
|
modifiers '/' searchTerm relation_symbol searchTerm
{
    struct cql_node *mod = cql_node_mk_sc(((CQL_parser)parm)->nmem,
                                          $3.buf, $4.buf, $5.buf);

    $$.depth = $1.depth + 1;
    if ($$.depth > CQL_MAX_DEPTH)
        YYABORT;
    mod->u.st.modifiers = $1.cql;
    $$.cql = mod;
}
|
{
    $$.cql = 0;
    $$.depth = 0;
}
;

relation: PREFIX_NAME | relation_symbol;

relation_symbol:
  '='
| '>'
| '<'
| GE
| LE
| NE
| EXACT
;

index:
  searchTerm;

searchTerm:
  SIMPLE_STRING
| PREFIX_NAME
| AND
| OR
| NOT
| PROX
| SORTBY
;

%%

int yyerror(void *locp, char *s)
{
    return 0;
}

/**
 * term_node makes the node for a search term that is in the scope of
 * relation rel. Each term gets its own modifier nodes, because
 * cql_apply_prefix resolves them per term. The strings are not modified
 * in place and are shared with rel rather than copied for every term.
 * Whoever walks the tree (cql_to_xml, ..) still handles them once per term.
 * Returns 0 if the query exceeds CQL_MAX_MODIFIERS or CQL_MAX_SHARED_BYTES.
 */
static struct cql_node *term_node(CQL_parser cp, struct cql_node *rel)
{
    struct cql_node *st = cql_node_mk_sc(cp->nmem, 0, 0, 0);
    struct cql_node **mp = &st->u.st.modifiers;
    struct cql_node *mod;

    st->u.st.index = rel->u.st.index;
    st->u.st.relation = rel->u.st.relation;
    cp->shared_bytes += strlen(st->u.st.index) + strlen(st->u.st.relation)
        + cp->uri_bytes;
    for (mod = rel->u.st.modifiers; mod; mod = mod->u.st.modifiers)
    {
        if (cp->modifiers >= CQL_MAX_MODIFIERS)
            return 0;
        cp->modifiers++;
        cp->shared_bytes += strlen(mod->u.st.index);
        if (mod->u.st.term)
            cp->shared_bytes += strlen(mod->u.st.term);
        *mp = (struct cql_node *) nmem_malloc(cp->nmem, sizeof(**mp));
        **mp = *mod;
        mp = &(*mp)->u.st.modifiers;
    }
    *mp = 0;
    if (cp->shared_bytes > CQL_MAX_SHARED_BYTES)
        return 0;
    return st;
}

/**
 * putb is a utility that puts one character to the string
 * in current lexical token. This routine deallocates as
 * necessary using NMEM.
 */

static void putb(YYSTYPE *lval, CQL_parser cp, int c)
{
    if (lval->len+1 >= lval->size)
    {
        char *nb = (char *)
            nmem_malloc(cp->nmem, (lval->size = lval->len * 2 + 20));
        memcpy(nb, lval->buf, lval->len);
        lval->buf = nb;
    }
    if (c)
        lval->buf[lval->len++] = c;
    lval->buf[lval->len] = '\0';
}


/**
 * yylex returns next token for Bison to be read. In this
 * case one of the CQL terminals are returned.
 */
int yylex(YYSTYPE *lval, void *vp)
{
    CQL_parser cp = (CQL_parser) vp;
    int c;
    lval->cql = 0;
    lval->rel = 0;
    lval->depth = 0;
    lval->len = 0;
    lval->size = 10;
    lval->buf = (char *) nmem_malloc(cp->nmem, lval->size);
    lval->buf[0] = '\0';
    do
    {
        c = cp->getbyte(cp->client_data);
        if (c == 0)
            return 0;
    } while (yaz_isspace(c));
    if (strchr("()=></", c))
    {
        int c1;
        putb(lval, cp, c);
        if (c == '=')
        {
            c1 = cp->getbyte(cp->client_data);
            if (c1 == '=')
            {
                putb(lval, cp, c1);
                return EXACT;
            }
            else
                cp->ungetbyte(c1, cp->client_data);
        }
        else if (c == '>')
        {
            c1 = cp->getbyte(cp->client_data);
            if (c1 == '=')
            {
                putb(lval, cp, c1);
                return GE;
            }
            else
                cp->ungetbyte(c1, cp->client_data);
        }
        else if (c == '<')
        {
            c1 = cp->getbyte(cp->client_data);
            if (c1 == '=')
            {
                putb(lval, cp, c1);
                return LE;
            }
            else if (c1 == '>')
            {
                putb(lval, cp, c1);
                return NE;
            }
            else
                cp->ungetbyte(c1, cp->client_data);
        }
        return c;
    }
    if (c == '"')
    {
        while ((c = cp->getbyte(cp->client_data)) != 0 && c != '"')
        {
            if (c == '\\')
            {
                putb(lval, cp, c);
                c = cp->getbyte(cp->client_data);
                if (!c)
                    break;
            }
            putb(lval, cp, c);
        }
        putb(lval, cp, 0);
        return SIMPLE_STRING;
    }
    else
    {
        int relation_like = 0;
        while (c != 0 && !yaz_isspace(c) && !strchr("()=<>/", c))
        {
            if (c == '.')
                relation_like = 1;
            if (c == '\\')
            {
                putb(lval, cp, c);
                c = cp->getbyte(cp->client_data);
                if (!c)
                    break;
            }
            putb(lval, cp, c);
            c = cp->getbyte(cp->client_data);
        }
        putb(lval, cp, 0);
#if YYDEBUG
        printf ("got %s\n", lval->buf);
#endif
        if (c != 0)
            cp->ungetbyte(c, cp->client_data);
        if (!cql_strcmp(lval->buf, "and"))
        {
            lval->buf = "and";
            return AND;
        }
        if (!cql_strcmp(lval->buf, "or"))
        {
            lval->buf = "or";
            return OR;
        }
        if (!cql_strcmp(lval->buf, "not"))
        {
            lval->buf = "not";
            return NOT;
        }
        if (!cql_strcmp(lval->buf, "prox"))
        {
            lval->buf = "prox";
            return PROX;
        }
        if (!cql_strcmp(lval->buf, "sortby"))
        {
            lval->buf = "sortby";
            return SORTBY;
        }
        if (cp->strict)
            return PREFIX_NAME;
        if (!cql_strcmp(lval->buf, "all"))
            relation_like = 1;
        if (!cql_strcmp(lval->buf, "any"))
            relation_like = 1;
        if (!cql_strcmp(lval->buf, "adj"))
            relation_like = 1;
        if (relation_like)
            return PREFIX_NAME;
    }
    return SIMPLE_STRING;
}


int cql_parser_stream(CQL_parser cp,
                      int (*getbyte)(void *client_data),
                      void (*ungetbyte)(int b, void *client_data),
                      void *client_data)
{
    /* tree of previous query is in cp->nmem; drop it before the reset */
    cql_node_destroy(cp->top);
    cp->top = 0;
    nmem_reset(cp->nmem);
    cp->getbyte = getbyte;
    cp->ungetbyte = ungetbyte;
    cp->client_data = client_data;
    cp->modifiers = 0;
    cp->prefixes = 0;
    cp->uri_bytes = 0;
    cp->shared_bytes = 0;
    cql_parse(cp);
    if (cp->top)
        return 0;
    return -1;
}

CQL_parser cql_parser_create(void)
{
    CQL_parser cp = (CQL_parser) xmalloc(sizeof(*cp));

    cp->top = 0;
    cp->getbyte = 0;
    cp->ungetbyte = 0;
    cp->client_data = 0;
    cp->last_error = 0;
    cp->last_pos = 0;
    cp->nmem = nmem_create();
    cp->strict = 0;
    cp->modifiers = 0;
    cp->prefixes = 0;
    cp->uri_bytes = 0;
    cp->shared_bytes = 0;
    return cp;
}

void cql_parser_destroy(CQL_parser cp)
{
    cql_node_destroy(cp->top);
    nmem_destroy(cp->nmem);
    xfree (cp);
}

struct cql_node *cql_parser_result(CQL_parser cp)
{
    return cp->top;
}

void cql_parser_strict(CQL_parser cp, int mode)
{
    cp->strict = mode;
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
