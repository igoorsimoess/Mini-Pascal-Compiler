// codegen.cpp — LLVM IR generation for Mini-Pascal
// Author: Igor Simões

#include "codegen.hpp"

#include "llvm/IR/BasicBlock.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Type.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/raw_ostream.h"

#include <cassert>
#include <iostream>

// ─── Constructor ──────────────────────────────────────────────────────────────

CodeGen::CodeGen()
    : module_(std::make_unique<llvm::Module>("minipascal", ctx_)),
      builder_(ctx_) {}

// ─── Entry point ─────────────────────────────────────────────────────────────

void CodeGen::generate(ProgramNode& prog) {
    declareCRuntime();

    // Declare a module-level pointer to store argv (for readarg).
    auto* ptrTy = llvm::PointerType::getUnqual(ctx_);
    gArgv_ = new llvm::GlobalVariable(
        *module_, ptrTy, /*isConstant=*/false,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantPointerNull::get(ptrTy),
        "__g_argv__");

    // Declare Pascal global variables as LLVM GlobalVariables.
    for (auto& vd : prog.globals) {
        for (auto& nm : vd.names) {
            auto* ty = llvmType(vd.type);
            auto* gv = new llvm::GlobalVariable(
                *module_, ty, /*isConstant=*/false,
                llvm::GlobalValue::InternalLinkage,
                llvm::Constant::getNullValue(ty),
                nm);
            globals_[nm] = {vd.type, gv};
        }
    }

    // Forward-declare all procedures/functions so mutual recursion works.
    for (auto& sub : prog.subprograms)
        forwardDeclareSubprog(*sub);

    // Generate code for each subprogram.
    for (auto& sub : prog.subprograms)
        genSubprog(*sub);

    // Generate the LLVM main() for the program body.
    genMain(prog);

    // Verify IR correctness.
    std::string errStr;
    llvm::raw_string_ostream errStream(errStr);
    if (llvm::verifyModule(*module_, &errStream)) {
        std::cerr << "internal: LLVM IR verification failed:\n"
                  << errStream.str() << "\n";
        std::exit(1);
    }
}

void CodeGen::writeIR(const std::string& outPath) {
    std::error_code EC;
    llvm::raw_fd_ostream out(outPath, EC, llvm::sys::fs::OF_None);
    if (EC) {
        std::cerr << "error: cannot write IR to '" << outPath
                  << "': " << EC.message() << "\n";
        std::exit(1);
    }
    module_->print(out, nullptr);
}

// ─── C runtime declarations ───────────────────────────────────────────────────

void CodeGen::declareCRuntime() {
    auto* ptrTy  = llvm::PointerType::getUnqual(ctx_);
    auto* i32Ty  = llvm::Type::getInt32Ty(ctx_);
    auto* i64Ty  = llvm::Type::getInt64Ty(ctx_);

    // int printf(const char* fmt, ...)
    auto* printfTy = llvm::FunctionType::get(i32Ty, {ptrTy}, /*vararg=*/true);
    printfFn_ = llvm::Function::Create(
        printfTy, llvm::Function::ExternalLinkage, "printf", *module_);
    printfFn_->setDoesNotThrow();

    // long long atoll(const char*)
    auto* atollTy = llvm::FunctionType::get(i64Ty, {ptrTy}, /*vararg=*/false);
    atollFn_ = llvm::Function::Create(
        atollTy, llvm::Function::ExternalLinkage, "atoll", *module_);
    atollFn_->setDoesNotThrow();
}

// ─── Type mapping ─────────────────────────────────────────────────────────────

llvm::Type* CodeGen::llvmType(PascalType pt) {
    switch (pt) {
        case PascalType::Integer:  return llvm::Type::getInt64Ty(ctx_);
        case PascalType::Boolean:  return llvm::Type::getInt1Ty(ctx_);
        case PascalType::Real:     return llvm::Type::getDoubleTy(ctx_);
        default:
            std::cerr << "internal: no LLVM type for " << typeName(pt) << "\n";
            std::exit(1);
    }
}

