/*
 * parser.y — Bison LALR(1) grammar for Mini-Pascal
 * Author: Igor Simões
 */

/* ── Types needed in both the header and the implementation ─────────────── */
%code requires {
#include "ast.hpp"
#include <string>
#include <vector>
#include <memory>

typedef std::vector<ExprNode*>    ExprVec;
typedef std::vector<StmtNode*>    StmtVec;
typedef std::vector<VarDecl>      VarDeclVec;
typedef std::vector<ParamDecl>    ParamVec;
typedef std::vector<std::string>  IdentVec;
typedef std::vector<SubprogDecl*> SubVec;

/* Carrier to pass (var_section + compound_stmt) up the grammar stack. */
struct BlockCarrier {
    VarDeclVec* locals;    /* heap-allocated; may be nullptr */
    StmtNode*   body;      /* always a CompoundStmt*, owned here */
};
}

/* ── Implementation preamble ────────────────────────────────────────────── */
%{
#include "ast.hpp"
#include "error.hpp"
#include "parser.tab.hpp"

#include <cstring>
#include <cstdlib>
#include <cstdio>

extern int  yylineno;
extern int  yylex();
void        yyerror(const char* msg);

ProgramNode* g_program = nullptr;   /* AST root */

/* ── Conversion helpers ─────────────────────────────────────────────────── */

static std::vector<ExprPtr> toExprPtrVec(ExprVec* v) {
    std::vector<ExprPtr> out;
    if (v) {
        for (auto* e : *v) out.emplace_back(e);
        delete v;
    }
    return out;
}

static std::vector<StmtPtr> toStmtPtrVec(StmtVec* v) {
    std::vector<StmtPtr> out;
    if (v) {
        for (auto* s : *v) out.emplace_back(s);
        delete v;
    }
    return out;
}
%}

/* ── Semantic value union ───────────────────────────────────────────────── */
%union {
    long long      ival;
    double         dval;
    int            bval;
    char*          sval;
    int            ptype;
    int            binop;
    ExprNode*      expr;
    StmtNode*      stmt;
    ProgramNode*   prog;
    SubprogDecl*   sub;
    BlockCarrier*  blk;
    ExprVec*       exprVec;
    StmtVec*       stmtVec;
    VarDeclVec*    varVec;
    ParamVec*      paramVec;
    IdentVec*      identVec;
    SubVec*        subVec;
}

/* ── Tokens ─────────────────────────────────────────────────────────────── */
%token TOK_PROGRAM TOK_VAR TOK_BEGIN TOK_END
%token TOK_IF TOK_THEN TOK_ELSE TOK_WHILE TOK_DO
%token TOK_FOR TOK_TO TOK_DOWNTO
%token TOK_PROCEDURE TOK_FUNCTION
%token TOK_INTEGER_TYPE TOK_BOOLEAN_TYPE TOK_REAL_TYPE
%token TOK_DIV TOK_MOD TOK_AND TOK_OR TOK_NOT
%token TOK_WRITE TOK_WRITELN TOK_READARG TOK_TRUNC
%token TOK_ASSIGN TOK_NEQ TOK_LEQ TOK_GEQ

%token <ival> TOK_INT_LIT
%token <dval> TOK_REAL_LIT
%token <bval> TOK_BOOL_LIT
%token <sval> TOK_STR_LIT
%token <sval> TOK_IDENT

/* ── Non-terminal types ─────────────────────────────────────────────────── */
%type <prog>     program
%type <sub>      subprog_decl proc_decl func_decl
%type <subVec>   subprog_list
%type <varVec>   var_section var_decl_list
%type <varVec>   var_decl_item
%type <paramVec> param_list param_groups param_group
%type <identVec> ident_list
%type <ptype>    type
%type <stmt>     stmt assign_stmt if_stmt while_stmt for_stmt
%type <stmt>     call_stmt write_stmt compound_stmt
%type <stmtVec>  stmt_list
%type <blk>      subprog_block
%type <expr>     expr simple_expr term factor
%type <exprVec>  expr_list
%type <binop>    relop

