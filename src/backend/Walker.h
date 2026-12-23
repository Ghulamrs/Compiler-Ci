#pragma once

#include "Backend.h"
#include "Dwarf.h"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

class Source;

class Walker : public CodeGen {
public:
    void visit(const ExprStmt &n) override;
    void visit(const Block &n) override;
    void visit(const If &n) override;
    void visit(const While &n) override;
    void visit(const For &n) override;
    void visit(const DoWhile &n) override;
    void visit(const Switch &n) override;
    void visit(const Case &n) override;
    void visit(const Goto &n) override;
    void visit(const Label &n) override;
    void visit(const Conditional &n) override;
    void visit(const Comma &n) override;
    void visit(const Break &n) override;
    void visit(const Continue &n) override;
    void visit(const AsmStmt &n) override;

    void setLineSource(const Source *s, const std::string &dir) override {
        lines_ = s;
        compDir_ = dir;
    }

    const std::vector<DwarfBlock> &blocks() const { return blocks_; }

protected:

    void markLine(const Stmt &n);

    void markLine(std::size_t pos);
    // Where a function's body opens: the first `{` outside parentheses from pos, which is the line cl names a function's entry by
    // (and cdb's step into stops on); pos itself where there is none before a `;`.
    std::size_t openingBrace(std::size_t pos) const;
    const Source *lineSource() const { return lines_; }
    const std::string &compDir() const { return compDir_; }
    virtual void emitLoc(int file, int line, int column) { (void)file; (void)line; (void)column; }
    // Whether a closing brace has a line of its own - a loop's jump back, a function's
    // epilogue - as cl /Zi gives it. CodeView's line tables only; DWARF's are as they were.
    virtual bool marksClosingBrace() const { return false; }
    // Whether the walk goes through the optimizer (-O1 and above): -g then adds no instruction of its own.
    virtual bool optimizing() const { return false; }
    // 1.30: before the label a loop's branch back goes to - where a backend lines a loop's first instruction up
    virtual void alignLoop() {}
    // after a loop's branch back, before its end label: where a backend lines up what follows the loop, so that
    // the next branch does not share the loop's last block of code
    virtual void alignAfterLoop() {}
    // after a for loop's first clause, before its test: where a backend may write a faster loop of its own over
    // the first turns, leaving the loop as written to do the rest from wherever that one stops
    virtual void loopAhead(const For &n) { (void)n; }
    // at the same place, asked first: whether the backend wrote the whole loop itself, so that none follows
    virtual bool loopInFull(const For &n) { (void)n; return false; }
    void markClosingBrace(const Stmt &body);
    // Whether a loop's branch back has a line of its own (1.24, the full-scale audit's D10): the body's closing
    // brace, or the loop's own line when the body is one statement - so the code after an `if`'s end label that
    // only goes back to the condition is not the `if` body's last line. The C6747's DWARF rows; CodeView has
    // marksClosingBrace.
    virtual bool marksBackEdge() const { return false; }
    void markBackEdge(const Stmt &body, std::size_t loopPos);

    virtual void defineLabel(const std::string &l) = 0;
    // TI's asm statement (1.12): a line of the assembly as the program wrote it. The parser takes it for the C6747
    // alone, whose backend writes it; no other backend is handed one.
    virtual void inlineAsm(const std::string &text) { (void)text; }
    // A lexical block's label under -g (Spelling::blockLabel).
    virtual void defineBlockLabel(const std::string &l) { defineLabel(l); }
    virtual void jump(const std::string &l) = 0;
    virtual void branchIfZero(const std::string &l) = 0;
    virtual void branchIfNotZero(const std::string &l) = 0;

    virtual void caseBranch(long long v, const std::string &l) = 0;

    virtual void genTruth(const Expr &e) = 0;
    virtual std::string label(const char *kind, int id) const = 0;
    virtual std::string userLabel(const std::string &name) const = 0;

    virtual std::size_t emittedSize() = 0;

    void resetBlocks(const std::vector<int> &parents);