// ─── Alloca in entry block ────────────────────────────────────────────────────

llvm::AllocaInst* CodeGen::createEntryAlloca(llvm::Function* fn,
                                              const std::string& name,
                                              llvm::Type* type) {
    auto savedBB = builder_.GetInsertBlock();
    auto savedPt = builder_.GetInsertPoint();

    auto& entry = fn->getEntryBlock();
    builder_.SetInsertPoint(&entry, entry.begin());
    auto* alloca = builder_.CreateAlloca(type, nullptr, name);

    builder_.SetInsertPoint(savedBB, savedPt);
    return alloca;
}

// ─── Scope management ────────────────────────────────────────────────────────

void CodeGen::pushScope() { localScopes_.emplace_back(); }
void CodeGen::popScope()  { if (!localScopes_.empty()) localScopes_.pop_back(); }

void CodeGen::declareLocal(const std::string& name, PascalType type,
                            llvm::AllocaInst* a) {
    localScopes_.back()[name] = {type, a};
}

std::pair<PascalType, llvm::Value*>
CodeGen::lookupVarStorage(const std::string& name) {
    // Search local scopes innermost-first.
    for (auto it = localScopes_.rbegin(); it != localScopes_.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end())
            return {found->second.type, found->second.alloca};
    }
    // Fall back to globals.
    auto git = globals_.find(name);
    if (git != globals_.end())
        return {git->second.type, git->second.gv};
    return {PascalType::Void, nullptr};
}

// ─── Type coercion ────────────────────────────────────────────────────────────

llvm::Value* CodeGen::coerce(llvm::Value* val, PascalType from,
                              PascalType to, int line) {
    if (from == to) return val;

    // integer → real
    if (from == PascalType::Integer && to == PascalType::Real)
        return builder_.CreateSIToFP(val, llvm::Type::getDoubleTy(ctx_), "itof");

    // real → integer (truncate). Only via an explicit trunc()/integer() cast,
    // which routes through here after constructing the node; direct assignment
    // of a real to an integer is reported as a mismatch below.
    if (from == PascalType::Real && to == PascalType::Integer)
        return builder_.CreateFPToSI(val, llvm::Type::getInt64Ty(ctx_), "ftoi");

    // boolean and integer are distinct types in Pascal: no implicit conversion.
    // (e.g. "x := true" where x is integer is a type error.)

    compileError(line, std::string("type mismatch: cannot use '") +
                 typeName(from) + "' where '" + typeName(to) + "' expected");
}

// ─── Forward-declare subprograms ─────────────────────────────────────────────

void CodeGen::forwardDeclareSubprog(const SubprogDecl& sub) {
    std::vector<llvm::Type*> paramTypes;
    std::vector<PascalType>  pascalParamTypes;
    for (auto& p : sub.params) {
        paramTypes.push_back(llvmType(p.type));
        pascalParamTypes.push_back(p.type);
    }

    llvm::Type* retTy = sub.isFunction
                            ? llvmType(sub.returnType)
                            : llvm::Type::getVoidTy(ctx_);

    auto* fnType = llvm::FunctionType::get(retTy, paramTypes, /*vararg=*/false);
    auto* fn = llvm::Function::Create(
        fnType, llvm::Function::InternalLinkage, sub.name, *module_);

    // Name the parameters for readability in the IR.
    unsigned idx = 0;
    for (auto& arg : fn->args())
        arg.setName(sub.params[idx++].name);

    funcTable_[sub.name] = {fn, fnType, sub.returnType,
                             std::move(pascalParamTypes)};
}

// ─── Generate a subprogram ───────────────────────────────────────────────────