/* ── Operator precedence (low → high) ──────────────────────────────────── */
%expect 1   /* one S/R conflict: dangling else, resolved by default shift */

%left  TOK_OR
%left  TOK_AND
%right TOK_NOT
%nonassoc '=' TOK_NEQ '<' '>' TOK_LEQ TOK_GEQ
%left  '+' '-'
%left  '*' '/' TOK_DIV TOK_MOD
%right UMINUS

%%

/* ═══════════════════════════════════════════════════════════════════════════
   Program
   ═══════════════════════════════════════════════════════════════════════════ */

program
    : TOK_PROGRAM TOK_IDENT ';' var_section subprog_list compound_stmt '.'
        {
            auto* p = new ProgramNode();
            p->line = yylineno;
            p->name = std::string($2); free($2);
            if ($4) { p->globals = std::move(*$4); delete $4; }
            if ($5) {
                for (auto* s : *$5) p->subprograms.emplace_back(s);
                delete $5;
            }
            p->body.reset($6);
            g_program = p;
            $$ = p;
        }
    ;

/* ═══════════════════════════════════════════════════════════════════════════
   Variable section
   ═══════════════════════════════════════════════════════════════════════════ */

var_section
    : TOK_VAR var_decl_list { $$ = $2; }
    | /* empty */           { $$ = nullptr; }
    ;

var_decl_list
    : var_decl_list var_decl_item
        {
            $$ = $1 ? $1 : new VarDeclVec();
            if ($2) {
                for (auto& vd : *$2) $$->push_back(std::move(vd));
                delete $2;
            }
        }
    | var_decl_item
        { $$ = $1 ? $1 : new VarDeclVec(); }
    ;

var_decl_item
    : ident_list ':' type ';'
        {
            $$ = new VarDeclVec();
            VarDecl vd;
            vd.type  = static_cast<PascalType>($3);
            vd.names = std::move(*$1);
            delete $1;
            $$->push_back(std::move(vd));
        }
    ;

/* ═══════════════════════════════════════════════════════════════════════════
   Identifier list
   ═══════════════════════════════════════════════════════════════════════════ */

ident_list
    : ident_list ',' TOK_IDENT
        { $$ = $1; $$->push_back(std::string($3)); free($3); }
    | TOK_IDENT
        { $$ = new IdentVec(); $$->push_back(std::string($1)); free($1); }
    ;

/* ═══════════════════════════════════════════════════════════════════════════
   Type
   ═══════════════════════════════════════════════════════════════════════════ */

type
    : TOK_INTEGER_TYPE { $$ = static_cast<int>(PascalType::Integer); }
    | TOK_BOOLEAN_TYPE { $$ = static_cast<int>(PascalType::Boolean); }
    | TOK_REAL_TYPE    { $$ = static_cast<int>(PascalType::Real);    }
    ;

/* ═══════════════════════════════════════════════════════════════════════════
   Subprogram declarations
   ═══════════════════════════════════════════════════════════════════════════ */

subprog_list
    : subprog_list subprog_decl
        { $$ = $1; if ($2) $$->push_back($2); }
    | /* empty */
        { $$ = new SubVec(); }
    ;

subprog_decl
    : proc_decl { $$ = $1; }
    | func_decl { $$ = $1; }
    ;

/* subprog_block = var section + compound statement.
   Uses BlockCarrier to pass both pieces to the proc/func rule above. */
subprog_block
    : var_section compound_stmt
        {
            $$ = new BlockCarrier();
            $$->locals = $1;
            $$->body   = $2;
        }
    ;

proc_decl
    : TOK_PROCEDURE TOK_IDENT '(' param_list ')' ';' subprog_block ';'
        {
            auto* s       = new SubprogDecl();
            s->name       = std::string($2); free($2);
            s->isFunction = false;
            s->returnType = PascalType::Void;
            if ($4) { s->params = std::move(*$4); delete $4; }
            if ($7->locals) { s->locals = std::move(*$7->locals); delete $7->locals; }
            s->body.reset($7->body);
            delete $7;
            $$ = s;
        }
    | TOK_PROCEDURE TOK_IDENT ';' subprog_block ';'
        {
            auto* s       = new SubprogDecl();
            s->name       = std::string($2); free($2);
            s->isFunction = false;
            s->returnType = PascalType::Void;
            if ($4->locals) { s->locals = std::move(*$4->locals); delete $4->locals; }
            s->body.reset($4->body);
            delete $4;
            $$ = s;
        }
    ;

