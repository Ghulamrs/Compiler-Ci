#pragma once

#include "Spelling.h"

#include <functional>
#include <string>
#include <vector>

// **An instruction IR between the walker and the spelling.** The walker's
// instructions are kept in owned form until the function ends - or the text is
// read - rewritten, and only then handed to the real spelling; an Op's Str is a view, so it is copied.
struct IrOp {
    Op::Kind kind = Op::Reg;
    std::string text;
    long long disp = 0;
    bool hasDisp = false;
    unsigned long long uimm = 0;
    bool immNeg = false;
    bool immNumeric = false;

    static IrOp from(const Op &o);
    Op view() const;
    bool same(const IrOp &o) const;
};

// **What one instruction does to the machine**, as far as the passes need to
// know: which registers it reads, which it writes whole, which it writes in
// part - a part write keeps the rest, so it is a use as well - and the flags.

// Registers are canonical: every width of a name maps to the one 64-bit
// register it lives in, because a write to %eax is a write to %rax and a
// read of %al is a read of %rax.

// Bit i of a set is canonical register i: 0 rax, 1 rbx, 2 rcx, 3 rdx, 4 rsi,
// 5 rdi, 6 rbp, 7 rsp, 8-15 r8-r15, 16-31 xmm0-xmm15.
struct IrSem {
    enum Class {
        Unknown,  // a mnemonic not in the table: reads and writes everything
        Move,     // a is read, b is written and not read
        Rmw,      // a is read, b is read and written
        Cmp,      // both read, flags written
        Set,      // a written in part from the flags
        Unary,    // a read and written
        Push, Pop,
        Cqo, Cdq, Cltq,
        Div,      // rax:rdx in and out, a read
        X87,      // only memory and the x87 stack
        Call, Jump, Ret, Leave, Nop,
        Rep,      // rep movsq: rsi, rdi and rcx read, advanced, and fixed
    };
    Class cls = Unknown;
    unsigned use = 0;        // read, at any width, base registers included
    unsigned def = 0;        // written whole, and not read
    unsigned part = 0;       // written in part - also in `use`
    // A read that a rename may not touch: an implicit operand, the shift
    // count, the destination of a read-modify-write.
    unsigned fixed = 0;
    bool flagsUse = false;
    bool flagsDef = false;
    bool memWrite = false;
    // The register a Move or Pop writes whole, or -1; and its width.
    int dstReg = -1;
    int dstWidth = 0;
};

struct IrIns {
    std::string m;
    int operands = 0;
    IrOp a, b;
    // Set by a pass; the run is compacted before it is replayed.
    bool dead = false;
    // **-g's locations and block labels before it**, carried by it: they split nothing, and one whose instruction a
    // pass removes passes to the next instruction kept, or to the chunk's tail.
    std::vector<std::function<void()>> pre;
    // What the instruction does, computed once and kept while it stands:
    // a pass that changes an instruction invalidates it, or refreshes it.
    IrSem sem;
    bool semValid = false;
};

// **A basic block, with what surrounds it in the text.** A chunk starts at a
// label or after a terminator and ends at the next; the events are the spelling
// calls that fell between instructions, replayed where they came. The CFG fields are filled at flush.
struct IrChunk {
    std::vector<std::function<void()>> before;  // before the label
    std::string label;
    bool hasLabel = false;
    std::vector<std::function<void()>> after;   // after the label, before the code
    std::vector<IrIns> ins;
    std::vector<std::function<void()>> tail;   // -g's, after the code: their instructions were removed
    int fall = -1;            // the chunk fallen into, or -1
    int target = -1;          // a jump's chunk, -1 for none, -2 for one not here
    unsigned gen = 0, kill = 0, liveIn = 0, liveOut = 0;
    bool flagsGen = false, flagsKill = false, flagsIn = false, flagsOut = false;
};

// **One of these per code generator, and so per file** - the driver compiles
// files on a thread pool, and nothing here is shared between two of them:
// every table below is a constant, every vector a member.
class Optimizer final : public Spelling {
public:
    Optimizer() = default;

    // Interpose in front of `under`; every call is forwarded there.
    void wrap(Spelling *under, int level) { under_ = under; level_ = level; }
    bool active() const { return under_ != nullptr; }

    // Write out what is buffered - called before the output text is read or cut.
    void flush();