void CodeGen::genSubprog(SubprogDecl& sub) {
    auto& entry = funcTable_.at(sub.name);
    auto* fn    = entry.fn;

    auto* bb = llvm::BasicBlock::Create(ctx_, "entry", fn);
    builder_.SetInsertPoint(bb);

    // Save outer context.
    auto* savedFn     = currentFn_;
    auto* savedRetA   = returnAlloca_;
    auto  savedName   = currentFuncName_;
    auto  savedRetTy  = currentRetType_;

    currentFn_       = fn;
    currentFuncName_ = sub.name;
    currentRetType_  = sub.returnType;
    returnAlloca_    = nullptr;

    pushScope();

    // Allocate a slot for the return value (Pascal functions set it via
    // "funcName := expr").
    if (sub.isFunction) {
        returnAlloca_ = createEntryAlloca(fn, "__ret__", llvmType(sub.returnType));
        // Zero-initialise.
        builder_.CreateStore(
            llvm::Constant::getNullValue(llvmType(sub.returnType)),
            returnAlloca_);
    }

    // Allocate each parameter: copy the LLVM argument to an alloca so
    // the parameter can be used as a mutable local variable.
    unsigned idx = 0;
    for (auto& arg : fn->args()) {
        auto& p   = sub.params[idx++];
        auto* a   = createEntryAlloca(fn, p.name, llvmType(p.type));
        builder_.CreateStore(&arg, a);
        declareLocal(p.name, p.type, a);
    }

    // Allocate local variables.
    for (auto& vd : sub.locals) {
        for (auto& nm : vd.names) {
            auto* a = createEntryAlloca(fn, nm, llvmType(vd.type));
            builder_.CreateStore(
                llvm::Constant::getNullValue(llvmType(vd.type)), a);
            declareLocal(nm, vd.type, a);
        }
    }

    // Generate the body.
    genStmt(sub.body.get());

    // Add terminator if the last block is still open.
    if (!builder_.GetInsertBlock()->getTerminator()) {
        if (sub.isFunction) {
            auto* rv = builder_.CreateLoad(
                llvmType(sub.returnType), returnAlloca_, "retval");
            builder_.CreateRet(rv);
        } else {
            builder_.CreateRetVoid();
        }
    }

    popScope();

    // Restore outer context.
    currentFn_       = savedFn;
    returnAlloca_    = savedRetA;
    currentFuncName_ = savedName;
    currentRetType_  = savedRetTy;
}

// ─── Generate main ───────────────────────────────────────────────────────────

void CodeGen::genMain(ProgramNode& prog) {
    auto* i32Ty = llvm::Type::getInt32Ty(ctx_);
    auto* ptrTy = llvm::PointerType::getUnqual(ctx_);

    // int main(int argc, char** argv)
    auto* mainTy = llvm::FunctionType::get(i32Ty, {i32Ty, ptrTy},
                                            /*vararg=*/false);
    auto* mainFn = llvm::Function::Create(
        mainTy, llvm::Function::ExternalLinkage, "main", *module_);
    mainFn->getArg(0)->setName("argc");
    mainFn->getArg(1)->setName("argv");

    auto* bb = llvm::BasicBlock::Create(ctx_, "entry", mainFn);
    builder_.SetInsertPoint(bb);

    currentFn_       = mainFn;
    currentFuncName_ = "";
    currentRetType_  = PascalType::Void;
    returnAlloca_    = nullptr;

    // Store argv in the global so readarg can access it from any subprogram.
    builder_.CreateStore(mainFn->getArg(1), gArgv_);

    pushScope();
    genStmt(prog.body.get());
    popScope();

    if (!builder_.GetInsertBlock()->getTerminator())
        builder_.CreateRet(llvm::ConstantInt::get(i32Ty, 0));
}

// ─── Statement generation ────────────────────────────────────────────────────

void CodeGen::genStmt(const StmtNode* stmt) {
    if (!stmt) return;
    if (auto* s = dynamic_cast<const EmptyStmt*>(stmt))        { (void)s; return; }
    if (auto* s = dynamic_cast<const CompoundStmt*>(stmt))     { genCompound(s); return; }
    if (auto* s = dynamic_cast<const AssignStmt*>(stmt))       { genAssign(s);   return; }
    if (auto* s = dynamic_cast<const IfStmt*>(stmt))           { genIf(s);       return; }
    if (auto* s = dynamic_cast<const WhileStmt*>(stmt))        { genWhile(s);    return; }
    if (auto* s = dynamic_cast<const ForStmt*>(stmt))          { genFor(s);      return; }
    if (auto* s = dynamic_cast<const CallStmt*>(stmt))         { genCallStmt(s); return; }
    if (auto* s = dynamic_cast<const WriteStmt*>(stmt))        { genWrite(s);    return; }
    compileError(0, "internal: unhandled statement kind");
}

