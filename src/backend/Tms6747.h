#pragma once

// The TMS320C6747 (C674x, C6000 family) VLIW DSP, as a code-generation target: C6000 assembly
// text only (-S), a stack-machine over A4, serial - one instruction per execute packet, no || -
// with every delay slot filled by NOP. Correct, not fast; the ABI as emitted is in VM6747/TMS6747.md, "The c90 backend's header".
// Under -O (1.30) the locals of a word or less live in registers (planRegisters) and `p[i]` is one operand, and that
// text goes through cpp11's scheduler, which packs it in parallel and at -O2 pipelines its counted loops.

#include "Backend.h"
#include "Walker.h"

#include <iosfwd>
#include <map>
#include <set>
#include <sstream>
#include <string>

class Tms6747Target final : public Target {
public:
    int sizeOf(Kind) const override;
    int alignOf(Kind) const override;
    bool plainCharIsSigned() const override { return true; }
    Kind sizeType() const override { return Kind::UInt; }
    Kind wcharType() const override { return Kind::UShort; }   // 16-bit and unsigned: TI, measured
    const char *name() const override { return "tms6747"; }
};

class Tms6747Backend final : public Backend {
public:
    const char *name() const override { return "tms6747"; }
    const Target &target() const override { return target_; }
    const Abi &abi() const override;
    bool emits() const override { return true; }
    const char *const *identityMacros() const override;
    std::unique_ptr<CodeGen> codegen(std::ostream &sink) const override;
    // -g writes cl6x's `.dwpsn` before each statement: the source position vm6747 and sim6747 stop on.
    bool emitsLineTable() const override { return true; }
private:
    Tms6747Target target_;
};

class Tms6747 final : public Walker {
public:
    Tms6747(std::ostream &sink, const Target &target, const Abi &abi)
        : sink_(sink), target_(target), abi_(abi) {}

    using Walker::visit;
    void run(const Program &program) override;
    // -O1 and above: each function's code through cpp11's C6000 scheduler (C6xSched.cpp, compiled in from its folder).
    void setOptimize(int level) override { optimize_ = level; }
    bool absInPlace(const Call &n);
    std::set<std::string> defined_;   // the functions this unit defines
    const std::map<std::string, std::string> *codeSections_ = nullptr;   // #pragma CODE_SECTION (1.29): function -> section
    std::set<std::string> exidxSections_;     // the code sections an unwind entry was written for: .text, .text:fast (1.29)
    void emitLoc(int file, int line, int column) override;

    void visit(const Num &) override;
    void visit(const Var &) override;
    void visit(const Assign &) override;
    void visit(const Unary &) override;
    void visit(const Binary &) override;
    void visit(const Postfix &) override;
    void visit(const Call &) override;
    void visit(const Cast &) override;
    void visit(const StrLit &) override;
    void visit(const VaStart &) override;
    void visit(const VaArg &) override;
    void visit(const MemberAccess &) override;
    void visit(const Switch &) override;
    void visit(const Return &) override;

private:
    std::ostringstream out_;    // the piece being emitted (one function at a time)
    std::string file_;          // the finished pieces, in order
    std::ostream &sink_;
    const Target &target_;
    const Abi &abi_;

    std::string functionName_;
    std::string returnLabel_;
    std::string labelPrefix_;

    // Gathered while the body is emitted, then used to shape the prologue: a
    // function that calls saves B3, and one that loads the callee-saved
    // argument registers (A10/B10/A12/B12, arguments 7-10) saves those too.
    bool hasCall_ = false;
    int stackBytes_ = 0;                      // under the frame's floor: pushes and open call areas, in the body
    void genAlloca(const Call &n);            // B15 -= n rounded to 8; A4 = the block, above what is pushed
    bool usesSavedArgRegs_ = false;
    bool usesSavedPairRegs_ = false;   // A11/B11/A13/B13, written by a 64-bit argument in A10-B12
    std::vector<std::string> savedRegs() const;
    unsigned unwindWord(bool needFrame) const;
    int sretSlot_ = 0;                        // where the caller's A3 is kept
    std::size_t firstStack_ = 0;              // the first parameter passed on the stack
    int vaStart_ = 0;                         // the unnamed arguments, above the caller's B15

    std::size_t emittedSize() override { return static_cast<std::size_t>(out_.tellp()); }
    void defineLabel(const std::string &l) override;
    void inlineAsm(const std::string &text) override;
    void jump(const std::string &l) override;
    void branchIfZero(const std::string &l) override;
    void branchIfNotZero(const std::string &l) override;
    void caseBranch(long long v, const std::string &l) override;
    bool wideSwitch_ = false;      // the switch's value is in A5:A4
    // A5:A4 shifted by a constant, the pair's halves spliced through A3.
    void shiftPairLeft(int count);
    void shiftPairRight(int count, bool sign);
    void genTruth(const Expr &e) override;
    std::string label(const char *kind, int id) const override;
    std::string userLabel(const std::string &name) const override;

