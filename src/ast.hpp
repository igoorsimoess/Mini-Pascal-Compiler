#pragma once
// ast.hpp — Abstract Syntax Tree for Mini-Pascal
// Author: Igor Simões

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// ─── Pascal Type System ───────────────────────────────────────────────────────

enum class PascalType {
    Integer,  // LLVM i64
    Boolean,  // LLVM i1
    Real,     // LLVM double
    Void,     // procedures / unresolved
    String_   // string literals only (write/writeln args)
};

inline const char* typeName(PascalType t) {
    switch (t) {
        case PascalType::Integer:  return "integer";
        case PascalType::Boolean:  return "boolean";
        case PascalType::Real:     return "real";
        case PascalType::Void:     return "void";
        case PascalType::String_:  return "string";
    }
    return "unknown";
}

// ─── Operators ────────────────────────────────────────────────────────────────

enum class BinOp {
    Add,      // +  (int or real)
    Sub,      // -  (int or real)
    Mul,      // *  (int or real)
    RealDiv,  // /  (always produces real)
    IDiv,     // div (integer division)
    Mod,      // mod (integer remainder)
    And,      // and (boolean)
    Or,       // or  (boolean)
    Eq,       // =
    Ne,       // <>
    Lt,       // <
    Le,       // <=
    Gt,       // >
    Ge        // >=
};

enum class UnOp {
    Neg,  // unary -
    Not   // not (boolean)
};

// ─── Base ────────────────────────────────────────────────────────────────────

struct ASTNode {
    int line{0};
    virtual ~ASTNode() = default;
    ASTNode() = default;
    ASTNode(const ASTNode&) = delete;
    ASTNode& operator=(const ASTNode&) = delete;
};

// ─── Expressions ─────────────────────────────────────────────────────────────

struct ExprNode : ASTNode {
    // Filled in during code generation via type inference.
    PascalType resolvedType{PascalType::Void};
};

using ExprPtr = std::unique_ptr<ExprNode>;

struct IntLitExpr : ExprNode {
    int64_t value;
    explicit IntLitExpr(int64_t v) : value(v) {
        resolvedType = PascalType::Integer;
    }
};

struct RealLitExpr : ExprNode {
    double value;
    explicit RealLitExpr(double v) : value(v) {
        resolvedType = PascalType::Real;
    }
};

struct BoolLitExpr : ExprNode {
    bool value;
    explicit BoolLitExpr(bool v) : value(v) {
        resolvedType = PascalType::Boolean;
    }
};

struct StrLitExpr : ExprNode {
    std::string value;
    explicit StrLitExpr(std::string v) : value(std::move(v)) {
        resolvedType = PascalType::String_;
    }
};

struct VarRefExpr : ExprNode {
    std::string name;  // always lowercase
    explicit VarRefExpr(std::string n) : name(std::move(n)) {}
};

struct BinOpExpr : ExprNode {
    BinOp op;
    ExprPtr left, right;
    BinOpExpr(BinOp op, ExprPtr l, ExprPtr r)
        : op(op), left(std::move(l)), right(std::move(r)) {}
};

struct UnOpExpr : ExprNode {
    UnOp op;
    ExprPtr operand;
    UnOpExpr(UnOp op, ExprPtr e) : op(op), operand(std::move(e)) {}
};

// Function / built-in call used as an expression.
// Special names: "__to_real__"  → sitofp (real(x) cast)
//                "__to_int__"   → fptosi (integer(x) / trunc)
//                "readarg"      → atoll(argv[n])
struct CallExpr : ExprNode {
    std::string name;  // lowercase, or special name above
    std::vector<ExprPtr> args;
    CallExpr(std::string n, std::vector<ExprPtr> a)
        : name(std::move(n)), args(std::move(a)) {}
};

// ─── Statements ───────────────────────────────────────────────────────────────

struct StmtNode : ASTNode {};
using StmtPtr = std::unique_ptr<StmtNode>;

struct EmptyStmt : StmtNode {};

struct CompoundStmt : StmtNode {
    std::vector<StmtPtr> stmts;
};

struct AssignStmt : StmtNode {
    std::string target;  // lowercase; may equal current function name → return
    ExprPtr value;
    AssignStmt(std::string t, ExprPtr v)
        : target(std::move(t)), value(std::move(v)) {}
};

struct IfStmt : StmtNode {
    ExprPtr condition;
    StmtPtr thenBranch;
    StmtPtr elseBranch;  // nullptr when there is no else
};

struct WhileStmt : StmtNode {
    ExprPtr condition;
    StmtPtr body;
};

struct ForStmt : StmtNode {
    std::string varName;
    ExprPtr fromExpr, toExpr;
    bool downto{false};
    StmtPtr body;
};

// Procedure/function call used as a statement (return value discarded).
struct CallStmt : StmtNode {
    std::string name;
    std::vector<ExprPtr> args;
    CallStmt(std::string n, std::vector<ExprPtr> a)
        : name(std::move(n)), args(std::move(a)) {}
};

struct WriteStmt : StmtNode {
    bool newline;              // true → writeln, false → write
    std::vector<ExprPtr> args;
    WriteStmt(bool nl, std::vector<ExprPtr> a)
        : newline(nl), args(std::move(a)) {}
};

// ─── Declarations ─────────────────────────────────────────────────────────────

struct VarDecl {
    std::vector<std::string> names;  // all lowercase
    PascalType type;
};

struct ParamDecl {
    std::string name;  // lowercase
    PascalType type;
    int line{0};
};

// A procedure or a function (distinguished by isFunction + returnType).
struct SubprogDecl : ASTNode {
    std::string name;          // lowercase
    std::vector<ParamDecl> params;
    std::vector<VarDecl> locals;
    StmtPtr body;              // always CompoundStmt
    bool isFunction{false};
    PascalType returnType{PascalType::Void};
};

// ─── Root ────────────────────────────────────────────────────────────────────

struct ProgramNode : ASTNode {
    std::string name;
    std::vector<VarDecl> globals;
    std::vector<std::unique_ptr<SubprogDecl>> subprograms;
    StmtPtr body;              // main program body (CompoundStmt)
};
