#pragma once

#include "Backend.h"
#include "Dwarf.h"
#include "Optimizer.h"
#include "Spelling.h"
#include "Walker.h"

#include <iosfwd>
#include <map>
#include <sstream>
#include <string>
#include <vector>

class LinuxX86_64Target final : public Target {
public:
    int sizeOf(Kind) const override;
    int alignOf(Kind) const override;
    bool plainCharIsSigned() const override { return true; }
    Kind sizeType() const override { return Kind::ULong; }
    Kind wcharType() const override { return Kind::Int; }
    const char *name() const override { return "x86_64-linux"; }
};

class X86_64LinuxBackend final : public Backend {
public:
    const char *name() const override { return "x86_64-linux"; }
    const Target &target() const override { return target_; }
    const Abi &abi() const override;
    bool emits() const override { return true; }
    const char *const *identityMacros() const override;
    std::unique_ptr<CodeGen> codegen(std::ostream &sink) const override;
    bool emitsLineTable() const override { return true; }
private:
    LinuxX86_64Target target_;
};

class X86_64Linux : public Walker {
public:
    X86_64Linux(std::ostream &sink, const Target &target, const Abi &abi)
        : sink_(sink), target_(target), abi_(abi) {}

    using Walker::visit;
    void run(const Program &program) override;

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
    void visit(const Return &) override;

protected:

    virtual bool writesDwarf() const { return true; }
    // The debug information -g writes, and the name a source file is given in it.
    virtual void writeDebug(const std::vector<DwarfFunction> &fns,
                            const std::vector<DwarfGlobal> &globals);
    virtual std::string debugFileName(const std::string &name) const { return name; }
    // Whether a frame of a page or more is probed through __chkstk: the COFF and MASM spellings, which Windows runs.
    virtual bool probesStack() const { return false; }

    std::string out_;
    // **Measured without writing the IR out**: the text so far and a count of what the optimizer holds. A flush here
    // cut the function at every line -g marks, and the passes saw a statement at a time (1.63's -g, the same code).
    std::size_t emittedSize() override { return out_.size() + opt_.written(); }
    // **The IR in front of whichever spelling the target chose**, and only
    // when asked: at -O0 the walker speaks to the spelling directly.
    bool optimizing() const override { return a_ == &opt_; }
    void setOptimize(int level) override {
        optLevel_ = level;
        if (level < 1) return;
        opt_.wrap(a_, level);
        a_ = &opt_;
    }
    Spelling *a_ = &gnu_;
    // The program's enums, for a debug writer that names them (CodeView).
    const std::vector<EnumType> *enums_ = nullptr;
    Optimizer opt_;

private:
    std::vector<std::string> chunks_;
    std::vector<DwarfFunction> dwarfFns_;
    std::vector<DwarfGlobal> dwarfGlobals_;
    std::ostream &sink_;
    GnuSpelling gnu_{out_};