void CodeGen::genCompound(const CompoundStmt* s) {
    for (auto& st : s->stmts)
        genStmt(st.get());
}

void CodeGen::genAssign(const AssignStmt* s) {
    auto tv = genExpr(s->value.get());

    // Pascal function-return assignment: "funcName := expr"
    if (s->target == currentFuncName_ && returnAlloca_) {
        auto* coerced = coerce(tv.val, tv.type, currentRetType_, s->line);
        builder_.CreateStore(coerced, returnAlloca_);
        return;
    }

    auto [varType, ptr] = lookupVarStorage(s->target);
    if (!ptr)
        compileError(s->line, "undeclared variable '" + s->target + "'");

    auto* coerced = coerce(tv.val, tv.type, varType, s->line);
    builder_.CreateStore(coerced, ptr);
}

void CodeGen::genIf(const IfStmt* s) {
    auto cond = genExpr(s->condition.get());
    if (cond.type != PascalType::Boolean)
        compileError(s->condition->line,
                     "if condition must be boolean, got " +
                     std::string(typeName(cond.type)));

    auto* thenBB  = llvm::BasicBlock::Create(ctx_, "if.then", currentFn_);
    auto* elseBB  = llvm::BasicBlock::Create(ctx_, "if.else", currentFn_);
    auto* mergeBB = llvm::BasicBlock::Create(ctx_, "if.end",  currentFn_);

    builder_.CreateCondBr(cond.val, thenBB, elseBB);

    // Then branch.
    builder_.SetInsertPoint(thenBB);
    genStmt(s->thenBranch.get());
    if (!builder_.GetInsertBlock()->getTerminator())
        builder_.CreateBr(mergeBB);

    // Else branch.
    builder_.SetInsertPoint(elseBB);
    if (s->elseBranch)
        genStmt(s->elseBranch.get());
    if (!builder_.GetInsertBlock()->getTerminator())
        builder_.CreateBr(mergeBB);

    builder_.SetInsertPoint(mergeBB);
}

void CodeGen::genWhile(const WhileStmt* s) {
    auto* headerBB = llvm::BasicBlock::Create(ctx_, "while.cond", currentFn_);
    auto* bodyBB   = llvm::BasicBlock::Create(ctx_, "while.body", currentFn_);
    auto* exitBB   = llvm::BasicBlock::Create(ctx_, "while.end",  currentFn_);

    builder_.CreateBr(headerBB);

    // Condition check.
    builder_.SetInsertPoint(headerBB);
    auto cond = genExpr(s->condition.get());
    if (cond.type != PascalType::Boolean)
        compileError(s->condition->line,
                     "while condition must be boolean, got " +
                     std::string(typeName(cond.type)));
    builder_.CreateCondBr(cond.val, bodyBB, exitBB);

    // Body.
    builder_.SetInsertPoint(bodyBB);
    genStmt(s->body.get());
    if (!builder_.GetInsertBlock()->getTerminator())
        builder_.CreateBr(headerBB);

    builder_.SetInsertPoint(exitBB);
}