    void unsupported(const char *what);
    void movImm(const char *reg, long long value);
    static std::string symName(const std::string &sym);
    void movSym(const char *reg, const std::string &sym);
    void regAdd(const char *base, int off, const char *dst); // dst = base + off
    void call(const std::string &target);     // B3 = return address; B target
    void genArg(const Call &n, std::size_t i);   // argument i -> A4
    void addOffset(int bytes);                // A4 += bytes
    void copyBlock(int size, const char *from, const char *to, int align);
    bool inPair(const Type *t) const;         // a struct of 8 bytes or less: in registers, argument or result
    bool inPairWide(const Type *t) const;     // and one of 5 to 8 takes the pair
    void loadPair(int size, int align);       // A5:A4 = the struct at *A4
    void storePair(int size, int align);      // the struct at *A3 = A5:A4
    void bitFieldUnitAddr(const MemberAccess &m);   // the unit's address -> A4
    void bitFieldExtract(const MemberAccess &m);    // unit in A4 -> the field
    void bitFieldInsert(const MemberAccess &m);     // value in A4 -> unit at *A6
    void spAdjust(int delta);                 // B15 += delta (negative allocates)
    void localAddr(int off, const char *dst); // dst = A15 - off
    void push();                              // push A4
    void pop(const char *reg);                // reg = top; SP += 8
    bool isDouble(const Type *t) const;       // a 64-bit floating type
    bool isWide(const Type *t) const;         // any 64-bit scalar: it rides in A5:A4
    static std::string pairOf(const char *reg);  // "A4" -> "A5:A4"
    void pushValue(const Type *t);            // push the accumulator, 4 or 8 bytes
    void popValue(const Type *t, const char *reg);
    void moveValue(const Type *t, const char *reg);  // accumulator -> reg (pair)
    void fpConst(const Type *t, double v, const char *reg);
    void isZero(const Type *t);               // A4 = (accumulator == 0)
    void fpBinary(const Binary &n, bool dp);  // operands in A5:A4 / A7:A6
    void wideBinary(const Binary &n);         // 64-bit integers, the same places
    void wideCast(const Type *from, const Type *to);
    int stackParamOffset(const std::vector<Param> &ps, std::size_t i);
    int stackArg(const Type *t, int &end);
    std::string stackArgAccess(const Type *t, bool store, const char *reg);
    void genAddr(const Expr &e);              // address of an lvalue -> A4
    void load(const Type *t);                 // [A4] -> A4
    void store(const Type *t, const char *addrReg);  // A4 -> [addrReg]
    void narrowInt(const Type *t);            // truncate A4 to t's width
    void emitGlobal(const Global &g, Segment seg);
    void emitData(const Program &program);
    void emitParams(const Function &fn);
    void emitVariables(const Function &fn);
    void emitScope(const Function &fn, int scope);
    bool declaresAnything(const Function &fn, int scope) const;
    void emitFunction(const Function &fn);
    int optimize_ = 0;
    // -g: every type a variable names, described once at the file's end (emitTypes) for the debugger
    std::vector<const Type *> debugTypes_;
    void noteType(const Type *t);
    void emitTypes();
    // -g (1.24, the full-scale audit's D11): the file-scope and static variables, each a DW_TAG_variable at its symbol
    void emitGlobalVariables(const Program &program);
    // -g (1.24, D10): a loop's branch back carries a line of its own
    bool marksBackEdge() const override { return true; }
    // (optimizing() stays false here: the scheduler turns a loop round itself, and pipelines the one block it makes)

    // **1.30: locals in registers.** A local of a word or less whose address nothing takes lives in a register
    // from the function's first instruction to its last: A10-A13 and B10-B13, which a function must hand back as
    // it got them and which are saved with the frame, and in a function that calls nothing A16-A23 and B16-B23,
    // which cost nothing. The address of a global array a loop names is kept the same way.
    std::map<int, std::string> regOf_;                // a local's frame offset -> its register
    std::map<std::string, std::string> globalReg_;    // a global array -> the register its address is in
    std::set<std::string> varRegs_;                   // every register so used
    bool leafRegs_ = false;                           // A16-B23 among them: right only if the body calls nothing
    void planRegisters(const Function &fn, bool leaf);
    const char *regFor(const Expr &e) const;          // the register of a local so kept, or null
    const char *leafReg(const Expr &e) const;         // the register that already holds e's value, or null
    // 1.31: a local of two words - a double, a long long - lives in an aligned pair of those registers, A11:A10
    bool wideLeaf(const Expr &e) const;               // a 64-bit operand that needs no working out: such a local, a constant
    void wideLeafInto(const Expr &e, const char *reg);   // it into reg and the register above it
    // 1.31, calls: the saved registers no local took hold an operand across a call in the other operand, where it
    // was pushed and popped; and a function that calls keeps the word a callee writes at *B15 in its frame, so no
    // call opens and closes an area of its own unless it passes arguments on the stack.
    std::vector<std::string> heldFree_;               // the registers free to hold an operand, the next one last
    std::set<std::string> heldUsed_;                  // those the body took: saved with the frame
    bool fixedCallArea_ = false;
    // and one of them keeps the return address: `B B3` waited five cycles for B3 to be read back from the frame, and
    // waits one for `MV R, B3`. B3 is still stored in the frame, where the unwinder looks for it.
    std::string returnReg_;
    void planHeld(const Function &fn);
    bool smallConst(const Expr &e, long long &v) const;
    std::string aSide(const char *reg, const char *scratch);   // reg if it is an A register, else a copy in scratch
    bool operandAt(const Expr &pointer, const Type *t, bool store, std::string &operand);
    void loadAt(const Type *t, const std::string &operand);
};