    const Target &target_;
    const Abi &abi_;
    int depth_ = 0;
    std::string returnLabel_;
    // **A small leaf walked in place of its call at -O2**: its locals sit below the caller's frame, at inlineBase_
    // further down, its parameters are stored there from the arguments, and its return jumps to a label after it.
    int optLevel_ = 0;
    std::map<std::string, const Function *> bodies_;
    mutable std::map<const Function *, bool> inlinable_;
    int inlineBase_ = 0;
    int inlineAt_ = 0;     // where the caller's frame ends: the leaf's frame starts there
    bool inPlace_ = false;
    // **Locals in registers at -O1 and -O2** (1.30): the most used whole-number and pointer locals whose address is
    // never formed (LocalScan) live in the registers a callee preserves - rbx and r12 to r15, and rsi and rdi where
    // Microsoft's convention preserves them - for the whole function, each holding its variable as the accumulator
    // would: extended to 64 bits as its type says. None in a function that touches volatile storage, takes `...`,
    // calls setjmp or holds an asm line; and none of a leaf's walked in place of its call.
    std::map<int, const char *> regOf_;        // frame offset -> the register
    std::vector<std::string> saved_;           // what the prologue pushes: those, made an even count
    void alignLoop() override;
    void alignAfterLoop() override { alignLoop(); }
    // **Loops that take several elements a turn** (-O2; see loopAhead): what the function's locals are used for
    // (planRegisters' scan), and the loop being written.
    std::map<int, LocalUse> uses_;
    bool planned_ = false;
    struct VecEnv { std::map<int, const Expr *> args; const VecEnv *outer = nullptr; };
    struct VecElem { bool ok = false; std::string array; const Type *elem = nullptr; long long off = 0; };
    struct Vec {
        int iOff = 0, sOff = 0;
        bool reduce = false, hasStore = false, emit = false;
        int kind = 0;                               // 0 four ints, 1 four floats, 2 two doubles
        int depth = 0;
        std::string storeArray;
        long long storeOff = 0;
        int shift = 0;                              // elements ahead of the counter: the second turn of a pair
        std::vector<std::string> arrays;
        std::map<std::string, std::string> base;    // an array's name -> the register its address is in
        std::string idx;
    };
    Vec *vec_ = nullptr;
    void loopAhead(const For &n) override;
    bool loopInFull(const For &n) override;
    bool vecLoop(const For &n, bool write);
    bool stepsByOne(const Expr &step, int offset) const;
    int frameBias_ = 0;                     // what the prologue pushed below rbp: every local's slot is that much lower
    std::map<int, long long> constOf_;      // a counter's slot -> its value in the turn being written (loopInFull)
    bool wholeConst(const Expr &e, long long &v) const;
    bool castConst(const Expr &e, long long &v) const;
    VecElem vecElement(const Expr &e, const VecEnv *env) const;
    bool vecNote(const VecElem &el);
    bool vecInvariant(const Var &var, int d);
    bool vecConstant(const Expr &e, std::string &label16);
    bool vecExpr(const Expr &e, int d, const VecEnv *env);
    void planRegisters(const Function &fn);
    const char *regFor(const Var &v) const;
    std::map<std::string, const char *> globalReg_;   // a global array's address kept in one, loaded by the prologue
    // **`float` and `double` locals in XMM registers at -O1 and -O2** (after 1.30), under the same conditions as the
    // whole-number ones and not under -g (gride-dbg reads the general registers only, so a debugged local stays in
    // its slot). Microsoft's convention preserves xmm6 to xmm15: the prologue saves those used under the pushed
    // registers and says so in the unwind data (Spelling::calleeSaves). System V preserves none: there a function
    // has them (xmm8 to xmm15) only where nothing in it is called - a leaf, or one whose calls are all walked in
    // place or written as instructions; sqrt's rare call to the library has them put in their slots round it.
    struct XmmLocal { const char *reg; bool single; };
    std::map<int, XmmLocal> xmmOf_;            // frame offset -> the register
    std::vector<std::string> savedXmm_;        // those the prologue saves (Microsoft's convention)
    bool fnVolatile_ = false;                  // the function touches volatile storage: no operand read in place
    const char *xmmFor(const Var &v) const;
    bool callsOut(const Function &fn) const;
    void parkXmm(bool store);
    int mathKind(const Call &n) const;
    // **Constants in read-only data**: a float or a double an instruction names (`mulsd k(%rip), %xmm0`), and the
    // 16-byte masks of fabs and of a negation; written once each, after the last function.
    std::map<std::string, std::string> pool_;                      // bytes and alignment -> label
    std::vector<std::pair<std::string, std::string> > poolOrder_;  // label, bytes (the alignment is the size, to 16)
    std::string pooled(const void *bytes, int size);
    std::string pooledScalar(const Type *t, long double v);
    void emitPool();
    struct Leaf {
        bool isImm = false;
        long long imm = 0;
        const char *reg = nullptr;
        bool full = false;
        bool ok(int width) const { return isImm || (reg != nullptr && (full || width == 4)); }
    };
    Leaf leafOf(const Expr &e) const;
    Op leafOp(const Leaf &l, int width) const;
    struct Mode {
        bool ok = false;
        const Expr *baseExpr = nullptr;
        const char *baseReg = nullptr;
        const Var *baseGlobal = nullptr;    // a global array as the base, with indexExpr: see emitMode
        const Expr *indexExpr = nullptr;
        const char *indexReg = nullptr;
        int scale = 1;
        long long disp = 0;
    };
    Mode modeOf(const Expr &lvalue) const;
    Mode modeOfPointer(const Expr &pointer) const;
    std::string emitMode(const Mode &m);
    // **A floating operand an instruction can name**: a local in an XMM register, a constant, a variable in memory,
    // or an lvalue whose address is a mode with at most one part to work out, and that part whole numbers only -
    // so working it out into rax leaves the XMM registers as they are.
    struct FSrc {
        int kind = 0;               // 0 none, 1 register, 2 a label (constant or global), 3 frame slot, 4 a mode
        const char *reg = nullptr;
        std::string label;
        long long disp = 0;
        Mode mode;
        std::string at;
    };
    FSrc floatSource(const Expr &e);
    bool floatConstant(const Expr &e, long double &v) const;
    Op floatOperand(FSrc &s);
    void genFloatCompare(const Binary &n, const Op &x, bool xIsRegister);
    void loadFrom(const Type *t, const Op &at);
    void storeTo(const Type *t, const Op &at);
    void canonicaliseIn(const Type *t, const char *r);
    bool assignInPlace(const Var &v, const char *r, const Expr &value);
    bool inlinable(const Function &fn) const;
    const Function *inlineTarget(const Call &n) const;
    void walkInPlace(const Call &n, const Function &fn);
    // fabs and sqrt of a double as instructions at -O1 and -O2 (the library's own, not one the unit defines).
    bool mathInPlace(const Call &n);
    void emitLoc(int file, int line, int column) override { a_->location(file, line, column); }
    void defineLabel(const std::string &l) override;
    void defineBlockLabel(const std::string &l) override { a_->blockLabel(l); }
    void jump(const std::string &l) override;
    void branchIfZero(const std::string &l) override;
    void branchIfNotZero(const std::string &l) override;
    void caseBranch(long long v, const std::string &l) override;
    std::string labelPrefix_;
    int sretSlot_ = 0;
    int regSave_ = 0;
    int varGp_ = 0, varFp_ = 48, varOverflow_ = 16;