void CodeGen::genFor(const ForStmt* s) {
    // for i := from (to|downto) limit do body
    // Desugared as:
    //   i := from
    //   while i <= limit  (or i >= limit for downto) do begin body; i := i ± 1 end

    auto [varType, varPtr] = lookupVarStorage(s->varName);
    if (!varPtr)
        compileError(s->fromExpr->line,
                     "undeclared variable '" + s->varName + "'");
    if (varType != PascalType::Integer)
        compileError(s->fromExpr->line, "for loop variable must be integer");

    auto fromTv = genExpr(s->fromExpr.get());
    builder_.CreateStore(coerce(fromTv.val, fromTv.type, PascalType::Integer,
                                s->fromExpr->line),
                         varPtr);

    auto* headerBB = llvm::BasicBlock::Create(ctx_, "for.cond", currentFn_);
    auto* bodyBB   = llvm::BasicBlock::Create(ctx_, "for.body", currentFn_);
    auto* exitBB   = llvm::BasicBlock::Create(ctx_, "for.end",  currentFn_);

    builder_.CreateBr(headerBB);

    // Condition: i <= limit  (or i >= limit for downto).
    builder_.SetInsertPoint(headerBB);
    auto* i64Ty = llvm::Type::getInt64Ty(ctx_);
    auto* curI  = builder_.CreateLoad(i64Ty, varPtr, s->varName);
    auto toTv   = genExpr(s->toExpr.get());
    auto* limit = coerce(toTv.val, toTv.type, PascalType::Integer,
                         s->toExpr->line);
    llvm::Value* cond = s->downto
                          ? builder_.CreateICmpSGE(curI, limit, "for.cge")
                          : builder_.CreateICmpSLE(curI, limit, "for.cle");
    builder_.CreateCondBr(cond, bodyBB, exitBB);

    // Body + increment.
    builder_.SetInsertPoint(bodyBB);
    genStmt(s->body.get());

    if (!builder_.GetInsertBlock()->getTerminator()) {
        auto* cur = builder_.CreateLoad(i64Ty, varPtr, s->varName);
        auto* one = llvm::ConstantInt::get(i64Ty, 1);
        auto* next = s->downto
                       ? builder_.CreateSub(cur, one, "for.dec")
                       : builder_.CreateAdd(cur, one, "for.inc");
        builder_.CreateStore(next, varPtr);
        builder_.CreateBr(headerBB);
    }

    builder_.SetInsertPoint(exitBB);
}

void CodeGen::genCallStmt(const CallStmt* s) {
    auto it = funcTable_.find(s->name);
    if (it == funcTable_.end())
        compileError(s->line, "undeclared procedure/function '" + s->name + "'");

    auto& fe = it->second;
    if (s->args.size() != fe.paramTypes.size())
        compileError(s->line, "wrong number of arguments for '" + s->name + "'");

    std::vector<llvm::Value*> argVals;
    for (size_t i = 0; i < s->args.size(); ++i) {
        auto tv = genExpr(s->args[i].get());
        argVals.push_back(coerce(tv.val, tv.type, fe.paramTypes[i],
                                 s->args[i]->line));
    }

    builder_.CreateCall(fe.fnType, fe.fn, argVals);
}

// ─── write / writeln ─────────────────────────────────────────────────────────

void CodeGen::genWrite(const WriteStmt* s) {
    for (auto& argExpr : s->args) {
        auto tv = genExpr(argExpr.get());
        emitPrintValue(tv);
    }
    if (s->newline)
        emitPrintf("\n");
}

void CodeGen::emitPrintf(const char* fmt) {
    auto* fmtVal = builder_.CreateGlobalStringPtr(fmt, "fmt");
    builder_.CreateCall(
        printfFn_->getFunctionType(), printfFn_, {fmtVal});
}

void CodeGen::emitPrintf(const char* fmt, llvm::Value* arg) {
    auto* fmtVal = builder_.CreateGlobalStringPtr(fmt, "fmt");
    builder_.CreateCall(
        printfFn_->getFunctionType(), printfFn_, {fmtVal, arg});
}