    void openBlock(int scope);
    void closeBlock(int scope);

    int nextLabel() { return labels_++; }
    void resetLabels() { labels_ = 0; }
    struct JumpTargets { std::string brk; std::string cont; };
    std::vector<JumpTargets> jumps_;

private:
    int labels_ = 0;
    int switch_ = 0;           // the id of the walk of the switch being written: its case labels' name
    std::string caseLabel(const Case &n) const;
    const Source *lines_ = nullptr;
    std::string compDir_;
    std::vector<DwarfBlock> blocks_;

    std::size_t notCode_ = 0;
    struct Mark { std::size_t size; std::size_t notCode; };
    std::vector<Mark> marks_;
};

// **What a function's body does with each of its locals** (1.30), asked before the function is written: the scalar
// locals whose address is never formed - every mention a read of the whole variable, or the target of an assignment
// or of ++ and -- - are the ones a backend may keep in a register, the most used first. A use inside a loop weighs
// eight times one outside, as cpp11's count does. A slot two different kinds of variable share, an aggregate, an
// array, and anything reached by address stays in memory.
struct LocalUse {
    long weight = 0;
    bool addressed = false;
    int size = 0;
    bool isSigned = false;
    bool floating = false;
    bool pointer = false;
};

// GCC's names for a function that returns twice (setjmp and its kin): what it is called with must not sit below the
// frame, and a local it may roll back stays in memory.
bool returnsTwiceName(const std::string &name);

class LocalScan final : public Visitor {
public:
    explicit LocalScan(const Target &target) : target_(target) {}
    void scan(const Function &fn);

    std::map<int, LocalUse> slots;     // by frame offset
    std::map<std::string, long> globalArrays;   // a global array named, weighted like a use: its address is a constant
    bool hasCall = false;
    bool hasLoop = false;
    bool returnsTwice = false;
    std::size_t maxArgs = 0;           // the most arguments any call passes

    void visit(const Num &) override {}
    void visit(const Var &n) override;
    void visit(const StrLit &) override {}
    void visit(const VaStart &n) override { address(n.list()); }
    void visit(const VaArg &n) override { address(n.list()); }
    void visit(const Assign &n) override;
    void visit(const Unary &n) override;
    void visit(const Postfix &n) override;
    void visit(const Cast &n) override { n.value().accept(*this); }
    void visit(const MemberAccess &n) override { address(n.object()); }
    void visit(const Comma &n) override { n.left().accept(*this); n.right().accept(*this); }
    void visit(const Conditional &n) override { n.cond().accept(*this); n.thenArm().accept(*this); n.elseArm().accept(*this); }
    void visit(const Call &n) override;
    void visit(const Binary &n) override { n.lhs().accept(*this); n.rhs().accept(*this); }
    void visit(const ExprStmt &n) override { n.expr().accept(*this); }
    void visit(const Return &n) override { if (n.hasValue()) n.value().accept(*this); }
    void visit(const Block &n) override { for (const StmtPtr &s : n.body()) s->accept(*this); }
    void visit(const If &n) override { n.cond().accept(*this); n.thenArm().accept(*this); if (n.elseArm()) n.elseArm()->accept(*this); }
    void visit(const While &n) override;
    void visit(const For &n) override;
    void visit(const DoWhile &n) override;
    void visit(const Switch &n) override { n.cond().accept(*this); n.body().accept(*this); }
    void visit(const Case &n) override { n.body().accept(*this); }
    void visit(const Goto &) override {}
    void visit(const Label &n) override { n.body().accept(*this); }
    void visit(const Break &) override {}
    void visit(const Continue &) override {}
    void visit(const AsmStmt &) override {}

private:
    const Target &target_;
    int depth_ = 0;
    int forced_ = 0;        // inside an expression whose address is formed in a way not known: every local in it is addressed
    void note(const Var &v, int times);
    // The expression as genAddr reaches it: a local named there has its address formed.
    void address(const Expr &e);
};