    void emit(const Function &fn);
    // The function's closing brace, the return that is its last statement if one is, and
    // the call that return returns if it returns one: cl gives what follows each the brace's line.
    std::size_t closingBrace_ = 0;
    const Return *finalReturn_ = nullptr;
    const Call *finalCall_ = nullptr;
    void jumpToReturn(const Return &n);
    void finishChunk();
    std::string label(const char *kind, int id) const override;
    std::string userLabel(const std::string &name) const override;
    void emitData(const Program &program);
    void emitGlobal(const Global &g, Segment seg);
    void push();
    void pop(const char *into);
    // `_alloca(n)`: rsp moves down by n rounded to 16, the pushed words with it, and the block sits above them.
    void genAlloca(const Call &n);
    void pushF();
    void popF(const char *into);

    void pushX87();
    void popX87();

    bool isX87(const Type *t) const { return t->isX87(target_); }

    Kind genKind(const Type *t) const;

    void loadX87Const(long double v);
    void x87ToInt(const Type *to);
    void intToX87(const Type *from);
    void genX87Binary(const Binary &n);

    void genAddr(const Expr &e);

    void load(const Type *t);
    void store(const Type *t);
    void storeAt(const Type *t, int offset);
    void bitFieldUnitAddr(const MemberAccess &m);
    void bitFieldExtract(const MemberAccess &m);
    void bitFieldInsert(const MemberAccess &m);

    void copyBlock(int size);
    // The last lane of an aggregate is composed, never approximated: exactly
    // `left` bytes, never one past the object, where a single widened move
    // took the largest power of two and lost a 3-byte struct's third byte.
    void storeTailFromReg(const char *reg64, long long off, const char *base, int left);   // clobbers reg64
    void loadTailToReg(const char *reg64, long long off, const char *base, int left);

    void canonicalise(const Type *t);
    // Whether e calls a function that returns twice (setjmp and its kin); not asked again (false) while
    // clean_ counts operands being generated that were found free of one.
    bool returnsTwice(const Expr &e);
    int clean_ = 0;
    void genFloatBinary(const Binary &n);
    void genConversion(const Type *from, const Type *to);
    void genTruth(const Expr &e) override;

    const char *acc(const Type *t) const;
    const char *rhs(const Type *t) const;

    void unsupported(const char *what);

    void msAggregateToRax(const Type *t, int slot);
    void msCopyToSlot(const Type *t, int slot, const char *from);
    int takeSlot(bool sse, int &ints, int &sses) const;
};

std::vector<bool> classifyEightbytes(const Type *t, const Target &target);
