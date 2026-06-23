%{
/*
 * lexer.l — Flex lexical analyser for Mini-Pascal
 * Author: Igor Simões
 *
 * Compiled as C++ (output renamed to lex.yy.cpp in Makefile).
 * %option caseless makes all keyword patterns case-insensitive while
 * preserving the original case in yytext (identifiers are lowercased
 * explicitly in their action).
 */
#include <cstring>
#include <cstdlib>
#include <cctype>
#include "ast.hpp"
#include "parser.tab.hpp"

/* Lowercase a copy of s and return it (caller must free). */
static char* lowercase_dup(const char* s) {
    char* r = strdup(s);
    for (char* p = r; *p; ++p) *p = (char)tolower((unsigned char)*p);
    return r;
}

/* Process a Pascal string literal: strip surrounding quotes, unescape ''. */
static char* process_string(const char* s, int len) {
    /* Content is s[1..len-2]. Doubled '' → single '. */
    char* r = (char*)malloc((size_t)len);
    int j = 0;
    for (int i = 1; i < len - 1; ++i) {
        if (s[i] == '\'' && s[i + 1] == '\'') {
            r[j++] = '\'';
            ++i;
        } else {
            r[j++] = s[i];
        }
    }
    r[j] = '\0';
    return r;
}
%}

%option noyywrap
%option yylineno
%option caseless

DIGIT   [0-9]
LETTER  [a-zA-Z_]
ID      {LETTER}({LETTER}|{DIGIT})*
INT     {DIGIT}+
REAL    {DIGIT}+\.({DIGIT}+)?([eE][+-]?{DIGIT}+)?|{DIGIT}+[eE][+-]?{DIGIT}+

%%

[ \t\r]+        { /* skip whitespace */ }
\n              { /* yylineno handles line counting */ }

"{"[^}]*"}"     { /* block comment { ... } */ }

"(*"            {
                    /* block comment (* ... *) */
                    int c, prev = 0;
                    while ((c = yyinput()) != EOF) {
                        if (prev == '*' && c == ')') break;
                        prev = c;
                    }
                }

"//"[^\n]*      { /* line comment */ }

"program"       { return TOK_PROGRAM; }
"var"           { return TOK_VAR; }
"begin"         { return TOK_BEGIN; }
"end"           { return TOK_END; }
"if"            { return TOK_IF; }
"then"          { return TOK_THEN; }
"else"          { return TOK_ELSE; }
"while"         { return TOK_WHILE; }
"do"            { return TOK_DO; }
"for"           { return TOK_FOR; }
"to"            { return TOK_TO; }
"downto"        { return TOK_DOWNTO; }
"procedure"     { return TOK_PROCEDURE; }
"function"      { return TOK_FUNCTION; }
"integer"       { return TOK_INTEGER_TYPE; }
"boolean"       { return TOK_BOOLEAN_TYPE; }
"real"          { return TOK_REAL_TYPE; }
"true"          { yylval.bval = 1; return TOK_BOOL_LIT; }
"false"         { yylval.bval = 0; return TOK_BOOL_LIT; }
"div"           { return TOK_DIV; }
"mod"           { return TOK_MOD; }
"and"           { return TOK_AND; }
"or"            { return TOK_OR; }
"not"           { return TOK_NOT; }
"write"         { return TOK_WRITE; }
"writeln"       { return TOK_WRITELN; }
"readarg"       { return TOK_READARG; }
"trunc"         { return TOK_TRUNC; }

{REAL}          { yylval.dval = atof(yytext); return TOK_REAL_LIT; }
{INT}           { yylval.ival = atoll(yytext); return TOK_INT_LIT; }

'([^']|'')*'   {
                    yylval.sval = process_string(yytext, yyleng);
                    return TOK_STR_LIT;
                }

{ID}            { yylval.sval = lowercase_dup(yytext); return TOK_IDENT; }

":="            { return TOK_ASSIGN; }
"<>"            { return TOK_NEQ; }
"<="            { return TOK_LEQ; }
">="            { return TOK_GEQ; }
"<"             { return '<'; }
">"             { return '>'; }
"="             { return '='; }
"+"             { return '+'; }
"-"             { return '-'; }
"*"             { return '*'; }
"/"             { return '/'; }
"("             { return '('; }
")"             { return ')'; }
";"             { return ';'; }
":"             { return ':'; }
","             { return ','; }
"."             {
                    /* A bare '.' ends the program. Return it. */
                    return '.';
                }

.               {
                    fprintf(stderr, "lexer: unknown character '%s' at line %d\n",
                            yytext, yylineno);
                }

%%