func_decl
    : TOK_FUNCTION TOK_IDENT '(' param_list ')' ':' type ';' subprog_block ';'
        {
            auto* s       = new SubprogDecl();
            s->name       = std::string($2); free($2);
            s->isFunction = true;
            s->returnType = static_cast<PascalType>($7);
            if ($4) { s->params = std::move(*$4); delete $4; }
            if ($9->locals) { s->locals = std::move(*$9->locals); delete $9->locals; }
            s->body.reset($9->body);
            delete $9;
            $$ = s;
        }
    | TOK_FUNCTION TOK_IDENT ':' type ';' subprog_block ';'
        {
            auto* s       = new SubprogDecl();
            s->name       = std::string($2); free($2);
            s->isFunction = true;
            s->returnType = static_cast<PascalType>($4);
            if ($6->locals) { s->locals = std::move(*$6->locals); delete $6->locals; }
            s->body.reset($6->body);
            delete $6;
            $$ = s;
        }
    ;

/* ═══════════════════════════════════════════════════════════════════════════
   Parameters
   ═══════════════════════════════════════════════════════════════════════════ */

param_list
    : param_groups { $$ = $1; }
    | /* empty */  { $$ = nullptr; }
    ;

param_groups
    : param_groups ';' param_group
        { $$ = $1; if ($3) { for (auto& p : *$3) $$->push_back(p); delete $3; } }
    | param_group
        { $$ = $1; }
    ;

param_group
    : ident_list ':' type
        {
            $$ = new ParamVec();
            PascalType pt = static_cast<PascalType>($3);
            for (auto& nm : *$1) {
                ParamDecl pd;
                pd.name = nm;
                pd.type = pt;
                pd.line = yylineno;
                $$->push_back(pd);
            }
            delete $1;
        }
    ;

/* ═══════════════════════════════════════════════════════════════════════════
   Compound statement
   ═══════════════════════════════════════════════════════════════════════════ */

compound_stmt
    : TOK_BEGIN stmt_list TOK_END
        {
            auto* cs  = new CompoundStmt();
            cs->line  = yylineno;
            cs->stmts = toStmtPtrVec($2);
            $$ = cs;
        }
    ;

/* ═══════════════════════════════════════════════════════════════════════════
   Statement list  (separator ';', trailing ';' allowed via empty stmt)
   ═══════════════════════════════════════════════════════════════════════════ */

stmt_list
    : stmt_list ';' stmt
        { $$ = $1; if ($3 && !dynamic_cast<EmptyStmt*>($3)) $$->push_back($3); else delete $3; }
    | stmt
        { $$ = new StmtVec(); if ($1 && !dynamic_cast<EmptyStmt*>($1)) $$->push_back($1); else delete $1; }
    ;

/* ═══════════════════════════════════════════════════════════════════════════
   Statements
   ═══════════════════════════════════════════════════════════════════════════ */

stmt
    : assign_stmt   { $$ = $1; }
    | if_stmt       { $$ = $1; }
    | while_stmt    { $$ = $1; }
    | for_stmt      { $$ = $1; }
    | compound_stmt { $$ = $1; }
    | call_stmt     { $$ = $1; }
    | write_stmt    { $$ = $1; }
    | /* empty */   { $$ = new EmptyStmt(); }
    ;

assign_stmt
    : TOK_IDENT TOK_ASSIGN expr
        {
            auto* n = new AssignStmt(std::string($1), ExprPtr($3));
            n->line = yylineno;
            free($1);
            $$ = n;
        }
    ;

if_stmt
    : TOK_IF expr TOK_THEN stmt
        {
            auto* n = new IfStmt();
            n->line = yylineno;
            n->condition.reset($2);
            n->thenBranch.reset($4);
            $$ = n;
        }
    | TOK_IF expr TOK_THEN stmt TOK_ELSE stmt
        {
            auto* n = new IfStmt();
            n->line = yylineno;
            n->condition.reset($2);
            n->thenBranch.reset($4);
            n->elseBranch.reset($6);
            $$ = n;
        }
    ;