void CodeGen::emitPrintValue(const TypedVal& tv) {
    switch (tv.type) {
        case PascalType::Integer:
            emitPrintf("%lld", tv.val);
            break;
        case PascalType::Real:
            emitPrintf("%g", tv.val);
            break;
        case PascalType::Boolean: {
            // Print "true" or "false" using a conditional.
            auto* trueBB  = llvm::BasicBlock::Create(ctx_, "print.true",  currentFn_);
            auto* falseBB = llvm::BasicBlock::Create(ctx_, "print.false", currentFn_);
            auto* endBB   = llvm::BasicBlock::Create(ctx_, "print.end",   currentFn_);
            builder_.CreateCondBr(tv.val, trueBB, falseBB);
            builder_.SetInsertPoint(trueBB);
            emitPrintf("true");
            builder_.CreateBr(endBB);
            builder_.SetInsertPoint(falseBB);
            emitPrintf("false");
            builder_.CreateBr(endBB);
            builder_.SetInsertPoint(endBB);
            break;
        }
        case PascalType::String_:
            // String literals are already GlobalStringPtr values.
            emitPrintf("%s", tv.val);
            break;
        default:
            compileError(0, "internal: cannot print value of type " +
                            std::string(typeName(tv.type)));
    }
}

// ─── Expression generation ───────────────────────────────────────────────────

CodeGen::TypedVal CodeGen::genExpr(const ExprNode* expr) {
    if (!expr) compileError(0, "internal: null expression");

    if (auto* e = dynamic_cast<const IntLitExpr*>(expr))
        return { llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx_),
                                        (uint64_t)e->value, /*signed=*/true),
                 PascalType::Integer };

    if (auto* e = dynamic_cast<const RealLitExpr*>(expr))
        return { llvm::ConstantFP::get(llvm::Type::getDoubleTy(ctx_), e->value),
                 PascalType::Real };

    if (auto* e = dynamic_cast<const BoolLitExpr*>(expr))
        return { e->value ? builder_.getTrue() : builder_.getFalse(),
                 PascalType::Boolean };

    if (auto* e = dynamic_cast<const StrLitExpr*>(expr))
        return { builder_.CreateGlobalStringPtr(e->value, "str"),
                 PascalType::String_ };

    if (auto* e = dynamic_cast<const VarRefExpr*>(expr)) {
        auto [type, ptr] = lookupVarStorage(e->name);
        if (!ptr)
            compileError(e->line, "undeclared variable '" + e->name + "'");
        return { builder_.CreateLoad(llvmType(type), ptr, e->name), type };
    }

    if (auto* e = dynamic_cast<const BinOpExpr*>(expr))   return genBinOp(e);
    if (auto* e = dynamic_cast<const UnOpExpr*>(expr))    return genUnOp(e);
    if (auto* e = dynamic_cast<const CallExpr*>(expr))    return genCallExpr(e);

    compileError(0, "internal: unhandled expression kind");
}

// ─── Binary operators ────────────────────────────────────────────────────────

