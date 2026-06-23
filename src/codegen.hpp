#pragma once
// codegen.hpp — LLVM IR code generator for Mini-Pascal
// Author: Igor Simões
//
// Traverses the AST produced by Bison and emits LLVM IR using the LLVM C++ API.
// Semantic type checking is performed inline during traversal.

#include "ast.hpp"
#include "error.hpp"

#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Value.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/GlobalVariable.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class CodeGen {
public:
    CodeGen();

    // Entry point: generate LLVM IR for the entire program.
    void generate(ProgramNode& prog);

    // Write the generated IR to a file (human-readable .ll format).
    void writeIR(const std::string& outPath);

private:
    // ── LLVM infrastructure ──────────────────────────────────────────────────
    llvm::LLVMContext                ctx_;
    std::unique_ptr<llvm::Module>    module_;
    llvm::IRBuilder<>                builder_;

    // External C functions declared once and reused.
    llvm::Function*     printfFn_{nullptr};
    llvm::Function*     atollFn_{nullptr};   // atoll(const char*) → i64

    // Global pointer holding argv (set at program start, read by readarg).
    llvm::GlobalVariable* gArgv_{nullptr};

    // ── Variable scoping ─────────────────────────────────────────────────────

    // Pascal global variables → LLVM GlobalVariable (accessible from all fns).
    struct GlobalVarInfo { PascalType type; llvm::GlobalVariable* gv; };
    std::unordered_map<std::string, GlobalVarInfo> globals_;

    // Pascal local variables / parameters → LLVM AllocaInst (per-function).
    struct LocalVarInfo { PascalType type; llvm::AllocaInst* alloca; };
    std::vector<std::unordered_map<std::string, LocalVarInfo>> localScopes_;

    void pushScope();
    void popScope();
    void declareLocal(const std::string& name, PascalType type, llvm::AllocaInst* a);

    // Returns {type, Value* (either AllocaInst or GlobalVariable)}.
    // Returns {Void, nullptr} when not found.
    std::pair<PascalType, llvm::Value*> lookupVarStorage(const std::string& name);

    // ── Function table ───────────────────────────────────────────────────────
    struct FuncEntry {
        llvm::Function*     fn;
        llvm::FunctionType* fnType;
        PascalType          returnType;
        std::vector<PascalType> paramTypes;
    };
    std::unordered_map<std::string, FuncEntry> funcTable_;

    // ── Current subprogram context ───────────────────────────────────────────
    llvm::Function*    currentFn_{nullptr};
    llvm::AllocaInst*  returnAlloca_{nullptr};  // return-value slot for functions
    std::string        currentFuncName_;
    PascalType         currentRetType_{PascalType::Void};

    // ── Helpers ──────────────────────────────────────────────────────────────

    // Map a Pascal type to an LLVM type.
    llvm::Type* llvmType(PascalType pt);

    // Create an alloca in the entry block of fn (avoids invalidating iterators).
    llvm::AllocaInst* createEntryAlloca(llvm::Function* fn,
                                        const std::string& name,
                                        llvm::Type* type);

    // Coerce val (of type 'from') to type 'to'.
    // Supports integer ↔ real promotion. Errors on incompatible types.
    llvm::Value* coerce(llvm::Value* val, PascalType from, PascalType to, int line);

    // Declare the external C runtime functions (printf, atoll) once.
    void declareCRuntime();

    // ── Code generation ──────────────────────────────────────────────────────

    // Forward-declare all subprograms so they can be called before definition.
    void forwardDeclareSubprog(const SubprogDecl& sub);

    // Generate the LLVM Function body for a subprogram.
    void genSubprog(SubprogDecl& sub);

    // Generate the LLVM main() entry point for the program body.
    void genMain(ProgramNode& prog);

    // Statement dispatch.
    void genStmt(const StmtNode* stmt);
    void genCompound(const CompoundStmt* s);
    void genAssign(const AssignStmt* s);
    void genIf(const IfStmt* s);
    void genWhile(const WhileStmt* s);
    void genFor(const ForStmt* s);
    void genCallStmt(const CallStmt* s);
    void genWrite(const WriteStmt* s);

    // Expression dispatch — returns (LLVM Value*, resolved PascalType).
    struct TypedVal { llvm::Value* val; PascalType type; };
    TypedVal genExpr(const ExprNode* expr);
    TypedVal genBinOp(const BinOpExpr* e);
    TypedVal genUnOp(const UnOpExpr* e);
    TypedVal genCallExpr(const CallExpr* e);

    // printf helpers.
    void emitPrintf(const char* fmt);
    void emitPrintf(const char* fmt, llvm::Value* arg);
    void emitPrintValue(const TypedVal& tv);  // choose format based on type
};