while_stmt
    : TOK_WHILE expr TOK_DO stmt
        {
            auto* n = new WhileStmt();
            n->line = yylineno;
            n->condition.reset($2);
            n->body.reset($4);
            $$ = n;
        }
    ;

for_stmt
    : TOK_FOR TOK_IDENT TOK_ASSIGN expr TOK_TO expr TOK_DO stmt
        {
            auto* n    = new ForStmt();
            n->line    = yylineno;
            n->varName = std::string($2); free($2);
            n->fromExpr.reset($4);
            n->toExpr.reset($6);
            n->downto  = false;
            n->body.reset($8);
            $$ = n;
        }
    | TOK_FOR TOK_IDENT TOK_ASSIGN expr TOK_DOWNTO expr TOK_DO stmt
        {
            auto* n    = new ForStmt();
            n->line    = yylineno;
            n->varName = std::string($2); free($2);
            n->fromExpr.reset($4);
            n->toExpr.reset($6);
            n->downto  = true;
            n->body.reset($8);
            $$ = n;
        }
    ;

call_stmt
    : TOK_IDENT '(' expr_list ')'
        {
            auto* n = new CallStmt(std::string($1), toExprPtrVec($3));
            n->line = yylineno;
            free($1);
            $$ = n;
        }
    | TOK_IDENT '(' ')'
        {
            auto* n = new CallStmt(std::string($1), {});
            n->line = yylineno;
            free($1);
            $$ = n;
        }
    | TOK_IDENT
        {
            /* No-arg, no-paren procedure call: "someproc;" */
            auto* n = new CallStmt(std::string($1), {});
            n->line = yylineno;
            free($1);
            $$ = n;
        }
    ;

write_stmt
    : TOK_WRITE '(' expr_list ')'
        {
            auto* n = new WriteStmt(false, toExprPtrVec($3));
            n->line = yylineno;
            $$ = n;
        }
    | TOK_WRITELN '(' expr_list ')'
        {
            auto* n = new WriteStmt(true, toExprPtrVec($3));
            n->line = yylineno;
            $$ = n;
        }
    | TOK_WRITELN
        {
            auto* n = new WriteStmt(true, {});
            n->line = yylineno;
            $$ = n;
        }
    ;

/* ═══════════════════════════════════════════════════════════════════════════
   Expressions — explicit precedence via grammar levels (no ambiguity)
   ═══════════════════════════════════════════════════════════════════════════

   Precedence (low → high):
     comparison (=, <>, <, >, <=, >=)  [non-associative]
     or                                 [left]
     and                                [left]
     not                                [right / prefix]
     additive (+, -)                    [left]
     multiplicative (*, /, div, mod)    [left]
     unary minus                        [right / prefix]
     factor (atoms, calls, parens)

   ═══════════════════════════════════════════════════════════════════════════ */

expr
    : simple_expr { $$ = $1; }
    | simple_expr relop simple_expr
        {
            auto* n = new BinOpExpr(static_cast<BinOp>($2),
                                    ExprPtr($1), ExprPtr($3));
            n->line = yylineno;
            $$ = n;
        }
    ;

relop
    : '='      { $$ = static_cast<int>(BinOp::Eq); }
    | TOK_NEQ  { $$ = static_cast<int>(BinOp::Ne); }
    | '<'      { $$ = static_cast<int>(BinOp::Lt); }
    | '>'      { $$ = static_cast<int>(BinOp::Gt); }
    | TOK_LEQ  { $$ = static_cast<int>(BinOp::Le); }
    | TOK_GEQ  { $$ = static_cast<int>(BinOp::Ge); }
    ;