CodeGen::TypedVal CodeGen::genBinOp(const BinOpExpr* e) {
    auto left  = genExpr(e->left.get());
    auto right = genExpr(e->right.get());

    // Promote integer → real when one operand is real.
    bool needsReal = (left.type == PascalType::Real ||
                      right.type == PascalType::Real);

    if (needsReal && e->op != BinOp::IDiv && e->op != BinOp::Mod &&
        e->op != BinOp::And && e->op != BinOp::Or) {
        left.val  = coerce(left.val,  left.type,  PascalType::Real, e->line);
        left.type = PascalType::Real;
        right.val = coerce(right.val, right.type, PascalType::Real, e->line);
        right.type = PascalType::Real;
    }

    llvm::Value* result = nullptr;
    PascalType   resType = PascalType::Integer;

    if (left.type == PascalType::Real) {
        // Floating-point arithmetic / comparison.
        switch (e->op) {
            case BinOp::Add:     result = builder_.CreateFAdd(left.val, right.val, "fadd"); resType = PascalType::Real;    break;
            case BinOp::Sub:     result = builder_.CreateFSub(left.val, right.val, "fsub"); resType = PascalType::Real;    break;
            case BinOp::Mul:     result = builder_.CreateFMul(left.val, right.val, "fmul"); resType = PascalType::Real;    break;
            case BinOp::RealDiv: result = builder_.CreateFDiv(left.val, right.val, "fdiv"); resType = PascalType::Real;    break;
            case BinOp::Eq:  result = builder_.CreateFCmpOEQ(left.val, right.val, "fcmp_eq");  resType = PascalType::Boolean; break;
            case BinOp::Ne:  result = builder_.CreateFCmpONE(left.val, right.val, "fcmp_ne");  resType = PascalType::Boolean; break;
            case BinOp::Lt:  result = builder_.CreateFCmpOLT(left.val, right.val, "fcmp_lt");  resType = PascalType::Boolean; break;
            case BinOp::Le:  result = builder_.CreateFCmpOLE(left.val, right.val, "fcmp_le");  resType = PascalType::Boolean; break;
            case BinOp::Gt:  result = builder_.CreateFCmpOGT(left.val, right.val, "fcmp_gt");  resType = PascalType::Boolean; break;
            case BinOp::Ge:  result = builder_.CreateFCmpOGE(left.val, right.val, "fcmp_ge");  resType = PascalType::Boolean; break;
            default:
                compileError(e->line, "operator not supported on real type");
        }
    } else if (left.type == PascalType::Integer) {
        // Integer arithmetic / comparison.
        switch (e->op) {
            case BinOp::Add:     result = builder_.CreateAdd(left.val, right.val, "add");    resType = PascalType::Integer; break;
            case BinOp::Sub:     result = builder_.CreateSub(left.val, right.val, "sub");    resType = PascalType::Integer; break;
            case BinOp::Mul:     result = builder_.CreateMul(left.val, right.val, "mul");    resType = PascalType::Integer; break;
            case BinOp::IDiv:    result = builder_.CreateSDiv(left.val, right.val, "idiv");  resType = PascalType::Integer; break;
            case BinOp::Mod:     result = builder_.CreateSRem(left.val, right.val, "imod");  resType = PascalType::Integer; break;
            case BinOp::RealDiv: {
                // Pascal "/" on integers: promote both to real.
                auto* lf = builder_.CreateSIToFP(left.val,  llvm::Type::getDoubleTy(ctx_), "itof_l");
                auto* rf = builder_.CreateSIToFP(right.val, llvm::Type::getDoubleTy(ctx_), "itof_r");
                result = builder_.CreateFDiv(lf, rf, "fdiv");
                resType = PascalType::Real;
                break;
            }
            case BinOp::Eq:  result = builder_.CreateICmpEQ(left.val, right.val, "icmp_eq");  resType = PascalType::Boolean; break;
            case BinOp::Ne:  result = builder_.CreateICmpNE(left.val, right.val, "icmp_ne");  resType = PascalType::Boolean; break;
            case BinOp::Lt:  result = builder_.CreateICmpSLT(left.val, right.val, "icmp_lt"); resType = PascalType::Boolean; break;
            case BinOp::Le:  result = builder_.CreateICmpSLE(left.val, right.val, "icmp_le"); resType = PascalType::Boolean; break;
            case BinOp::Gt:  result = builder_.CreateICmpSGT(left.val, right.val, "icmp_gt"); resType = PascalType::Boolean; break;
            case BinOp::Ge:  result = builder_.CreateICmpSGE(left.val, right.val, "icmp_ge"); resType = PascalType::Boolean; break;
            default:
                compileError(e->line, "operator not supported on integer type");
        }
    } else if (left.type == PascalType::Boolean) {
        // Boolean logic only.
        switch (e->op) {
            case BinOp::And: result = builder_.CreateAnd(left.val, right.val, "bool_and"); resType = PascalType::Boolean; break;
            case BinOp::Or:  result = builder_.CreateOr(left.val, right.val, "bool_or");  resType = PascalType::Boolean; break;
            case BinOp::Eq:  result = builder_.CreateICmpEQ(left.val, right.val, "bool_eq"); resType = PascalType::Boolean; break;
            case BinOp::Ne:  result = builder_.CreateICmpNE(left.val, right.val, "bool_ne"); resType = PascalType::Boolean; break;
            default:
                compileError(e->line, "operator not supported on boolean type");
        }
    } else {
        compileError(e->line, "binary operator applied to unsupported type");
    }

    return {result, resType};
}