    // How many instructions the passes removed, for anyone measuring.
    unsigned long removed() const { return removed_; }
    // Everything handed to it so far - instructions, labels, -g's marks - for a walker measuring what it wrote.
    std::size_t written() const { return written_; }
    // Whether the function returns a second word in rdx: a ret reads rdx only then.
    void returnUsesRdx(bool yes) { rdxLive_ = yes; }
    // Whether the function returns anything in rax: one that returns a float, a double or nothing does not, and
    // what a comparison left there before its branch is then nobody's to read.
    void returnUsesRax(bool yes) { raxLive_ = yes; }
    // **Locals in registers** (1.30). The walker names every frame slot as the parser laid it out, under rbp; with
    // registers pushed under the saved rbp the slots lie that much lower, and every operand `-k(%rbp)` written while
    // the bias stands is moved down by it - the one place all of them pass. `preserved`: the registers a return
    // must leave as the caller had them, beyond the ABI's own - rsi and rdi where they hold a local.
    void frameBias(int bytes) { bias_ = bytes; }
    void preserved(unsigned mask) { preserved_ = mask; }
    // The registers a call by name neither reads nor keeps: rax, r10 and r11 under Microsoft's ABI, r10 and r11
    // under System V's (where al counts a variadic call's vector registers).
    void callIgnores(unsigned mask) { callIdle_ = mask; }
    void calleeSaves(const std::vector<std::string> &regs) override { interrupt(); under_->calleeSaves(regs); }
    void alignCode(int bytes) override { event([this, bytes]() { under_->alignCode(bytes); }); }
    // The canonical number of a register's name, or -1 (the passes' own numbering: 0 rax, 1 rbx, ...).
    static int canonical(const std::string &name);

    void prologue(int frameSize) override;
    void ins(const std::string &m) override;
    void ins(const std::string &m, const Op &a) override;
    void ins(const std::string &m, const Op &a, const Op &b) override;

    void defLabel(const std::string &l) override;
    void functionBegin(const std::string &name, bool exported) override;
    void functionEnd(const std::string &name) override;
    void fileEntry(int n, const std::string &name) override;
    void location(int file, int line, int column) override;
    void blockLabel(const std::string &l) override;
    void predefine(const std::vector<std::string> &names) override;
    void finishText(std::vector<std::string> &chunks) override;
    void preamble(std::ostream &o) override;
    void postamble(std::ostream &o) override;
    void globl(const std::string &name) override;
    void textSection() override;
    void rodataSection() override;
    void dataSection() override;
    void bssSection() override;
    void objectType(const std::string &name) override;
    void objectSize(const std::string &name, int size) override;
    void align(int n) override;
    void zero(int n) override;
    void dataInt(int size, long long v) override;
    void dataSym(const std::string &sym, long long off) override;
    void dataBytes(const std::string &bytes) override;

private:
    Spelling *under_ = nullptr;
    int level_ = 0;
    // The function so far, as chunks; run_ is the one the passes are working on.
    std::vector<IrChunk> chunks_;
    // Whether the last chunk still takes instructions - false after a terminator.
    bool open_ = false;
    std::vector<IrIns> run_;
    unsigned long removed_ = 0;
    std::size_t written_ = 0;
    // -g's marks since the last instruction, waiting for the next; and those of removed instructions, for the next kept.
    std::vector<std::function<void()>> pending_, carry_;
    void debugMark(std::function<void()> f);
    // An instruction leaving the run hands its marks on; one staying takes those handed to it.
    void dropMarks(IrIns &i) { for (std::function<void()> &f : i.pre) carry_.push_back(std::move(f)); i.pre.clear(); }
    void takeMarks(IrIns &i) {
        if (carry_.empty()) return;
        for (std::function<void()> &f : i.pre) carry_.push_back(std::move(f));
        i.pre.swap(carry_);
        carry_.clear();
    }
    // True after a jmp or a ret with no label since: nothing reaches there.
    bool unreachable_ = false;
    // What is live, and whether the flags are, after the run being optimized.
    unsigned initLive_ = 0;
    bool initFlags_ = false;
    bool rdxLive_ = true;
    bool raxLive_ = true;
    int bias_ = 0;
    unsigned preserved_ = 0;
    unsigned callIdle_ = 0;
    void place(IrOp &o) const { if (bias_ != 0 && o.kind == Op::Mem && o.hasDisp && o.disp < 0 && o.text == "%rbp") o.disp -= bias_; }
    // The semantics, with the function's own facts applied.
    void semantics(IrIns &x) const;

    // Per-run scratch, kept as members so the storage is reused run to run.
    std::vector<unsigned> liveOut_;
    std::vector<unsigned char> flagsLiveOut_;
    std::vector<IrIns> kept_;

    void add(IrIns &&i);
    IrChunk &chunk();
    // A spelling call from inside a function, kept in its place.
    void event(std::function<void()> f);
    // Everything that cannot stay inside a function: writes it all out first.
    void interrupt();
    // Liveness over the chunks' graph, then each chunk optimized with what
    // really follows it, then all of it replayed in order.
    void connect();
    void flow();
    void optimize();
    void replay();

    // The passes. Each works on run_ and marks what it removes dead;
    // compact() drops those, analyse() fills in the semantics and the liveness.
    void analyse();
    void compact();
    void peephole();
    bool dropExtensions();
    bool fuseLeas();
    bool sinkFrameLeas();
    bool pairStack();
    bool pairStackF();
    bool retargetDefs();
    bool renameThroughPair();
    bool foldCompareBranch();
    bool dropDeadDefs();
    bool dropRepeats();
    bool moveSourceReads();
    bool propagateCopies();
    bool dropHalfExtensions();
    bool foldLoads();
    void dropJumpsToNext();
    void shorten();
};