simple_expr
    : term { $$ = $1; }
    | simple_expr '+' term
        { $$ = new BinOpExpr(BinOp::Add, ExprPtr($1), ExprPtr($3)); $$->line = yylineno; }
    | simple_expr '-' term
        { $$ = new BinOpExpr(BinOp::Sub, ExprPtr($1), ExprPtr($3)); $$->line = yylineno; }
    | simple_expr TOK_OR term
        { $$ = new BinOpExpr(BinOp::Or,  ExprPtr($1), ExprPtr($3)); $$->line = yylineno; }
    ;

term
    : factor { $$ = $1; }
    | term '*' factor
        { $$ = new BinOpExpr(BinOp::Mul,     ExprPtr($1), ExprPtr($3)); $$->line = yylineno; }
    | term '/' factor
        { $$ = new BinOpExpr(BinOp::RealDiv,  ExprPtr($1), ExprPtr($3)); $$->line = yylineno; }
    | term TOK_DIV factor
        { $$ = new BinOpExpr(BinOp::IDiv,     ExprPtr($1), ExprPtr($3)); $$->line = yylineno; }
    | term TOK_MOD factor
        { $$ = new BinOpExpr(BinOp::Mod,      ExprPtr($1), ExprPtr($3)); $$->line = yylineno; }
    | term TOK_AND factor
        { $$ = new BinOpExpr(BinOp::And,      ExprPtr($1), ExprPtr($3)); $$->line = yylineno; }
    ;

factor
    : TOK_INT_LIT
        { $$ = new IntLitExpr($1);         $$->line = yylineno; }
    | TOK_REAL_LIT
        { $$ = new RealLitExpr($1);        $$->line = yylineno; }
    | TOK_BOOL_LIT
        { $$ = new BoolLitExpr($1 != 0);   $$->line = yylineno; }
    | TOK_STR_LIT
        { $$ = new StrLitExpr(std::string($1)); $$->line = yylineno; free($1); }
    | TOK_IDENT
        { $$ = new VarRefExpr(std::string($1)); $$->line = yylineno; free($1); }
    | '(' expr ')'
        { $$ = $2; }
    | TOK_NOT factor
        { $$ = new UnOpExpr(UnOp::Not, ExprPtr($2)); $$->line = yylineno; }
    | '-' factor %prec UMINUS
        { $$ = new UnOpExpr(UnOp::Neg, ExprPtr($2)); $$->line = yylineno; }

    /* User-defined function call */
    | TOK_IDENT '(' expr_list ')'
        {
            auto* n = new CallExpr(std::string($1), toExprPtrVec($3));
            n->line = yylineno; free($1);
            $$ = n;
        }
    | TOK_IDENT '(' ')'
        {
            auto* n = new CallExpr(std::string($1), {});
            n->line = yylineno; free($1);
            $$ = n;
        }

    /* Built-in type casts using type keywords */
    | TOK_REAL_TYPE '(' expr ')'
        {
            std::vector<ExprPtr> args; args.emplace_back($3);
            auto* n = new CallExpr("__to_real__", std::move(args));
            n->line = yylineno; $$ = n;
        }
    | TOK_INTEGER_TYPE '(' expr ')'
        {
            std::vector<ExprPtr> args; args.emplace_back($3);
            auto* n = new CallExpr("__to_int__", std::move(args));
            n->line = yylineno; $$ = n;
        }
    | TOK_TRUNC '(' expr ')'
        {
            std::vector<ExprPtr> args; args.emplace_back($3);
            auto* n = new CallExpr("__to_int__", std::move(args));
            n->line = yylineno; $$ = n;
        }
    | TOK_READARG '(' expr ')'
        {
            std::vector<ExprPtr> args; args.emplace_back($3);
            auto* n = new CallExpr("readarg", std::move(args));
            n->line = yylineno; $$ = n;
        }
    ;

/* ═══════════════════════════════════════════════════════════════════════════
   Expression list
   ═══════════════════════════════════════════════════════════════════════════ */

expr_list
    : expr_list ',' expr
        { $$ = $1; $$->push_back($3); }
    | expr
        { $$ = new ExprVec(); $$->push_back($1); }
    ;

%%

/* ── Error handler ─────────────────────────────────────────────────────── */

void yyerror(const char* msg) {
    fprintf(stderr, "syntax error at line %d: %s\n", yylineno, msg);
    exit(1);
}