// ─── Unary operators ─────────────────────────────────────────────────────────

CodeGen::TypedVal CodeGen::genUnOp(const UnOpExpr* e) {
    auto tv = genExpr(e->operand.get());

    if (e->op == UnOp::Neg) {
        if (tv.type == PascalType::Integer)
            return { builder_.CreateNeg(tv.val, "ineg"), PascalType::Integer };
        if (tv.type == PascalType::Real)
            return { builder_.CreateFNeg(tv.val, "fneg"), PascalType::Real };
        compileError(e->line, "unary '-' requires numeric type");
    }

    if (e->op == UnOp::Not) {
        if (tv.type != PascalType::Boolean)
            compileError(e->line, "'not' requires boolean operand");
        // XOR with true = logical NOT for i1.
        return { builder_.CreateXor(tv.val, builder_.getTrue(), "bnot"),
                 PascalType::Boolean };
    }

    compileError(e->line, "internal: unknown unary op");
}

// ─── Function/built-in call expression ───────────────────────────────────────

CodeGen::TypedVal CodeGen::genCallExpr(const CallExpr* e) {
    // ── Built-ins ──────────────────────────────────────────────────────────

    // readarg(n) — returns argv[n] interpreted as int64.
    if (e->name == "readarg") {
        if (e->args.size() != 1)
            compileError(e->line, "readarg takes exactly one argument");
        auto nTv  = genExpr(e->args[0].get());
        auto* idx = coerce(nTv.val, nTv.type, PascalType::Integer, e->line);

        auto* ptrTy = llvm::PointerType::getUnqual(ctx_);
        auto* argv  = builder_.CreateLoad(ptrTy, gArgv_, "argv");
        // argv[n]: GEP with element type = ptr (argv is ptr-to-ptr).
        auto* argPtr = builder_.CreateGEP(ptrTy, argv, {idx}, "arg_ptr");
        auto* argStr = builder_.CreateLoad(ptrTy, argPtr, "arg_str");
        auto* result = builder_.CreateCall(
            atollFn_->getFunctionType(), atollFn_, {argStr}, "readarg_val");
        return {result, PascalType::Integer};
    }

    // __to_real__(x) — integer to real cast  (Pascal: real(x)).
    if (e->name == "__to_real__") {
        if (e->args.size() != 1)
            compileError(e->line, "real() takes exactly one argument");
        auto tv = genExpr(e->args[0].get());
        if (tv.type == PascalType::Real) return tv;  // already real
        auto* casted = coerce(tv.val, tv.type, PascalType::Real, e->line);
        return {casted, PascalType::Real};
    }

    // __to_int__(x) — real to integer truncation (Pascal: trunc(x)).
    if (e->name == "__to_int__") {
        if (e->args.size() != 1)
            compileError(e->line, "trunc() takes exactly one argument");
        auto tv = genExpr(e->args[0].get());
        if (tv.type == PascalType::Integer) return tv;  // already int
        auto* casted = coerce(tv.val, tv.type, PascalType::Integer, e->line);
        return {casted, PascalType::Integer};
    }

    // ── User-defined function call ─────────────────────────────────────────
    auto it = funcTable_.find(e->name);
    if (it == funcTable_.end())
        compileError(e->line, "undeclared function '" + e->name + "'");

    auto& fe = it->second;
    if (fe.returnType == PascalType::Void)
        compileError(e->line, "'" + e->name +
                     "' is a procedure, cannot be used as an expression");
    if (e->args.size() != fe.paramTypes.size())
        compileError(e->line, "wrong number of arguments for '" + e->name + "'");

    std::vector<llvm::Value*> argVals;
    for (size_t i = 0; i < e->args.size(); ++i) {
        auto tv = genExpr(e->args[i].get());
        argVals.push_back(coerce(tv.val, tv.type, fe.paramTypes[i],
                                 e->args[i]->line));
    }

    auto* ret = builder_.CreateCall(fe.fnType, fe.fn, argVals, "call_ret");
    return {ret, fe.returnType};
}
