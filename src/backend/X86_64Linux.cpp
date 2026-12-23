#include "X86_64Linux.h"

#include "../Source.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ostream>
#include <sstream>

int LinuxX86_64Target::sizeOf(Kind k) const {
    switch (k) {
    case Kind::Void:                                   return 1;
    case Kind::Char: case Kind::SChar: case Kind::UChar:   return 1;
    case Kind::Short: case Kind::UShort:                   return 2;
    case Kind::Int: case Kind::UInt:                       return 4;
    case Kind::Long: case Kind::ULong:                     return 8;
    case Kind::LongLong: case Kind::ULongLong:             return 8;
    case Kind::Float:                                      return 4;
    case Kind::Double:                                     return 8;

    case Kind::LongDouble:                                 return 16;
    case Kind::Pointer:                                    return 8;
    default:
        std::fprintf(stderr, "target: no size for this type yet\n");
        std::exit(1);
    }
}

int LinuxX86_64Target::alignOf(Kind k) const { return sizeOf(k); }

static void classifyInto(const Type *t, int base, std::vector<bool> &sse,
                         const Target &target) {
    if (t->isStructOrUnion()) {
        for (const Member &m : t->members()) classifyInto(m.type, base + m.offset, sse, target);
        return;
    }
    if (t->isArray()) {
        int step = t->pointee()->size(target);
        for (long long i = 0; i < t->length(); i++)
            classifyInto(t->pointee(), base + static_cast<int>(i) * step, sse, target);
        return;
    }
    if (t->isFloating()) return;

    int from = base / 8;
    int to = (base + t->size(target) - 1) / 8;
    for (int i = from; i <= to && i < static_cast<int>(sse.size()); i++) sse[i] = false;
}

std::vector<bool> classifyEightbytes(const Type *t, const Target &target) {
    int size = t->size(target);
    std::vector<bool> sse(static_cast<std::size_t>((size + 7) / 8), true);
    classifyInto(t, 0, sse, target);
    return sse;
}

static const char *const kArgRegs[] = { "%rdi", "%rsi", "%rdx", "%rcx", "%r8", "%r9" };
static const char *const kSseRegs[] = { "%xmm0", "%xmm1", "%xmm2", "%xmm3",
                                        "%xmm4", "%xmm5", "%xmm6", "%xmm7" };

static const Abi kSysVAbi = {
    kArgRegs, 6,
    kSseRegs, 8,
    false,
    0,
    16,
    false,
    true,
    "%rdi", "%edi",
    false,
    true,
};

const Abi &X86_64LinuxBackend::abi() const { return kSysVAbi; }

static const char *const kLinuxMacros[] = {
    "__x86_64__=1", "__x86_64=1", "__amd64__=1", "__amd64=1",
    "__linux__=1", "__linux=1", "__unix__=1", "__unix=1",
    "__ELF__=1", "__LP64__=1", "_LP64=1", nullptr,
};
const char *const *X86_64LinuxBackend::identityMacros() const { return kLinuxMacros; }

void X86_64Linux::push() { a_->ins("push", reg("%rax")); depth_++; }
void X86_64Linux::pop(const char *into) { a_->ins("pop", reg(into)); depth_--; }

void X86_64Linux::pushF() {
    a_->ins("sub", immText("8"), reg("%rsp"));
    a_->ins("movsd", reg("%xmm0"), mem("%rsp"));
    depth_++;
}
void X86_64Linux::popF(const char *into) {
    a_->ins("movsd", mem("%rsp"), reg(into));
    a_->ins("add", immText("8"), reg("%rsp"));
    depth_--;
}

void X86_64Linux::pushX87() {
    a_->ins("sub", immText("16"), reg("%rsp"));
    a_->ins("fstpt", mem("%rsp"));
    depth_ += 2;
}
void X86_64Linux::popX87() {
    a_->ins("fldt", mem("%rsp"));
    a_->ins("add", immText("16"), reg("%rsp"));
    depth_ -= 2;
}

Kind X86_64Linux::genKind(const Type *t) const {
    if (t->kind() == Kind::LongDouble && !isX87(t)) return Kind::Double;
    return t->kind();
}

static int alignTo(int n, int a) { return (n + a - 1) / a * a; }

const char *X86_64Linux::acc(const Type *t) const {
    return t->size(target_) == 8 ? "%rax" : "%eax";
}
const char *X86_64Linux::rhs(const Type *t) const {
    return t->size(target_) == 8 ? abi_.scratch : abi_.scratch32;
}

static bool msInRegister(int size) {
    return size == 1 || size == 2 || size == 4 || size == 8;
}

static const char *narrower(const char *reg64, int bytes) {
    static const char *const names[][4] = {
        { "%rax", "%eax", "%ax", "%al" }, { "%rdx", "%edx", "%dx", "%dl" },
        { "%rcx", "%ecx", "%cx", "%cl" }, { "%rsi", "%esi", "%si", "%sil" },
        { "%rdi", "%edi", "%di", "%dil" }, { "%r8", "%r8d", "%r8w", "%r8b" },
        { "%r9", "%r9d", "%r9w", "%r9b" }, { "%r10", "%r10d", "%r10w", "%r10b" },
        { "%r11", "%r11d", "%r11w", "%r11b" }, { "%rbx", "%ebx", "%bx", "%bl" },
        { "%r12", "%r12d", "%r12w", "%r12b" }, { "%r13", "%r13d", "%r13w", "%r13b" },
        { "%r14", "%r14d", "%r14w", "%r14b" }, { "%r15", "%r15d", "%r15w", "%r15b" },
    };
    if (bytes >= 8) return reg64;
    int k = bytes >= 4 ? 1 : bytes >= 2 ? 2 : 3;
    for (const char *const *n : names) if (std::strcmp(reg64, n[0]) == 0) return n[k];
    return names[1][k];   // what every caller other than %rax meant before the table
}

void X86_64Linux::storeTailFromReg(const char *reg64, long long off, const char *base, int left) {
    int done = 0, shifted = 0;
    if (left - done >= 4) { a_->ins("movl", reg(narrower(reg64, 4)), mem(off + done, base)); done += 4; }
    if (left - done >= 2) {
        if (done != shifted) { a_->ins("shr", imm((done - shifted) * 8), reg(reg64)); shifted = done; }
        a_->ins("movw", reg(narrower(reg64, 2)), mem(off + done, base)); done += 2;
    }
    if (left - done >= 1) {
        if (done != shifted) a_->ins("shr", imm((done - shifted) * 8), reg(reg64));
        a_->ins("movb", reg(narrower(reg64, 1)), mem(off + done, base));
    }
}

void X86_64Linux::loadTailToReg(const char *reg64, long long off, const char *base, int left) {
    a_->ins("movzbl", mem(off + left - 1, base), reg(narrower(reg64, 4)));
    for (int i = left - 2; i >= 0; i--) {
        a_->ins("shl", imm(8), reg(reg64));
        a_->ins("orb", mem(off + i, base), reg(narrower(reg64, 1)));
    }
}

void X86_64Linux::msAggregateToRax(const Type *t, int slot) {
    int size = t->size(target_);
    if (msInRegister(size)) {
        if (size == 8)      a_->ins("mov", mem("%rax"), reg("%rax"));
        else if (size == 4) a_->ins("movl", mem("%rax"), reg("%eax"));
        else if (size == 2) a_->ins("movzwl", mem("%rax"), reg("%eax"));
        else                a_->ins("movzbl", mem("%rax"), reg("%eax"));
        return;
    }
    msCopyToSlot(t, slot, "%rax");
    a_->ins("lea", mem(-(slot), "%rbp"), reg("%rax"));
}

void X86_64Linux::msCopyToSlot(const Type *t, int slot, const char *from) {
    int size = t->size(target_);
    int off = 0;
    while (size - off >= 8) {
        a_->ins("mov", mem(off, from), reg("%r11"));
        a_->ins("mov", reg("%r11"), mem((off - slot), "%rbp"));
        off += 8;
    }
    while (size - off >= 4) {
        a_->ins("movl", mem(off, from), reg("%r11d"));
        a_->ins("movl", reg("%r11d"), mem((off - slot), "%rbp"));
        off += 4;
    }
    while (size - off >= 2) {
        a_->ins("movzwl", mem(off, from), reg("%r11d"));
        a_->ins("movw", reg("%r11w"), mem((off - slot), "%rbp"));
        off += 2;
    }
    while (size - off >= 1) {
        a_->ins("movzbl", mem(off, from), reg("%r11d"));
        a_->ins("movb", reg("%r11b"), mem((off - slot), "%rbp"));
        off += 1;
    }
}

void X86_64Linux::unsupported(const char *what) {
    std::fprintf(stderr, "codegen: %s is not supported yet by the %s backend\n",
                 what, target_.name());
    std::exit(1);
}

int X86_64Linux::takeSlot(bool sse, int &ints, int &sses) const {
    int taken = sse ? sses : ints;
    if (abi_.positional) { ints++; sses++; }
    else if (sse)        sses++;
    else                 ints++;
    return taken;
}

void X86_64Linux::canonicalise(const Type *t) {
    int sz = t->size(target_);
    bool sign = t->isSigned(target_);
    if (sz == 1) a_->ins(sign ? "movsbq" : "movzbq", reg("%al"), reg("%rax"));
    else if (sz == 2) a_->ins(sign ? "movswq" : "movzwq", reg("%ax"), reg("%rax"));
    else if (sz == 4) { if (sign) a_->ins("movslq", reg("%eax"), reg("%rax")); else a_->ins("mov", reg("%eax"), reg("%eax")); }
}

void X86_64Linux::genAddr(const Expr &e) {
    if (const Var *v = dynamic_cast<const Var *>(&e)) {
        if (v->isLocal()) { a_->ins("lea", mem(-(v->offset() + inlineBase_), "%rbp"), reg("%rax")); return; }
        const std::map<std::string, const char *>::const_iterator g = inPlace_ ? globalReg_.end() : globalReg_.find(v->name());
        if (g != globalReg_.end()) a_->ins("mov", reg(g->second), reg("%rax"));    // the prologue's lea (planRegisters)
        else                       a_->ins("lea", rip(v->name()), reg("%rax"));
        return;
    }
    if (const Unary *u = dynamic_cast<const Unary *>(&e)) {
        if (u->op() == '*') { u->operand().accept(*this); return; }
    }
    if (const MemberAccess *m = dynamic_cast<const MemberAccess *>(&e)) {
        if (m->isBitField()) {
            std::fprintf(stderr, "codegen: '%s' is a bit-field and has no address\n",
                         m->name().c_str());
            std::exit(1);
        }
        genAddr(m->object());
        if (m->offset() != 0) a_->ins("add", imm(m->offset()), reg("%rax"));
        return;
    }
    if (const StrLit *s = dynamic_cast<const StrLit *>(&e)) {
        a_->ins("lea", rip(s->label()), reg("%rax"));
        return;
    }
    if (const Call *c = dynamic_cast<const Call *>(&e)) {
        if (c->type()->isStructOrUnion()) { c->accept(*this); return; }
    }
    if (const Conditional *q = dynamic_cast<const Conditional *>(&e)) {
        if (q->type()->isStructOrUnion()) { q->accept(*this); return; }
    }
    std::fprintf(stderr, "codegen: this has no address\n");
    std::exit(1);
}

void X86_64Linux::load(const Type *t) {
    if (t->isArray() || t->isStructOrUnion()) return;
    loadFrom(t, mem("%rax"));
}

void X86_64Linux::loadFrom(const Type *t, const Op &at) {
    if (isX87(t))                    { a_->ins("fldt", at); return; }
    if (genKind(t) == Kind::Float)   { a_->ins("movss", at, reg("%xmm0")); return; }
    if (genKind(t) == Kind::Double)  { a_->ins("movsd", at, reg("%xmm0")); return; }

    int sz = t->size(target_);
    bool sign = t->isSigned(target_);
    if (sz == 1)      a_->ins(sign ? "movsbq" : "movzbq", at, reg("%rax"));
    else if (sz == 2) a_->ins(sign ? "movswq" : "movzwq", at, reg("%rax"));
    else if (sz == 4) if (sign) a_->ins("movslq", at, reg("%rax")); else a_->ins("movl", at, reg("%eax"));
    else              a_->ins("movq", at, reg("%rax"));
}

void X86_64Linux::store(const Type *t) { storeTo(t, mem(abi_.scratch)); }

void X86_64Linux::storeTo(const Type *t, const Op &at) {
    if (isX87(t))                   { a_->ins("fstpt", at); return; }
    if (genKind(t) == Kind::Float)  { a_->ins("movss", reg("%xmm0"), at); return; }
    if (genKind(t) == Kind::Double) { a_->ins("movsd", reg("%xmm0"), at); return; }

    switch (t->size(target_)) {
    case 1: a_->ins("movb", reg("%al"), at); return;
    case 2: a_->ins("movw", reg("%ax"), at); return;
    case 4: a_->ins("movl", reg("%eax"), at); return;
    default: a_->ins("movq", reg("%rax"), at); return;
    }
}

// ---- operands that need no code, and addresses as operands (1.30) ------------
// **A leaf**: a constant an instruction can carry, or a local kept in a register - which holds its variable extended
// to 64 bits as its type says. A cast over such a local is the register still wherever the bytes read are the same:
// `full` says all eight are what the expression's own type would extend to, else only its low four are.
X86_64Linux::Leaf X86_64Linux::leafOf(const Expr &e) const {
    Leaf l;
    if (!optimizing() || e.type() == nullptr || e.type()->isFloating()) return l;
    const Expr *x = &e;
    const Type *to = nullptr;
    if (const Cast *c = dynamic_cast<const Cast *>(x)) {
        to = c->type();
        if (to == nullptr || !(to->isInteger() || to->isPointer())) return l;
        x = &c->value();
        if (x->type() == nullptr || x->type()->isFloating()) return l;
    }
    bool minus = false;
    if (const Unary *u = dynamic_cast<const Unary *>(x))
        if (u->op() == '-' && dynamic_cast<const Num *>(&u->operand()) != nullptr && u->type() != nullptr &&
            u->type()->isInteger() && u->type()->isSigned(target_) && u->type()->size(target_) >= 4) {
            minus = true;
            x = &u->operand();
        }
    if (const Num *n = dynamic_cast<const Num *>(x)) {
        const long long v = minus ? -n->value() : n->value();
        if (v < -2147483647LL - 1 || v > 2147483647LL) return l;
        if (to != nullptr && (to->size(target_) < 4 || (v < 0 && !to->isPointer() && !to->isSigned(target_)))) return l;
        if (n->type()->size(target_) < 4 || (v < 0 && !n->type()->isPointer() && !n->type()->isSigned(target_))) return l;
        l.isImm = true;
        l.imm = v;
        l.full = true;
        return l;
    }
    const Var *v = dynamic_cast<const Var *>(x);
    if (v == nullptr) return l;
    if (v->isLocal() && !inPlace_ && !constOf_.empty()) {
        // the counter of a loop written out turn by turn (loopInFull): the turn's number
        const std::map<int, long long>::const_iterator k = constOf_.find(v->offset());
        if (k != constOf_.end()) {
            const long long now = k->second;
            if (to != nullptr && (to->size(target_) < 4 || (now < 0 && !to->isPointer() && !to->isSigned(target_)))) return l;
            l.isImm = true;
            l.imm = now;
            l.full = true;
            return l;
        }
    }
    if (!v->isLocal()) {
        // a global array's address, kept in a register (planRegisters): the array decayed to a pointer
        if (to == nullptr || !to->isPointer() || v->type() == nullptr || !v->type()->isArray()) return l;
        const std::map<std::string, const char *>::const_iterator g = globalReg_.find(v->name());
        if (g == globalReg_.end() || inPlace_) return l;
        l.reg = g->second;
        l.full = true;
        return l;
    }
    const char *r = regFor(*v);
    if (r == nullptr) return l;
    const Type *from = v->type();
    const int fromSize = from->size(target_);
    if (to == nullptr) { l.reg = r; l.full = true; return l; }
    const int toSize = to->size(target_);
    if (toSize < 4) return l;
    const bool fromSigned = !from->isPointer() && from->isSigned(target_);
    const bool toSigned = !to->isPointer() && to->isSigned(target_);
    if (toSize > fromSize)       l.full = toSize == 8 || !(fromSigned && !toSigned);
    else if (toSize == fromSize) l.full = toSize == 8 || fromSigned == toSigned;
    else                         l.full = false;      // 8 bytes read as 4: the low four
    l.reg = r;
    return l;
}

Op X86_64Linux::leafOp(const Leaf &l, int width) const {
    if (l.isImm) return imm(l.imm);
    return reg(narrower(l.reg, width));
}

// **An lvalue as an operand**: `*(p + i * 4)`, `p->m`, `a[i].m` are base, index, scale and displacement where the
// pointer and the index are leaves or one of them is worked out into rax - the form the processor adds for nothing.
X86_64Linux::Mode X86_64Linux::modeOfPointer(const Expr &pointer) const {
    Mode m;
    const Expr *e = &pointer;
    for (;;) {
        const Binary *b = dynamic_cast<const Binary *>(e);
        if (b == nullptr || b->op() != BinOp::Add || b->lhs().type() == nullptr || !b->lhs().type()->isPointer()) break;
        const Leaf whole = leafOf(b->rhs());
        if (whole.isImm) { m.disp += whole.imm; e = &b->lhs(); continue; }
        const Binary *mul = dynamic_cast<const Binary *>(&b->rhs());
        const Num *stride = mul != nullptr && mul->op() == BinOp::Mul ? dynamic_cast<const Num *>(&mul->rhs()) : nullptr;
        if (stride == nullptr || m.indexReg != nullptr || m.indexExpr != nullptr) break;
        const long long s = stride->value();
        // **A constant the index adds is so many strides of displacement** (`a[i + 1]`, `a[k * 16 + j]` in a turn
        // whose k is known): a signed index only, whose sum does not wrap (C90 6.3), seen through its widening.
        const Expr *ix = &mul->lhs();
        long long ahead = 0;
        if (s > 0 && s < 65536) {
            const Expr *in = ix;
            while (const Cast *c = dynamic_cast<const Cast *>(in)) {
                const Type *to = c->type(), *from = c->value().type();
                if (to == nullptr || from == nullptr || !to->isInteger() || !from->isInteger() || !to->isSigned(target_) ||
                    !from->isSigned(target_) || from->size(target_) < 4 || to->size(target_) < from->size(target_))
                    break;
                in = &c->value();
            }
            const Binary *sum = dynamic_cast<const Binary *>(in);
            if (sum != nullptr && (sum->op() == BinOp::Add || sum->op() == BinOp::Sub) && sum->type() != nullptr &&
                sum->type()->isInteger() && sum->type()->isSigned(target_) && sum->type()->size(target_) >= 4) {
                long long c = 0;
                if (wholeConst(sum->rhs(), c)) { ahead = sum->op() == BinOp::Add ? c : -c; ix = &sum->lhs(); }
                else if (sum->op() == BinOp::Add && wholeConst(sum->lhs(), c)) { ahead = c; ix = &sum->rhs(); }
                if (ahead < -1048576 || ahead > 1048576) { ahead = 0; ix = &mul->lhs(); }
            }
        }
        const Leaf x = leafOf(*ix);
        if (x.isImm && s > 0 && s < 65536) { m.disp += (x.imm + ahead) * s; e = &b->lhs(); continue; }
        if (s != 1 && s != 2 && s != 4 && s != 8) break;
        if (x.reg != nullptr && x.full) m.indexReg = x.reg; else m.indexExpr = ix;
        m.disp += ahead * s;
        m.scale = static_cast<int>(s);
        e = &b->lhs();
    }
    const Leaf base = leafOf(*e);
    if (base.reg != nullptr && base.full) m.baseReg = base.reg;
    else {
        // **A local array's base is the frame pointer**: `loc[i]` is `-112(%rbp,%rbx,4)`. The optimizer moves a plain
        // `-k(%rbp)` down by what the prologue pushed (frameBias); an operand with an index it leaves alone, so that
        // one is given here already moved.
        const Expr *a = e;
        while (const Cast *c = dynamic_cast<const Cast *>(a)) {
            if (c->type() == nullptr || !c->type()->isPointer()) break;
            a = &c->value();
        }
        const Var *arr = dynamic_cast<const Var *>(a);
        const bool indexed = m.indexReg != nullptr || m.indexExpr != nullptr;
        const long long at = arr == nullptr ? 0 : m.disp - (arr->offset() + inlineBase_) - (indexed ? frameBias_ : 0);
        if (arr != nullptr && arr->isLocal() && arr->type() != nullptr && arr->type()->isArray() && at < 0 && at >= -2147483647LL) {
            m.baseReg = "%rbp";
            m.disp = at;
        } else if (arr != nullptr && !arr->isLocal() && arr->type() != nullptr && arr->type()->isArray() && m.indexExpr != nullptr) {
            // a global array no register holds, under an index to work out: its address goes into the scratch
            // register once the index is in rax (emitMode) - working the index out may use that register anyway
            m.baseGlobal = arr;
        } else m.baseExpr = e;
    }
    m.ok = m.disp >= -2147483647LL - 1 && m.disp <= 2147483647LL && !(m.baseExpr != nullptr && m.indexExpr != nullptr);
    return m;
}

// A whole-number constant under the conversions written over it, each narrowing or widening it as its type says.
bool X86_64Linux::castConst(const Expr &e, long long &v) const {
    if (const Num *n = dynamic_cast<const Num *>(&e)) {
        if (n->type() == nullptr || !n->type()->isInteger()) return false;
        v = n->value();
        return true;
    }
    const Cast *c = dynamic_cast<const Cast *>(&e);
    if (c == nullptr || c->type() == nullptr || !c->type()->isInteger() || !castConst(c->value(), v)) return false;
    const bool sign = c->type()->isSigned(target_);
    switch (c->type()->size(target_)) {
    case 1: v = sign ? static_cast<long long>(static_cast<signed char>(v)) : static_cast<long long>(static_cast<unsigned char>(v)); break;
    case 2: v = sign ? static_cast<long long>(static_cast<short>(v)) : static_cast<long long>(static_cast<unsigned short>(v)); break;
    case 4: v = sign ? static_cast<long long>(static_cast<int>(v)) : static_cast<long long>(static_cast<unsigned int>(v)); break;
    default: break;
    }
    return true;
}

// A whole-number expression worth a constant here: a leaf that is one, or sums, differences, products and left
// shifts of such in a signed type, the value an int's.
bool X86_64Linux::wholeConst(const Expr &e, long long &v) const {
    const Leaf l = leafOf(e);
    if (l.isImm) { v = l.imm; return true; }
    const Binary *b = dynamic_cast<const Binary *>(&e);
    if (b == nullptr || b->type() == nullptr || !b->type()->isInteger() || !b->type()->isSigned(target_) ||
        b->type()->size(target_) < 4)
        return false;
    if (b->op() != BinOp::Add && b->op() != BinOp::Sub && b->op() != BinOp::Mul && b->op() != BinOp::Shl) return false;
    long long x = 0, y = 0;
    if (!wholeConst(b->lhs(), x) || !wholeConst(b->rhs(), y)) return false;
    switch (b->op()) {
    case BinOp::Add: v = x + y; break;
    case BinOp::Sub: v = x - y; break;
    case BinOp::Mul: v = x * y; break;
    default:
        if (y < 0 || y > 30) return false;
        v = x * (1LL << y);
        break;
    }
    return v >= -2147483647LL - 1 && v <= 2147483647LL;
}

X86_64Linux::Mode X86_64Linux::modeOf(const Expr &lvalue) const {
    if (!optimizing()) return Mode();
    if (const Unary *u = dynamic_cast<const Unary *>(&lvalue)) {
        if (u->op() == '*') return modeOfPointer(u->operand());
        return Mode();
    }
    if (const MemberAccess *a = dynamic_cast<const MemberAccess *>(&lvalue)) {
        if (a->isBitField()) return Mode();
        Mode m = modeOf(a->object());
        m.disp += a->offset();
        if (m.disp < -2147483647LL - 1 || m.disp > 2147483647LL) m.ok = false;
        return m;
    }
    return Mode();
}

// What of the mode needs working out goes into rax; the operand's base (and index and scale) as the spellings read it.
std::string X86_64Linux::emitMode(const Mode &m) {
    if (m.baseGlobal != nullptr) {
        m.indexExpr->accept(*this);
        a_->ins("lea", rip(m.baseGlobal->name()), reg(abi_.scratch));
        return std::string(abi_.scratch) + ",%rax," + std::to_string(m.scale);
    }
    std::string base = m.baseReg != nullptr ? m.baseReg : "%rax";
    if (m.baseExpr != nullptr) m.baseExpr->accept(*this);
    if (m.indexExpr != nullptr) m.indexExpr->accept(*this);
    if (m.indexReg == nullptr && m.indexExpr == nullptr) return base;
    return base + "," + (m.indexReg != nullptr ? m.indexReg : "%rax") + "," + std::to_string(m.scale);
}

// **`v = v op x` on a local in a register is the operation on the register**, where x is a leaf or is worked out
// into the accumulator. The register keeps its variable extended to 64 bits; an operation on its low half clears
// the upper one, which is right for an unsigned 32-bit variable and is put right for the others (canonicaliseIn).
// A signed 32-bit one steps by a constant, and takes and, or, xor and an arithmetic shift right, on all 64 bits:
// those leave it extended, the step because an int that overflows has no defined value (C90 6.3).
bool X86_64Linux::assignInPlace(const Var &v, const char *r, const Expr &value) {
    const Binary *b = dynamic_cast<const Binary *>(&value);
    if (b == nullptr || b->type() == nullptr || v.type() == nullptr) return false;
    const Type *t = v.type();
    const int size = t->size(target_);
    if ((size != 4 && size != 8) || t->isPointer() || b->type()->size(target_) != size ||
        b->type()->isFloating() || b->type()->isPointer() || b->lhs().type() == nullptr ||
        b->lhs().type()->size(target_) != size || b->lhs().type()->isFloating() || b->lhs().type()->isPointer())
        return false;
    const Var *self = dynamic_cast<const Var *>(&b->lhs());
    if (self == nullptr || !self->isLocal() || self->offset() != v.offset() || regFor(*self) != r) return false;
    const bool sign = t->isSigned(target_);
    if (b->type()->isSigned(target_) != sign) return false;
    const char *op = nullptr;
    bool shift = false;
    switch (b->op()) {
    case BinOp::Add: op = "add"; break;
    case BinOp::Sub: op = "sub"; break;
    case BinOp::Mul: op = "imul"; break;
    case BinOp::BitAnd: op = "and"; break;
    case BinOp::BitOr: op = "or"; break;
    case BinOp::BitXor: op = "xor"; break;
    case BinOp::Shl: op = "shl"; shift = true; break;
    case BinOp::Shr: op = sign ? "sar" : "shr"; shift = true; break;
    default: return false;
    }
    const int width = size == 8 ? 8 : 4;
    const Leaf x = leafOf(b->rhs());
    if (shift && !(x.isImm && x.imm >= 0 && x.imm < width * 8)) return false;
    // whether all 64 bits may be worked on, a signed 32-bit variable staying extended
    const bool logical = b->op() == BinOp::BitAnd || b->op() == BinOp::BitOr || b->op() == BinOp::BitXor;
    const bool whole = size == 4 && sign &&
                       (((b->op() == BinOp::Add || b->op() == BinOp::Sub) && (x.isImm || (x.reg != nullptr && x.full))) || (logical && (x.isImm || (x.reg != nullptr && x.full))) ||
                        b->op() == BinOp::Shr);
    const int at = whole ? 8 : width;
    if (x.ok(width) && !(b->op() == BinOp::Mul && x.isImm)) {
        a_->ins(op, shift ? imm(x.imm) : leafOp(x, at), reg(narrower(r, at)));
    } else if (b->op() == BinOp::Mul && x.isImm) {
        return false;
    } else {
        if (shift) return false;
        b->rhs().accept(*this);
        a_->ins(op, reg(narrower("%rax", width)), reg(narrower(r, width)));
    }
    if (!whole) canonicaliseIn(t, r);
    a_->ins("mov", reg(r), reg("%rax"));
    return true;
}

// The register holds its variable as the accumulator would: after an operation on it in place, extended again.
// A 32-bit operation has already cleared the upper half, which is what an unsigned 32-bit variable wants.
void X86_64Linux::canonicaliseIn(const Type *t, const char *r) {
    const int sz = t->size(target_);
    const bool sign = !t->isPointer() && t->isSigned(target_);
    if (sz == 1)      a_->ins(sign ? "movsbq" : "movzbq", reg(narrower(r, 1)), reg(r));
    else if (sz == 2) a_->ins(sign ? "movswq" : "movzwq", reg(narrower(r, 2)), reg(r));
    else if (sz == 4 && sign) a_->ins("movslq", reg(narrower(r, 4)), reg(r));
}

void X86_64Linux::storeAt(const Type *t, int offset) {
    if (isX87(t))                   { a_->ins("fstpt", mem(-(offset), "%rbp")); return; }
    if (genKind(t) == Kind::Float)  { a_->ins("movss", reg("%xmm0"), mem(-(offset), "%rbp")); return; }
    if (genKind(t) == Kind::Double) { a_->ins("movsd", reg("%xmm0"), mem(-(offset), "%rbp")); return; }
    switch (t->size(target_)) {
    case 1: a_->ins("movb", reg("%al"), mem(-(offset), "%rbp")); return;
    case 2: a_->ins("movw", reg("%ax"), mem(-(offset), "%rbp")); return;
    case 4: a_->ins("movl", reg("%eax"), mem(-(offset), "%rbp")); return;
    default: a_->ins("movq", reg("%rax"), mem(-(offset), "%rbp")); return;
    }
}

void X86_64Linux::loadX87Const(long double v) {
    unsigned long long lo = 0;
    unsigned int hi = 0;
    x87Parts(v, &lo, &hi);

    a_->ins("sub", immText("16"), reg("%rsp"));
    a_->ins("movabs", imm(lo), reg("%rax"));
    a_->ins("mov", reg("%rax"), mem("%rsp"));
    a_->ins("movw", imm(hi), mem(8, "%rsp"));
    a_->ins("fldt", mem("%rsp"));
    a_->ins("add", immText("16"), reg("%rsp"));
}

void X86_64Linux::visit(const Num &n) {
    if (!n.type()->isFloating()) {
        a_->ins("mov", imm(n.value()), reg("%rax"));
        return;
    }
    if (isX87(n.type())) { loadX87Const(n.dvalue()); return; }
    if (optimizing()) {
        // from read-only data: one load, and no general register between
        const bool single = genKind(n.type()) == Kind::Float;
        const std::string at = pooledScalar(n.type(), n.dvalue());
        a_->ins(single ? "movss" : "movsd", rip(Str(at)), reg("%xmm0"));
        return;
    }
    if (genKind(n.type()) == Kind::Float) {
        float f = static_cast<float>(n.dvalue());
        unsigned int bits;
        std::memcpy(&bits, &f, 4);
        a_->ins("mov", imm(bits), reg("%eax"));
        a_->ins("movd", reg("%eax"), reg("%xmm0"));
    } else {
        double d = n.dvalue();
        unsigned long long bits;
        std::memcpy(&bits, &d, 8);
        a_->ins("movabs", imm(bits), reg("%rax"));
        a_->ins("movq", reg("%rax"), reg("%xmm0"));
    }
}

void X86_64Linux::visit(const Var &n) {
    if (!constOf_.empty()) {
        const Leaf k = leafOf(n);
        if (k.isImm) { a_->ins("mov", imm(k.imm), reg("%rax")); return; }
    }
    if (const char *r = regFor(n)) { a_->ins("mov", reg(r), reg("%rax")); return; }
    if (const char *x = xmmFor(n)) { a_->ins("movapd", reg(x), reg("%xmm0")); return; }
    genAddr(n);
    load(n.type());
}

// ---- constants in read-only data ---------------------------------------------
std::string X86_64Linux::pooled(const void *bytes, int size) {
    const std::string key(static_cast<const char *>(bytes), static_cast<std::size_t>(size));
    const std::map<std::string, std::string>::const_iterator it = pool_.find(key);
    if (it != pool_.end()) return it->second;
    const std::string name = ".L.k." + std::to_string(poolOrder_.size());
    pool_[key] = name;
    poolOrder_.push_back(std::make_pair(name, key));
    return name;
}

std::string X86_64Linux::pooledScalar(const Type *t, long double v) {
    if (genKind(t) == Kind::Float) {
        const float f = static_cast<float>(v);
        return pooled(&f, 4);
    }
    const double d = static_cast<double>(v);
    return pooled(&d, 8);
}

// Each at a multiple of its own size, the 16-byte ones first; the text section is the one open after it, as it was.
void X86_64Linux::emitPool() {
    if (poolOrder_.empty()) return;
    a_->rodataSection();
    for (int size = 16; size >= 4; size /= 2) {
        bool aligned = false;
        for (const std::pair<std::string, std::string> &k : poolOrder_) {
            if (static_cast<int>(k.second.size()) != size) continue;
            if (!aligned) { a_->align(size); aligned = true; }
            a_->defLabel(k.first);
            for (int at = 0; at < size; at += (size == 4 ? 4 : 8)) {
                if (size == 4) {
                    unsigned int bits;
                    std::memcpy(&bits, k.second.data() + at, 4);
                    a_->dataInt(4, static_cast<long long>(bits));
                } else {
                    long long bits;
                    std::memcpy(&bits, k.second.data() + at, 8);
                    a_->dataInt(8, bits);
                }
            }
        }
    }
    a_->textSection();
    poolOrder_.clear();
    pool_.clear();
}

// ---- floating operands an instruction names ------------------------------------
namespace {

// Whether an expression is whole numbers and addresses only, with no call and nothing assigned: what it costs is
// general registers, and an XMM register holding a value in progress is as it was after it.
class WholeOnly final : public Visitor {
public:
    bool in(const Expr &e) {
        if (e.type() == nullptr || e.type()->isFloating() || e.type()->isStructOrUnion()) return false;
        e.accept(*this);
        return ok_;
    }
    void visit(const Num &) override {}
    void visit(const Var &) override {}
    void visit(const StrLit &) override {}
    void visit(const VaStart &) override { ok_ = false; }
    void visit(const VaArg &) override { ok_ = false; }
    void visit(const Assign &) override { ok_ = false; }
    void visit(const Unary &n) override {
        if (n.op() == '&') { if (dynamic_cast<const Var *>(&n.operand()) == nullptr) ok_ = false; return; }
        if (!in(n.operand())) ok_ = false;
    }
    void visit(const Postfix &) override { ok_ = false; }
    void visit(const Cast &n) override { if (!in(n.value())) ok_ = false; }
    void visit(const MemberAccess &) override { ok_ = false; }
    void visit(const Comma &) override { ok_ = false; }
    void visit(const Conditional &) override { ok_ = false; }
    void visit(const Call &) override { ok_ = false; }
    void visit(const Binary &n) override { if (!in(n.lhs()) || !in(n.rhs())) ok_ = false; }
    void visit(const ExprStmt &) override {}
    void visit(const Return &) override {}
    void visit(const Block &) override {}
    void visit(const If &) override {}
    void visit(const While &) override {}
    void visit(const For &) override {}
    void visit(const DoWhile &) override {}
    void visit(const Switch &) override {}
    void visit(const Case &) override {}
    void visit(const Goto &) override {}
    void visit(const Label &) override {}
    void visit(const Break &) override {}
    void visit(const Continue &) override {}
    void visit(const AsmStmt &) override {}
private:
    bool ok_ = true;
};

}

// **A floating constant as the program wrote it**: a floating number, one with a minus sign, or a whole number
// converted - `s = 0`, `2 * x`, `-1 + y` - which the instruction then reads from read-only data.
bool X86_64Linux::floatConstant(const Expr &e, long double &v) const {
    if (e.type() == nullptr || !e.type()->isFloating() || isX87(e.type())) return false;
    const Expr *x = &e;
    bool minus = false;
    if (const Unary *u = dynamic_cast<const Unary *>(x))
        if (u->op() == '-') { minus = true; x = &u->operand(); }
    if (const Num *n = dynamic_cast<const Num *>(x)) {
        if (n->type() == nullptr || !n->type()->isFloating() || isX87(n->type()) || genKind(n->type()) != genKind(e.type())) return false;
        v = minus ? -n->dvalue() : n->dvalue();
        return true;
    }
    if (minus) return false;
    const Cast *c = dynamic_cast<const Cast *>(x);
    if (c == nullptr) return false;
    x = &c->value();
    if (const Unary *u = dynamic_cast<const Unary *>(x))
        if (u->op() == '-') { minus = true; x = &u->operand(); }
    const Num *n = dynamic_cast<const Num *>(x);
    if (n == nullptr || n->type() == nullptr || !n->type()->isInteger() || c->value().type() == nullptr) return false;
    const Type *from = c->value().type();
    // an int or a wider signed number: what the conversion instruction would be given
    if (!from->isInteger() || !from->isSigned(target_) || from->size(target_) < 4) return false;
    const long long k = minus ? -n->value() : n->value();
    if (k < -2147483647LL || k > 2147483647LL) return false;
    v = static_cast<long double>(k);
    return true;
}

X86_64Linux::FSrc X86_64Linux::floatSource(const Expr &e) {
    FSrc s;
    if (!optimizing() || e.type() == nullptr || !e.type()->isFloating() || isX87(e.type())) return s;
    long double k = 0;
    if (floatConstant(e, k)) {
        s.kind = 2;
        s.label = pooledScalar(e.type(), k);
        return s;
    }
    if (const Var *v = dynamic_cast<const Var *>(&e)) {
        if (const char *x = xmmFor(*v)) { s.kind = 1; s.reg = x; return s; }
        if (fnVolatile_) return s;
        if (v->isLocal()) { s.kind = 3; s.disp = -(v->offset() + inlineBase_); return s; }
        s.kind = 2;
        s.label = v->name();
        return s;
    }
    if (fnVolatile_) return s;
    const Mode m = modeOf(e);
    if (!m.ok) return s;
    if (m.baseExpr != nullptr && !WholeOnly().in(*m.baseExpr)) return s;
    if (m.indexExpr != nullptr && !WholeOnly().in(*m.indexExpr)) return s;
    s.kind = 4;
    s.mode = m;
    return s;
}

// The operand; what of a mode needs working out is worked out here, into rax.
Op X86_64Linux::floatOperand(FSrc &s) {
    switch (s.kind) {
    case 1: return reg(s.reg);
    case 2: return rip(Str(s.label));
    case 3: return mem(s.disp, "%rbp");
    default: break;
    }
    s.at = emitMode(s.mode);
    return s.mode.disp == 0 ? mem(Str(s.at)) : mem(s.mode.disp, Str(s.at));
}

// ---- locals in registers (1.30) ---------------------------------------------
const char *X86_64Linux::regFor(const Var &v) const {
    if (regOf_.empty() || inPlace_ || !v.isLocal()) return nullptr;
    const std::map<int, const char *>::const_iterator it = regOf_.find(v.offset());
    return it == regOf_.end() ? nullptr : it->second;
}

const char *X86_64Linux::xmmFor(const Var &v) const {
    if (xmmOf_.empty() || inPlace_ || !v.isLocal()) return nullptr;
    const std::map<int, XmmLocal>::const_iterator it = xmmOf_.find(v.offset());
    return it == xmmOf_.end() ? nullptr : it->second.reg;
}

// System V keeps no XMM register over a call: the locals in them go to their slots before one and come back after.
void X86_64Linux::parkXmm(bool store) {
    if (abi_.shadowBytes > 0) return;
    for (std::map<int, XmmLocal>::const_iterator it = xmmOf_.begin(); it != xmmOf_.end(); ++it) {
        const char *m = it->second.single ? "movss" : "movsd";
        if (store) a_->ins(m, reg(it->second.reg), mem(-it->first, "%rbp"));
        else       a_->ins(m, mem(-it->first, "%rbp"), reg(it->second.reg));
    }
}

void X86_64Linux::planRegisters(const Function &fn) {
    regOf_.clear();
    globalReg_.clear();
    saved_.clear();
    xmmOf_.clear();
    savedXmm_.clear();
    fnVolatile_ = fn.touchesVolatile();
    uses_.clear();
    planned_ = false;
    if (!optimizing() || fn.touchesVolatile() || fn.isVariadic() || fn.hasAsm() || fn.regSaveSlot() != 0) return;
    LocalScan scan(target_);
    scan.scan(fn);
    if (scan.returnsTwice) return;
    uses_ = scan.slots;
    planned_ = true;
    static const char *const kMs[] = { "%rbx", "%rsi", "%rdi", "%r12", "%r13", "%r14", "%r15" };
    static const char *const kSysV[] = { "%rbx", "%r12", "%r13", "%r14", "%r15" };
    const bool ms = abi_.shadowBytes > 0;
    const char *const *pool = ms ? kMs : kSysV;
    const std::size_t poolSize = ms ? 7 : 5;
    std::vector<std::pair<long, int> > order;      // (-weight, offset)
    for (std::map<int, LocalUse>::const_iterator it = scan.slots.begin(); it != scan.slots.end(); ++it) {
        const LocalUse &u = it->second;
        if (u.addressed || u.floating || u.weight < 3) continue;
        if (u.size != 1 && u.size != 2 && u.size != 4 && u.size != 8) continue;
        order.push_back(std::make_pair(-u.weight, it->first));
    }
    // **A global array named in a loop is a candidate too**: its address is a constant, loaded once by the prologue
    // and then the base of every `a[i]` - cl hoists the same `lea`. Key -1 - its number here.
    std::vector<std::string> globals;
    for (std::map<std::string, long>::const_iterator it = scan.globalArrays.begin(); it != scan.globalArrays.end(); ++it) {
        if (it->second < 8) continue;
        order.push_back(std::make_pair(-it->second, -1 - static_cast<int>(globals.size())));
        globals.push_back(it->first);
    }
    std::sort(order.begin(), order.end());
    // an even count is pushed (Spelling::calleeSaves): one register is left for that where the count would be odd
    std::size_t take = std::min(order.size(), poolSize);
    if (take == poolSize && poolSize % 2 != 0) take--;
    for (std::size_t k = 0; k < take; k++) {
        if (order[k].second < 0) globalReg_[globals[static_cast<std::size_t>(-1 - order[k].second)]] = pool[k];
        else                     regOf_[order[k].second] = pool[k];
        saved_.push_back(pool[k]);
    }
    if (take % 2 != 0) saved_.push_back(pool[take]);

    // `float` and `double` locals, the most used first, in the XMM registers nothing else here writes
    if (lineSource() != nullptr || (!ms && callsOut(fn))) return;
    static const char *const kXmmMs[] = { "%xmm6", "%xmm7", "%xmm8", "%xmm9", "%xmm10", "%xmm11", "%xmm12", "%xmm13" };
    static const char *const kXmmSysV[] = { "%xmm8", "%xmm9", "%xmm10", "%xmm11", "%xmm12", "%xmm13", "%xmm14", "%xmm15" };
    const char *const *xpool = ms ? kXmmMs : kXmmSysV;
    std::vector<std::pair<long, int> > forder;
    for (std::map<int, LocalUse>::const_iterator it = scan.slots.begin(); it != scan.slots.end(); ++it) {
        const LocalUse &u = it->second;
        if (u.addressed || !u.floating || u.weight < 3 || (u.size != 4 && u.size != 8)) continue;
        forder.push_back(std::make_pair(-u.weight, it->first));
    }
    std::sort(forder.begin(), forder.end());
    for (std::size_t k = 0; k < forder.size() && k < 8; k++) {
        XmmLocal x;
        x.reg = xpool[k];
        x.single = scan.slots[forder[k].second].size == 4;
        xmmOf_[forder[k].second] = x;
        if (ms) savedXmm_.push_back(xpool[k]);
    }
}

void X86_64Linux::visit(const StrLit &n) { genAddr(n); }

void X86_64Linux::visit(const MemberAccess &n) {
    if (n.isBitField()) {
        bitFieldUnitAddr(n);
        bitFieldExtract(n);
        return;
    }
    if (optimizing() && !n.type()->isArray() && !n.type()->isStructOrUnion()) {
        const Mode m = modeOf(n);
        if (m.ok) {
            const std::string at = emitMode(m);
            loadFrom(n.type(), (m.disp == 0 ? mem(Str(at)) : mem(m.disp, Str(at))));
            return;
        }
    }
    genAddr(n);
    load(n.type());
}

void X86_64Linux::copyBlock(int size) {
    const char *to = abi_.scratch;
    int off = 0;
    while (size - off >= 8) {
        a_->ins("mov", mem(off, "%rax"), reg("%rcx"));
        a_->ins("mov", reg("%rcx"), mem(off, to));
        off += 8;
    }
    while (size - off >= 4) {
        a_->ins("movl", mem(off, "%rax"), reg("%ecx"));
        a_->ins("movl", reg("%ecx"), mem(off, to));
        off += 4;
    }
    while (size - off >= 2) {
        a_->ins("movw", mem(off, "%rax"), reg("%cx"));
        a_->ins("movw", reg("%cx"), mem(off, to));
        off += 2;
    }
    while (size - off >= 1) {
        a_->ins("movb", mem(off, "%rax"), reg("%cl"));
        a_->ins("movb", reg("%cl"), mem(off, to));
        off += 1;
    }
}

void X86_64Linux::bitFieldUnitAddr(const MemberAccess &m) {
    genAddr(m.object());
    if (m.offset() != 0) a_->ins("add", imm(m.offset()), reg("%rax"));
}

void X86_64Linux::bitFieldExtract(const MemberAccess &m) {
    load(m.type());
    int left = 64 - m.bitOffset() - m.width();
    int right = 64 - m.width();
    if (left > 0) a_->ins("shl", imm(left), reg("%rax"));
    a_->ins(m.type()->isSigned(target_) ? "sar" : "shr", imm(right), reg("%rax"));
}

void X86_64Linux::bitFieldInsert(const MemberAccess &m) {
    unsigned long long ones = (m.width() == 64) ? ~0ULL : ((1ULL << m.width()) - 1);
    unsigned long long mask = ones << m.bitOffset();

    a_->ins("mov", reg("%rax"), reg("%rdx"));
    a_->ins("movabs", imm(ones), reg("%rcx"));
    a_->ins("and", reg("%rcx"), reg("%rdx"));
    if (m.bitOffset() != 0) a_->ins("shl", imm(m.bitOffset()), reg("%rdx"));

    a_->ins("push", reg("%rax"));
    a_->ins("mov", reg(abi_.scratch), reg("%rax"));
    load(m.type());
    a_->ins("movabs", imm(~mask), reg("%rcx"));
    a_->ins("and", reg("%rcx"), reg("%rax"));
    a_->ins("or", reg("%rdx"), reg("%rax"));
    store(m.type());
    a_->ins("pop", reg("%rax"));

    int right = 64 - m.width();
    a_->ins("shl", imm(right), reg("%rax"));
    a_->ins(m.type()->isSigned(target_) ? "sar" : "shr", imm(right), reg("%rax"));
}

void X86_64Linux::visit(const Assign &n) {
    const MemberAccess *bf = dynamic_cast<const MemberAccess *>(&n.target());
    if (bf != nullptr && !bf->isBitField()) bf = nullptr;

    if (const Var *v = dynamic_cast<const Var *>(&n.target()))
        if (const char *r = regFor(*v)) {
            if (assignInPlace(*v, r, n.value())) return;
            const Leaf leaf = leafOf(n.value());
            if (leaf.isImm || (leaf.reg != nullptr && leaf.full)) {
                if (leaf.isImm) a_->ins("mov", imm(leaf.imm), reg(r));
                else if (leaf.reg != r) a_->ins("mov", reg(leaf.reg), reg(r));
                canonicaliseIn(v->type(), r);
                a_->ins("mov", reg(r), reg("%rax"));
                return;
            }
            n.value().accept(*this);
            canonicalise(v->type());
            a_->ins("mov", reg("%rax"), reg(r));
            return;
        }

    // a `float` or `double` local in an XMM register: `v = v op x` is the operation on the register
    if (const Var *v = dynamic_cast<const Var *>(&n.target()))
        if (const char *x = xmmFor(*v)) {
            const Kind kind = genKind(v->type());
            const char *sfx = kind == Kind::Double ? "sd" : "ss";
            const Binary *b = dynamic_cast<const Binary *>(&n.value());
            const char *op = nullptr;
            if (b != nullptr && b->type() != nullptr && genKind(b->type()) == kind && !isX87(b->type()))
                switch (b->op()) {
                case BinOp::Add: op = "add"; break;
                case BinOp::Sub: op = "sub"; break;
                case BinOp::Mul: op = "mul"; break;
                case BinOp::Div: op = "div"; break;
                default: break;
                }
            const Var *self = op != nullptr ? dynamic_cast<const Var *>(&b->lhs()) : nullptr;
            if (self != nullptr && self->isLocal() && self->offset() == v->offset() && xmmFor(*self) == x &&
                b->rhs().type() != nullptr && genKind(b->rhs().type()) == kind) {
                FSrc r = floatSource(b->rhs());
                if (r.kind != 0) {
                    a_->ins(std::string(op) + sfx, floatOperand(r), reg(x));
                } else {
                    b->rhs().accept(*this);
                    a_->ins(std::string(op) + sfx, reg("%xmm0"), reg(x));
                }
                a_->ins("movapd", reg(x), reg("%xmm0"));
                return;
            }
            // a value the move can name - another local, a constant, a variable, an element - goes straight in
            if (genKind(n.value().type()) == kind && !isX87(n.value().type())) {
                FSrc from = floatSource(n.value());
                if (from.kind != 0) {
                    if (from.kind == 1) { if (from.reg != x) a_->ins("movapd", reg(from.reg), reg(x)); }
                    else a_->ins(kind == Kind::Double ? "movsd" : "movss", floatOperand(from), reg(x));
                    a_->ins("movapd", reg(x), reg("%xmm0"));
                    return;
                }
            }
            n.value().accept(*this);
            if (genKind(n.value().type()) != kind || isX87(n.value().type())) genConversion(n.value().type(), v->type());
            a_->ins("movapd", reg("%xmm0"), reg(x));
            return;
        }

    // 1.30: a scalar stored through an address the instruction can name - nothing of it to work out, or one part
    // and the value a constant or a local in a register
    if (optimizing() && !bf && !n.type()->isStructOrUnion() && !n.type()->isArray() && !isX87(n.type())) {
        const Mode m = modeOf(n.target());
        const int parts = (m.baseExpr != nullptr ? 1 : 0) + (m.indexExpr != nullptr ? 1 : 0);
        // (a constant for a char or a short goes by the instruction that carries it, below)
        long long narrow = 0;
        const int size = n.type()->size(target_);
        const bool carried = m.ok && (size == 1 || size == 2) && n.type()->isInteger() && castConst(n.value(), narrow);
        if (m.ok && parts == 0 && !carried) {
            n.value().accept(*this);
            const std::string at = emitMode(m);
            storeTo(n.type(), (m.disp == 0 ? mem(Str(at)) : mem(m.disp, Str(at))));
            if (!n.type()->isFloating()) canonicalise(n.type());
            return;
        }
        // a float stored where one part of the address is worked out, in whole numbers: the value waits in xmm0
        if (m.ok && parts == 1 && n.type()->isFloating() && !fnVolatile_ &&
            WholeOnly().in(m.baseExpr != nullptr ? *m.baseExpr : *m.indexExpr)) {
            n.value().accept(*this);
            const std::string at = emitMode(m);
            storeTo(n.type(), (m.disp == 0 ? mem(Str(at)) : mem(m.disp, Str(at))));
            return;
        }
        Leaf v = n.type()->isFloating() ? Leaf() : leafOf(n.value());
        // a constant stored in a char or a short (`flags[j] = 0`): the instruction carries it, at the element's width
        if (carried) {
            v = Leaf();
            v.isImm = true;
            v.full = true;
            v.imm = size == 1 ? static_cast<long long>(static_cast<signed char>(narrow)) : static_cast<long long>(static_cast<short>(narrow));
        }
        if (m.ok && (v.isImm || (v.reg != nullptr && v.full)) && (size == 1 || size == 2 || size == 4 || size == 8)) {
            const std::string at = emitMode(m);
            static const char *const kMov[] = { "", "movb", "movw", "", "movl", "", "", "", "movq" };
            if (v.isImm) a_->ins(kMov[size], imm(v.imm), (m.disp == 0 ? mem(Str(at)) : mem(m.disp, Str(at))));
            else         a_->ins(kMov[size], reg(narrower(v.reg, size)), (m.disp == 0 ? mem(Str(at)) : mem(m.disp, Str(at))));
            if (v.isImm) a_->ins("mov", imm(v.imm), reg("%rax"));
            else         a_->ins("mov", reg(v.reg), reg("%rax"));
            canonicalise(n.type());
            return;
        }
    }

    n.value().accept(*this);
    bool x87 = isX87(n.type());
    bool inSse = !x87 && n.type()->isFloating();
    if (x87)          pushX87();
    else if (inSse)   pushF();
    else              push();

    if (bf) bitFieldUnitAddr(*bf);
    else    genAddr(n.target());
    a_->ins("mov", reg("%rax"), reg(abi_.scratch));

    if (x87)        popX87();
    else if (inSse) popF("%xmm0");
    else            pop("%rax");

    if (n.type()->isStructOrUnion()) {
        copyBlock(n.type()->size(target_));
        a_->ins("mov", reg(abi_.scratch), reg("%rax"));
        return;
    }
    if (bf) { bitFieldInsert(*bf); return; }

    store(n.type());
    if (!n.type()->isFloating()) canonicalise(n.type());
}

void X86_64Linux::visit(const Postfix &n) {
    if (const Var *v = dynamic_cast<const Var *>(&n.target()))
        if (const char *r = regFor(*v)) {
            // the old value is the result; the register steps in place (see assignInPlace for the widths)
            a_->ins("mov", reg(r), reg("%rax"));
            const Type *t = v->type();
            const int size = t->size(target_);
            const bool sign = !t->isPointer() && t->isSigned(target_);
            if (size == 8 || (size == 4 && sign)) {
                a_->ins(n.increment() ? "add" : "sub", imm(n.step()), reg(r));
            } else {
                a_->ins(n.increment() ? "add" : "sub", imm(n.step()), reg(narrower(r, 4)));
                canonicaliseIn(t, r);
            }
            return;
        }
    if (const Var *v = dynamic_cast<const Var *>(&n.target()))
        if (const char *x = xmmFor(*v)) {
            // the old value is the result; the register steps by one in place
            const bool single = genKind(v->type()) == Kind::Float;
            const std::string one = pooledScalar(v->type(), 1.0L);
            a_->ins("movapd", reg(x), reg("%xmm0"));
            a_->ins(std::string(n.increment() ? "add" : "sub") + (single ? "ss" : "sd"), rip(Str(one)), reg(x));
            return;
        }
    genAddr(n.target());
    push();
    load(n.type());

    if (isX87(n.type())) {
        a_->ins("fld", reg("%st(0)"));
        a_->ins("fld1");

        a_->ins(n.increment() ? "faddp" : "fsubrp", reg("%st"), reg("%st(1)"));
        pop(abi_.scratch);
        store(n.type());
        return;
    }

    if (n.type()->isFloating()) {
        pushF();
        bool single = genKind(n.type()) == Kind::Float;
        if (single) {
            float one = 1.0f;
            unsigned int bits;
            std::memcpy(&bits, &one, sizeof bits);
            a_->ins("mov", imm(bits), reg("%eax"));
            a_->ins("movd", reg("%eax"), reg("%xmm1"));
            a_->ins(n.increment() ? "addss" : "subss", reg("%xmm1"), reg("%xmm0"));
        } else {
            double one = 1.0;
            unsigned long long bits;
            std::memcpy(&bits, &one, sizeof bits);
            a_->ins("movabs", imm(bits), reg("%rax"));
            a_->ins("movq", reg("%rax"), reg("%xmm1"));
            a_->ins(n.increment() ? "addsd" : "subsd", reg("%xmm1"), reg("%xmm0"));
        }
        popF("%xmm1");
        pop(abi_.scratch);
        store(n.type());
        a_->ins("movapd", reg("%xmm1"), reg("%xmm0"));
        return;
    }

    push();
    a_->ins(n.increment() ? "add" : "sub", imm(n.step()), reg("%rax"));
    pop("%rdx");
    pop(abi_.scratch);
    store(n.type());
    a_->ins("mov", reg("%rdx"), reg("%rax"));
}

void X86_64Linux::visit(const Unary &n) {
    if (n.op() == '&') { genAddr(n.operand()); return; }
    if (n.op() == '*') {
        if (optimizing() && !n.type()->isArray() && !n.type()->isStructOrUnion()) {
            const Mode m = modeOfPointer(n.operand());
            if (m.ok) {
                const std::string at = emitMode(m);
                loadFrom(n.type(), (m.disp == 0 ? mem(Str(at)) : mem(m.disp, Str(at))));
                return;
            }
        }
        n.operand().accept(*this);
        load(n.type());
        return;
    }

    n.operand().accept(*this);
    if (n.op() == '-' && isX87(n.type())) {
        a_->ins("fchs");
        return;
    }
    if (n.op() == '!' && isX87(n.operand().type())) {
        a_->ins("fldz");
        a_->ins("fucomip", reg("%st(1)"), reg("%st"));
        a_->ins("fstp", reg("%st(0)"));
        a_->ins("sete", reg("%al"));
        a_->ins("setnp", reg("%cl"));
        a_->ins("and", reg("%cl"), reg("%al"));
        a_->ins("movzbq", reg("%al"), reg("%rax"));
        return;
    }
    if (n.op() == '-' && n.type()->isFloating() && optimizing()) {
        // the sign's bit from read-only data, sixteen bytes of it
        if (genKind(n.type()) == Kind::Double) {
            const unsigned long long sign[2] = { 0x8000000000000000ULL, 0x8000000000000000ULL };
            const std::string at = pooled(sign, 16);
            a_->ins("xorpd", rip(Str(at)), reg("%xmm0"));
        } else {
            const unsigned int sign[4] = { 0x80000000U, 0x80000000U, 0x80000000U, 0x80000000U };
            const std::string at = pooled(sign, 16);
            a_->ins("xorps", rip(Str(at)), reg("%xmm0"));
        }
    } else if (n.op() == '-' && n.type()->isFloating()) {

        if (genKind(n.type()) == Kind::Double) {
            a_->ins("movabs", imm(0x8000000000000000ULL), reg("%rax"));
            a_->ins("movq", reg("%rax"), reg("%xmm1"));
            a_->ins("xorpd", reg("%xmm1"), reg("%xmm0"));
        } else {
            a_->ins("mov", imm(0x80000000U), reg("%eax"));
            a_->ins("movd", reg("%eax"), reg("%xmm1"));
            a_->ins("xorps", reg("%xmm1"), reg("%xmm0"));
        }
    } else if (n.op() == '-') {
        a_->ins("neg", reg(acc(n.type())));
        canonicalise(n.type());
    } else if (n.op() == '!' && n.operand().type()->isFloating()) {
        bool isDouble = genKind(n.operand().type()) == Kind::Double;
        a_->ins("pxor", reg("%xmm1"), reg("%xmm1"));
        a_->ins(isDouble ? "ucomisd" : "ucomiss", reg("%xmm1"), reg("%xmm0"));

        a_->ins("sete", reg("%al"));
        a_->ins("setnp", reg("%cl"));
        a_->ins("and", reg("%cl"), reg("%al"));
        a_->ins("movzbq", reg("%al"), reg("%rax"));
    } else if (n.op() == '!') {
        a_->ins("cmp", immText("0"), reg("%rax"));
        a_->ins("sete", reg("%al"));
        a_->ins("movzbq", reg("%al"), reg("%rax"));
    }
}

void X86_64Linux::x87ToInt(const Type *to) {
    a_->ins("sub", immText("16"), reg("%rsp"));
    a_->ins("fnstcw", mem(12, "%rsp"));
    a_->ins("movzwl", mem(12, "%rsp"), reg("%eax"));
    a_->ins("or", immText("0x0c00"), reg("%eax"));
    a_->ins("mov", reg("%ax"), mem(10, "%rsp"));
    a_->ins("fldcw", mem(10, "%rsp"));
    a_->ins("fistpq", mem("%rsp"));
    a_->ins("fldcw", mem(12, "%rsp"));
    a_->ins("mov", mem("%rsp"), reg("%rax"));
    a_->ins("add", immText("16"), reg("%rsp"));
    canonicalise(to);
}

void X86_64Linux::intToX87(const Type *from) {
    bool wideUnsigned = from->size(target_) == 8 && !from->isSigned(target_);
    a_->ins("sub", immText("16"), reg("%rsp"));
    a_->ins("mov", reg("%rax"), mem("%rsp"));
    a_->ins("fildq", mem("%rsp"));
    if (wideUnsigned) {
        int id = nextLabel();

        a_->ins("cmp", immText("0"), reg("%rax"));
        a_->ins("jns", lbl(label("nofix", id)));
        a_->ins("movabs", imm(0x8000000000000000ULL), reg("%rax"));
        a_->ins("mov", reg("%rax"), mem("%rsp"));
        a_->ins("movw", imm((16383 + 64)), mem(8, "%rsp"));
        a_->ins("fldt", mem("%rsp"));
        a_->ins("faddp", reg("%st"), reg("%st(1)"));
        a_->defLabel(label("nofix", id));
    }
    a_->ins("add", immText("16"), reg("%rsp"));
}

void X86_64Linux::genConversion(const Type *from, const Type *to) {
    if (to->isVoid()) {

        if (isX87(from)) a_->ins("fstp", reg("%st(0)"));
        return;
    }

    bool fromF = from->isFloating(), toF = to->isFloating();

    if (!fromF && !toF) { canonicalise(to); return; }

    if (isX87(to) && !isX87(from)) {
        if (!fromF) { intToX87(from); return; }
        a_->ins("sub", immText("16"), reg("%rsp"));
        if (genKind(from) == Kind::Float) {
            a_->ins("movss", reg("%xmm0"), mem("%rsp"));
            a_->ins("flds", mem("%rsp"));
        } else {
            a_->ins("movsd", reg("%xmm0"), mem("%rsp"));
            a_->ins("fldl", mem("%rsp"));
        }
        a_->ins("add", immText("16"), reg("%rsp"));
        return;
    }
    if (isX87(from) && !isX87(to)) {
        if (!toF) { x87ToInt(to); return; }
        a_->ins("sub", immText("16"), reg("%rsp"));
        if (genKind(to) == Kind::Float) {
            a_->ins("fstps", mem("%rsp"));
            a_->ins("movss", mem("%rsp"), reg("%xmm0"));
        } else {
            a_->ins("fstpl", mem("%rsp"));
            a_->ins("movsd", mem("%rsp"), reg("%xmm0"));
        }
        a_->ins("add", immText("16"), reg("%rsp"));
        return;
    }
    if (isX87(from) && isX87(to)) return;

    if (fromF && toF) {
        if (genKind(from) == genKind(to)) return;
        if (genKind(to) == Kind::Double) a_->ins("cvtss2sd", reg("%xmm0"), reg("%xmm0"));
        else                             a_->ins("cvtsd2ss", reg("%xmm0"), reg("%xmm0"));
        return;
    }

    if (!fromF && toF) {
        const char *op = genKind(to) == Kind::Double ? "cvtsi2sdq" : "cvtsi2ssq";

        if (from->size(target_) == 8 && !from->isSigned(target_)) {
            int id = nextLabel();
            a_->ins("cmp", imm(0), reg("%rax"));
            a_->ins("jns", lbl(label("uns", id)));
            a_->ins("mov", reg("%rax"), reg("%rdx"));
            a_->ins("shr", imm(1), reg("%rdx"));
            a_->ins("and", imm(1), reg("%eax"));
            a_->ins("or", reg("%rax"), reg("%rdx"));
            a_->ins(op, reg("%rdx"), reg("%xmm0"));
            a_->ins(genKind(to) == Kind::Double ? "addsd" : "addss",
                    reg("%xmm0"), reg("%xmm0"));
            a_->ins("jmp", lbl(label("unsend", id)));
            a_->defLabel(label("uns", id));
            a_->ins(op, reg("%rax"), reg("%xmm0"));
            a_->defLabel(label("unsend", id));
            return;
        }
        a_->ins(op, reg("%rax"), reg("%xmm0"));
        return;
    }

    const char *op = genKind(from) == Kind::Double ? "cvttsd2si" : "cvttss2si";
    a_->ins(op, reg("%xmm0"), reg("%rax"));
    canonicalise(to);
}

void X86_64Linux::visit(const Cast &n) {
    long double k = 0;
    if (optimizing() && floatConstant(n, k)) {
        const std::string at = pooledScalar(n.type(), k);
        a_->ins(genKind(n.type()) == Kind::Float ? "movss" : "movsd", rip(Str(at)), reg("%xmm0"));
        return;
    }
    // a float made a double, or a double a float, from where it lies
    if (optimizing() && n.type()->isFloating() && !isX87(n.type()) && n.value().type() != nullptr &&
        n.value().type()->isFloating() && !isX87(n.value().type()) && genKind(n.type()) != genKind(n.value().type())) {
        FSrc from = floatSource(n.value());
        if (from.kind != 0) {
            a_->ins(genKind(n.type()) == Kind::Double ? "cvtss2sd" : "cvtsd2ss", floatOperand(from), reg("%xmm0"));
            return;
        }
    }
    n.value().accept(*this);
    genConversion(n.value().type(), n.type());
}

// **A function that returns twice is called with nothing of the compiler's on the stack.** A binary
// operator evaluates its right operand first and parks it on the stack while the left one is worked out.
// setjmp's second return, from longjmp, restores rsp to where the first left it, but the parked bytes sit
// below the frame, where every call and push made since setjmp's first return has written: in
// `if ((n = setjmp(jb)) == 0) f(7);` the 0 pushed before the call became the 7 pushed for f's argument, or
// the r9 a variadic callee spilled into its home slot, and the comparison sent longjmp's 7 back round
// the loop for ever, at -O0 and, through the CRT's printf, at -O2 too. So an operand that calls such a
// function is evaluated first, when nothing is parked (Binary, genFloatBinary). Every form C90 7.6.2.1
// allows, and the assignment `n = setjmp(jb)` (its value is evaluated before its address, visit(Assign)),
// then calls setjmp with nothing below rsp to lose. The names are GCC's (special_function_p): setjmp,
// sigsetjmp, savectx, vfork and getcontext with one or two underscores in front or none, and the
// UCRT's _setjmpex. A call by pointer is not known for one.
// returnsTwiceName: Walker.cpp, which LocalScan asks too (1.30).

namespace {

// The search, one virtual call a node.
class TwiceFinder final : public Visitor {
public:
    bool in(const Expr &e) { e.accept(*this); return found_; }

    void visit(const Num &) override { found_ = false; }
    void visit(const Var &) override { found_ = false; }
    void visit(const StrLit &) override { found_ = false; }
    void visit(const VaStart &n) override { found_ = in(n.list()); }
    void visit(const VaArg &n) override { found_ = in(n.list()); }
    void visit(const Assign &n) override { found_ = in(n.value()) || in(n.target()); }
    void visit(const Unary &n) override { found_ = in(n.operand()); }
    void visit(const Postfix &n) override { found_ = in(n.target()); }
    void visit(const Cast &n) override { found_ = in(n.value()); }
    void visit(const MemberAccess &n) override { found_ = in(n.object()); }
    void visit(const Comma &n) override { found_ = in(n.left()) || in(n.right()); }
    void visit(const Conditional &n) override {
        found_ = in(n.cond()) || in(n.thenArm()) || in(n.elseArm());
    }
    void visit(const Call &n) override {
        bool yes = n.callee() == nullptr ? returnsTwiceName(n.name()) : in(*n.callee());
        for (std::size_t i = 0; !yes && i < n.args().size(); i++) yes = in(*n.args()[i]);
        found_ = yes;
    }
    void visit(const Binary &n) override { found_ = in(n.lhs()) || in(n.rhs()); }
    // statements are never inside an expression
    void visit(const ExprStmt &) override {}
    void visit(const Return &) override {}
    void visit(const Block &) override {}
    void visit(const If &) override {}
    void visit(const While &) override {}
    void visit(const For &) override {}
    void visit(const DoWhile &) override {}
    void visit(const Switch &) override {}
    void visit(const Case &) override {}
    void visit(const Goto &) override {}
    void visit(const Label &) override {}
    void visit(const Break &) override {}
    void visit(const Continue &) override {}
    void visit(const AsmStmt &) override {}

private:
    bool found_ = false;
};

}

// Not searched inside an operand already found free of one (clean_): every Binary asks about its left
// operand, and a chain `a + b + c + ...` is then walked once, not once a link.
bool X86_64Linux::returnsTwice(const Expr &e) { return clean_ == 0 && TwiceFinder().in(e); }

void X86_64Linux::genX87Binary(const Binary &n) {
    n.lhs().accept(*this);
    pushX87();
    n.rhs().accept(*this);
    a_->ins("fldt", mem("%rsp"));
    a_->ins("add", immText("16"), reg("%rsp"));
    depth_ -= 2;

    switch (n.op()) {
    case BinOp::Add: a_->ins("faddp", reg("%st"), reg("%st(1)")); return;
    case BinOp::Sub: a_->ins("fsubp", reg("%st"), reg("%st(1)")); return;
    case BinOp::Mul: a_->ins("fmulp", reg("%st"), reg("%st(1)")); return;
    case BinOp::Div: a_->ins("fdivp", reg("%st"), reg("%st(1)")); return;
    default: break;
    }

    const char *set = nullptr;
    bool swapped = false;
    switch (n.op()) {
    case BinOp::Eq: case BinOp::Ne: break;
    case BinOp::Lt: set = "seta";  swapped = true; break;
    case BinOp::Le: set = "setae"; swapped = true; break;
    case BinOp::Gt: set = "seta";  break;
    case BinOp::Ge: set = "setae"; break;
    default:
        std::fprintf(stderr, "codegen: that operator has no floating form\n");
        std::exit(1);
    }

    if (swapped) a_->ins("fxch", reg("%st(1)"));
    a_->ins("fucomip", reg("%st(1)"), reg("%st"));
    a_->ins("fstp", reg("%st(0)"));

    if (n.op() == BinOp::Eq) {
        a_->ins("sete", reg("%al"));
        a_->ins("setnp", reg("%cl"));
        a_->ins("and", reg("%cl"), reg("%al"));
    } else if (n.op() == BinOp::Ne) {
        a_->ins("setne", reg("%al"));
        a_->ins("setp", reg("%cl"));
        a_->ins("or", reg("%cl"), reg("%al"));
    } else {
        a_->ins(set, reg("%al"));
    }
    a_->ins("movzbq", reg("%al"), reg("%rax"));
}

void X86_64Linux::genFloatBinary(const Binary &n) {
    const Type *t = n.lhs().type();
    if (isX87(t)) { genX87Binary(n); return; }
    bool isDouble = genKind(t) == Kind::Double;
    const char *sfx = isDouble ? "sd" : "ss";

    // An operand the instruction can name - a local in an XMM register, a constant, a variable, an element - is
    // named by it: the other is worked out into xmm0 and nothing is parked. Where it is the left one of an
    // operation that cannot be turned round, xmm0 moves aside for it.
    const bool arith = n.op() == BinOp::Add || n.op() == BinOp::Sub || n.op() == BinOp::Mul || n.op() == BinOp::Div;
    const bool same = n.rhs().type() != nullptr && genKind(n.rhs().type()) == genKind(t) && !isX87(n.rhs().type());
    const char *const kOps[] = { "add", "sub", "mul", "div" };
    if (optimizing() && same) {
        FSrc right = floatSource(n.rhs());
        if (right.kind != 0) {
            n.lhs().accept(*this);
            if (arith) { a_->ins(std::string(kOps[static_cast<int>(n.op())]) + sfx, floatOperand(right), reg("%xmm0")); return; }
            genFloatCompare(n, floatOperand(right), right.kind == 1);
            return;
        }
        FSrc left = floatSource(n.lhs());
        if (left.kind != 0) {
            n.rhs().accept(*this);
            if (n.op() == BinOp::Add || n.op() == BinOp::Mul) {
                a_->ins(std::string(kOps[static_cast<int>(n.op())]) + sfx, floatOperand(left), reg("%xmm0"));
                return;
            }
            a_->ins("movapd", reg("%xmm0"), reg("%xmm1"));
            if (left.kind == 1) a_->ins("movapd", reg(left.reg), reg("%xmm0"));
            else                a_->ins(isDouble ? "movsd" : "movss", floatOperand(left), reg("%xmm0"));
            if (arith) { a_->ins(std::string(kOps[static_cast<int>(n.op())]) + sfx, reg("%xmm1"), reg("%xmm0")); return; }
            genFloatCompare(n, reg("%xmm1"), true);
            return;
        }
    }

    const bool twice = returnsTwice(n.lhs());
    if (twice && !returnsTwice(n.rhs())) {
        // setjmp's operand first, with nothing parked (returnsTwice)
        n.lhs().accept(*this);
        pushF();
        clean_++;
        n.rhs().accept(*this);
        clean_--;
        a_->ins("movapd", reg("%xmm0"), reg("%xmm1"));
        popF("%xmm0");
    } else {
        n.rhs().accept(*this);
        pushF();
        if (!twice) clean_++;
        n.lhs().accept(*this);
        if (!twice) clean_--;
        popF("%xmm1");
    }

    switch (n.op()) {
    case BinOp::Add: a_->ins(std::string("add") + sfx, reg("%xmm1"), reg("%xmm0")); return;
    case BinOp::Sub: a_->ins(std::string("sub") + sfx, reg("%xmm1"), reg("%xmm0")); return;
    case BinOp::Mul: a_->ins(std::string("mul") + sfx, reg("%xmm1"), reg("%xmm0")); return;
    case BinOp::Div: a_->ins(std::string("div") + sfx, reg("%xmm1"), reg("%xmm0")); return;
    default: break;
    }
    genFloatCompare(n, reg("%xmm1"), true);
}

// The left operand is in xmm0, the right one is x - a register, or memory the comparison reads. `<` and `<=` are
// `>` and `>=` the other way round, whose first operand must be a register: one in memory is loaded into xmm1.
void X86_64Linux::genFloatCompare(const Binary &n, const Op &x, bool xIsRegister) {
    const bool isDouble = genKind(n.lhs().type()) == Kind::Double;
    const char *sfx = isDouble ? "sd" : "ss";
    const char *set = nullptr;
    bool swapped = false;
    switch (n.op()) {
    case BinOp::Eq: case BinOp::Ne: break;
    case BinOp::Lt: set = "seta";  swapped = true; break;
    case BinOp::Le: set = "setae"; swapped = true; break;
    case BinOp::Gt: set = "seta";  break;
    case BinOp::Ge: set = "setae"; break;
    default:
        std::fprintf(stderr, "codegen: that operator has no floating form\n");
        std::exit(1);
    }

    if (swapped && !xIsRegister) {
        a_->ins(isDouble ? "movsd" : "movss", x, reg("%xmm1"));
        a_->ins(std::string("ucomi") + sfx, reg("%xmm0"), reg("%xmm1"));
    } else if (swapped) {
        a_->ins(std::string("ucomi") + sfx, reg("%xmm0"), x);
    } else {
        a_->ins(std::string("ucomi") + sfx, x, reg("%xmm0"));
    }

    if (n.op() == BinOp::Eq) {
        a_->ins("sete", reg("%al"));
        a_->ins("setnp", reg("%cl"));
        a_->ins("and", reg("%cl"), reg("%al"));
    } else if (n.op() == BinOp::Ne) {
        a_->ins("setne", reg("%al"));
        a_->ins("setp", reg("%cl"));
        a_->ins("or", reg("%cl"), reg("%al"));
    } else {
        a_->ins(set, reg("%al"));
    }
    a_->ins("movzbq", reg("%al"), reg("%rax"));
}

void X86_64Linux::visit(const Binary &n) {
    if (!constOf_.empty()) {
        // in a turn of a loop written out, what the counter makes a constant
        long long k = 0;
        if (wholeConst(n, k)) { a_->ins("mov", imm(k), reg("%rax")); return; }
    }
    if (n.op() == BinOp::LAnd || n.op() == BinOp::LOr) {
        int id = nextLabel();
        bool isAnd = n.op() == BinOp::LAnd;
        const char *shortJump = isAnd ? "je" : "jne";

        genTruth(n.lhs());
        a_->ins("cmp", immText("0"), reg("%rax"));
        a_->ins(shortJump, lbl(label("sc", id)));
        genTruth(n.rhs());
        a_->ins("cmp", immText("0"), reg("%rax"));
        a_->ins(shortJump, lbl(label("sc", id)));
        a_->ins("mov", imm((isAnd ? 1 : 0)), reg("%rax"));
        a_->ins("jmp", lbl(label("scend", id)));
        a_->defLabel(label("sc", id));
        a_->ins("mov", imm((isAnd ? 0 : 1)), reg("%rax"));
        a_->defLabel(label("scend", id));
        return;
    }

    if (n.lhs().type()->isFloating()) { genFloatBinary(n); return; }

    // 1.30: a pointer and a scaled index are one `lea`
    if (n.op() == BinOp::Add && optimizing() && n.type() != nullptr && n.type()->isPointer()) {
        const Mode m = modeOfPointer(n);
        if (m.ok && (m.indexReg != nullptr || m.indexExpr != nullptr || (m.baseReg != nullptr && m.disp != 0))) {
            const std::string at = emitMode(m);
            a_->ins("lea", (m.disp == 0 ? mem(Str(at)) : mem(m.disp, Str(at))), reg("%rax"));
            return;
        }
    }

    const Type *t = n.lhs().type();
    const char *a = acc(t);
    const char *d = rhs(t);
    bool sign = t->isSigned(target_);
    bool wide = t->size(target_) == 8;
    const int width = wide ? 8 : 4;

    // 1.30: an operand that is a constant or a local in a register is named by the instruction, and nothing is
    // pushed for it. The other operand goes to the accumulator; where the leaf is the left one of an operation
    // that cannot be turned round, the accumulator moves aside for it.
    const Leaf right = leafOf(n.rhs()), left = leafOf(n.lhs());
    bool direct = false;        // the right operand is `right`, not the scratch register
    if (right.ok(width)) {
        n.lhs().accept(*this);
        direct = true;
    } else if (left.ok(width)) {
        n.rhs().accept(*this);
        a_->ins("mov", reg("%rax"), reg(abi_.scratch));
        if (left.isImm) a_->ins("mov", imm(left.imm), reg("%rax"));
        else            a_->ins("mov", reg(left.reg), reg("%rax"));
    } else {
    const bool twice = returnsTwice(n.lhs());
    if (twice && !returnsTwice(n.rhs())) {
        // setjmp's operand first, with nothing parked (returnsTwice)
        n.lhs().accept(*this);
        push();
        clean_++;
        n.rhs().accept(*this);
        clean_--;
        a_->ins("mov", reg("%rax"), reg(abi_.scratch));
        pop("%rax");
    } else {
        n.rhs().accept(*this);
        push();
        if (!twice) clean_++;
        n.lhs().accept(*this);
        if (!twice) clean_--;
        pop(abi_.scratch);
    }
    }

    // the right operand as the instruction names it
    const Op x = direct ? leafOp(right, width) : reg(d);
    if (direct) {
        const bool shift = n.op() == BinOp::Shl || n.op() == BinOp::Shr;
        if (n.op() == BinOp::Mul && right.isImm && right.imm > 0 && (right.imm & (right.imm - 1)) == 0) {
            int k = 0;
            while ((1LL << k) != right.imm) k++;
            if (k > 0) a_->ins("shl", imm(k), reg(a));
            canonicalise(n.type());
            return;
        }
        if (shift && right.isImm && right.imm >= 0 && right.imm < (wide ? 64 : 32)) {
            if (n.op() == BinOp::Shl) a_->ins("shl", imm(right.imm), reg(a));
            else                      a_->ins(sign ? "sar" : "shr", imm(right.imm), reg(a));
            canonicalise(n.type());
            return;
        }
        // by a power of two: a shift, the dividend made right first where it may be negative (C90 6.3.5: toward
        // zero, as idiv has it) - `(lo + hi) / 2` in a quicksort was a quarter of its time in idiv
        if ((n.op() == BinOp::Div || n.op() == BinOp::Mod) && right.isImm && right.imm > 1 && (right.imm & (right.imm - 1)) == 0) {
            int k = 0;
            while ((1LL << k) != right.imm) k++;
            const char *dx = wide ? "%rdx" : "%edx";
            if (!sign) {
                if (n.op() == BinOp::Div) a_->ins("shr", imm(k), reg(a));
                else                      a_->ins("and", imm(right.imm - 1), reg(a));
                canonicalise(n.type());
                return;
            }
            if (n.op() == BinOp::Div) {
                if (wide) a_->ins("cqo"); else a_->ins("cdq");
                a_->ins("and", imm(right.imm - 1), reg(dx));
                a_->ins("add", reg(dx), reg(a));
                a_->ins("sar", imm(k), reg(a));
                canonicalise(n.type());
                return;
            }
            // the remainder likewise, with the dividend's sign: what the mask leaves of the dividend made right,
            // less what made it right (-5 % 4: -5 + 3 is -2, masked 2, less 3 is -1)
            if (wide) a_->ins("cqo"); else a_->ins("cdq");
            a_->ins("and", imm(right.imm - 1), reg(dx));
            a_->ins("add", reg(dx), reg(a));
            a_->ins("and", imm(right.imm - 1), reg(a));
            a_->ins("sub", reg(dx), reg(a));
            canonicalise(n.type());
            return;
        }
        // a division's and a shift's right operand is a register's: the scratch one, as below
        if (shift || n.op() == BinOp::Div || n.op() == BinOp::Mod) {
            if (right.isImm) a_->ins("mov", imm(right.imm), reg(abi_.scratch));
            else             a_->ins("mov", reg(right.reg), reg(abi_.scratch));
            direct = false;
        }
    }
    const Op y = direct ? x : reg(d);

    switch (n.op()) {
    case BinOp::Add: a_->ins("add", y, reg(a)); canonicalise(n.type()); return;
    case BinOp::Sub: a_->ins("sub", y, reg(a)); canonicalise(n.type()); return;
    case BinOp::Mul: a_->ins("imul", y, reg(a)); canonicalise(n.type()); return;
    case BinOp::BitAnd: a_->ins("and", y, reg(a)); canonicalise(n.type()); return;
    case BinOp::BitOr:  a_->ins("or", y, reg(a)); canonicalise(n.type()); return;
    case BinOp::BitXor: a_->ins("xor", y, reg(a)); canonicalise(n.type()); return;

    case BinOp::Div:
    case BinOp::Mod:
        if (sign) { if (wide) a_->ins("cqo"); else a_->ins("cdq"); }
        else      a_->ins("xor", reg("%edx"), reg("%edx"));
        a_->ins(sign ? "idiv" : "div", reg(d));
        if (n.op() == BinOp::Mod) { if (wide) a_->ins("mov", reg("%rdx"), reg("%rax")); else a_->ins("mov", reg("%edx"), reg("%eax")); }
        canonicalise(n.type());
        return;

    case BinOp::Shl:
    case BinOp::Shr:
        a_->ins("mov", reg(abi_.scratch), reg("%rcx"));
        if (n.op() == BinOp::Shl) a_->ins("shl", reg("%cl"), reg(a));
        else                      a_->ins(sign ? "sar" : "shr", reg("%cl"), reg(a));
        canonicalise(n.type());
        return;

    default:
        break;
    }

    const char *set = nullptr;
    switch (n.op()) {
    case BinOp::Eq: set = "sete";  break;
    case BinOp::Ne: set = "setne"; break;
    case BinOp::Lt: set = sign ? "setl"  : "setb"; break;
    case BinOp::Le: set = sign ? "setle" : "setbe"; break;
    case BinOp::Gt: set = sign ? "setg"  : "seta"; break;
    case BinOp::Ge: set = sign ? "setge" : "setae"; break;
    default:
        std::fprintf(stderr, "codegen: unhandled binary operator\n");
        std::exit(1);
    }
    a_->ins("cmp", y, reg(a));
    a_->ins(set, reg("%al"));
    a_->ins("movzbq", reg("%al"), reg("%rax"));
}

// **`_alloca(n)`, lowered where it stands** (docs\Runtime_Design.md 9.4). The frame is addressed from rbp and the
// epilogue takes rsp back from rbp, so the function's own slots do not move; what is addressed from rsp is what this
// function has pushed below its frame - an expression's values in progress, a call's arguments, padding and shadow
// space - every word of it counted by depth_. rsp moves down by n rounded to 16 (depth_'s parity, which the calls'
// alignment is taken from, stays), the pushed words are copied down with it, and the block is the n bytes above them,
// its top where the frame's floor is. Where frames are probed, the pages are probed first through __chkstk (rax the
// size; only r10, r11 and the flags change), asked for a page more than the block: grt's and the UCRT's touch a page
// at a time and stop short of a last part-page, which a frame leaves to its next call's push but a run of small
// blocks nothing touches would not. So the lowest page touched is below the new rsp, as a frame's next push would be.
void X86_64Linux::genAlloca(const Call &n) {
    n.args()[0]->accept(*this);
    a_->ins("add", imm(15), reg("%rax"));
    a_->ins("and", imm(-16), reg("%rax"));
    if (probesStack()) {
        a_->ins("add", imm(4096), reg("%rax"));
        a_->ins("call", lbl("__chkstk"));
        a_->ins("sub", imm(4096), reg("%rax"));
    }
    const int pushed = 8 * depth_;
    if (pushed > 0) a_->ins("mov", reg("%rsp"), reg("%rcx"));
    a_->ins("sub", reg("%rax"), reg("%rsp"));
    for (int k = 0; k < pushed; k += 8) {
        a_->ins("mov", mem(k, "%rcx"), reg("%rdx"));
        a_->ins("mov", reg("%rdx"), mem(k, "%rsp"));
    }
    a_->ins("lea", mem(pushed, "%rsp"), reg("%rax"));
}

namespace {

// **What a body holds, for the inliner**: how many nodes, every call, and whether anything in it would not survive
// being walked in another function's place - a label (named once a function), varargs, an asm line, a struct
// passed through a call or a conditional, whose temporaries are slots of the frame the parser laid out.
class InlineScan final : public Visitor {
public:
    int nodes = 0;
    bool bad = false;
    int watch = -1;          // a local's slot: `written` says whether anything assigns it or steps it
    bool written = false;
    std::vector<const Call *> calls;
    void scan(const Node &n) { n.accept(*this); }
    void target(const Expr &e) {
        const Var *v = dynamic_cast<const Var *>(&e);
        if (v != nullptr && v->isLocal() && v->offset() == watch) written = true;
    }

    void visit(const Num &) override { nodes++; }
    void visit(const Var &) override { nodes++; }
    void visit(const StrLit &) override { nodes++; }
    void visit(const VaStart &) override { bad = true; }
    void visit(const VaArg &) override { bad = true; }
    void visit(const Assign &n) override { nodes++; target(n.target()); scan(n.target()); scan(n.value()); }
    void visit(const Unary &n) override { nodes++; scan(n.operand()); }
    void visit(const Postfix &n) override { nodes++; target(n.target()); scan(n.target()); }
    void visit(const Cast &n) override { nodes++; scan(n.value()); }
    void visit(const MemberAccess &n) override { nodes++; scan(n.object()); }
    void visit(const Comma &n) override { nodes++; scan(n.left()); scan(n.right()); }
    void visit(const Conditional &n) override {
        nodes++;
        if (n.type()->isStructOrUnion()) bad = true;
        scan(n.cond()); scan(n.thenArm()); scan(n.elseArm());
    }
    void visit(const Call &n) override {
        nodes++;
        calls.push_back(&n);
        if (n.type()->isStructOrUnion() || n.isAlloca()) bad = true;
        if (n.callee() != nullptr) scan(*n.callee());
        for (const ExprPtr &a : n.args()) { if (a->type()->isStructOrUnion()) bad = true; scan(*a); }
    }
    void visit(const Binary &n) override { nodes++; scan(n.lhs()); scan(n.rhs()); }
    void visit(const ExprStmt &n) override { scan(n.expr()); }
    void visit(const Return &n) override { nodes++; if (n.hasValue()) scan(n.value()); }
    void visit(const Block &n) override { for (const StmtPtr &s : n.body()) scan(*s); }
    void visit(const If &n) override { nodes++; scan(n.cond()); scan(n.thenArm()); if (n.elseArm()) scan(*n.elseArm()); }
    void visit(const While &n) override { nodes++; scan(n.cond()); scan(n.body()); }
    void visit(const For &n) override {
        nodes++;
        if (n.init()) scan(*n.init());
        if (n.cond()) scan(*n.cond());
        if (n.step()) scan(*n.step());
        scan(n.body());
    }
    void visit(const DoWhile &n) override { nodes++; scan(n.body()); scan(n.cond()); }
    void visit(const Switch &n) override { nodes++; scan(n.cond()); scan(n.body()); }
    void visit(const Case &n) override { scan(n.body()); }
    void visit(const Goto &) override { bad = true; }
    void visit(const Label &n) override { bad = true; scan(n.body()); }
    void visit(const Break &) override {}
    void visit(const Continue &) override {}
    void visit(const AsmStmt &) override { bad = true; }
};

const int kInlineNodes = 40;

}

// A leaf of at most kInlineNodes nodes, with scalar parameters and result: what a call costs it more than it does.
bool X86_64Linux::inlinable(const Function &fn) const {
    const auto known = inlinable_.find(&fn);
    if (known != inlinable_.end()) return known->second;
    bool ok = !fn.isVariadic() && fn.sretSlot() == 0 && fn.regSaveSlot() == 0 && !fn.callsAlloca() &&
              !fn.hasAsm() && fn.interrupt() == 0 && fn.params().size() <= 6;
    const Type *r = fn.returns();
    if (ok && !r->isVoid() && (r->isStructOrUnion() || isX87(r) || r->isArray())) ok = false;
    for (const Param &p : fn.params())
        if (p.type->isStructOrUnion() || isX87(p.type) || p.type->isArray()) ok = false;
    if (ok) {
        InlineScan s;
        s.scan(fn.body());
        ok = !s.bad && s.calls.empty() && s.nodes <= kInlineNodes;
    }
    inlinable_[&fn] = ok;
    return ok;
}

// The call walked in place: -O2, no -g (an inlined line would be another function's), not inside a body already
// walked in place, and every argument of its parameter's kind and width.
const Function *X86_64Linux::inlineTarget(const Call &n) const {
    if (optLevel_ < 2 || inPlace_ || lineSource() != nullptr || n.callee() != nullptr || n.isAlloca() ||
        n.isVariadic())
        return nullptr;
    const auto it = bodies_.find(n.name());
    if (it == bodies_.end() || !inlinable(*it->second)) return nullptr;
    const Function &fn = *it->second;
    if (n.args().size() != fn.params().size()) return nullptr;
    for (std::size_t i = 0; i < n.args().size(); i++) {
        const Type *a = n.args()[i]->type(), *p = fn.params()[i].type;
        if (a->isStructOrUnion() || isX87(a) || a->isFloating() != p->isFloating() ||
            a->size(target_) != p->size(target_))
            return nullptr;
    }
    return &fn;
}

void X86_64Linux::walkInPlace(const Call &n, const Function &fn) {
    const int base = inlineAt_;
    for (const ExprPtr &arg : n.args()) {
        arg->accept(*this);
        if (arg->type()->isFloating()) pushF(); else push();
    }
    for (std::size_t i = n.args().size(); i-- > 0; ) {
        const Type *t = fn.params()[i].type;
        if (t->isFloating()) popF("%xmm0"); else pop("%rax");
        storeAt(t, base + fn.params()[i].offset);
    }
    const std::string savedReturn = returnLabel_;
    const Return *savedFinal = finalReturn_;
    const Call *savedCall = finalCall_;
    // The body's `return` is its own, a scalar: with the caller's slot left set, a leaf walked inside a function that
    // returns a struct copied a struct from whatever rax held (1.28).
    const int savedSret = sretSlot_;
    sretSlot_ = 0;
    returnLabel_ = label("inline", nextLabel());
    finalReturn_ = nullptr;
    finalCall_ = nullptr;
    inPlace_ = true;
    inlineBase_ = base;
    fn.body().accept(*this);
    // Falling off the end returns what emit()'s does.
    if (fn.returns()->isFloating())  a_->ins("pxor", reg("%xmm0"), reg("%xmm0"));
    else if (!fn.returns()->isVoid()) a_->ins("mov", immText("0"), reg("%rax"));
    a_->defLabel(returnLabel_);
    inPlace_ = false;
    inlineBase_ = 0;
    returnLabel_ = savedReturn;
    finalReturn_ = savedFinal;
    finalCall_ = savedCall;
    sretSlot_ = savedSret;
    if (!n.type()->isVoid() && !n.type()->isFloating()) canonicalise(n.type());
}

// **fabs is one `andpd`, sqrt one `sqrtsd`**, as gcc and cl write them: fabs clears the sign bit, which is all
// the library's does. sqrt keeps C's EDOM - only a NaN result, an argument below zero or a NaN, goes to the
// library's sqrt, which sets errno and answers the same NaN (Vincenty.c, 2026-12-20).
// Which of them a call is: 0 none, 1 abs or labs, 2 fabs, 3 sqrt.
int X86_64Linux::mathKind(const Call &n) const {
    if (!optimizing() || n.callee() != nullptr || n.args().size() != 1) return 0;
    const bool isFabs = n.name() == "fabs", isSqrt = n.name() == "sqrt";
    const bool isAbs = n.name() == "abs" || n.name() == "labs";
    if ((!isFabs && !isSqrt && !isAbs) || bodies_.count(n.name()) != 0) return 0;
    const Type *a = n.args()[0]->type();
    if (isAbs) {
        const int size = a->size(target_);
        if (!a->isInteger() || !a->isSigned(target_) || (size != 4 && size != 8) || n.type()->size(target_) != size)
            return 0;
        return 1;
    }
    if (isX87(a) || isX87(n.type()) || genKind(a) != Kind::Double || genKind(n.type()) != Kind::Double)
        return 0;
    return isFabs ? 2 : 3;
}

// Whether the function calls anything that is a call in the code: not a leaf walked in place, not abs, fabs or
// sqrt, not _alloca where no page is probed. System V's XMM registers hold locals only where it does not.
bool X86_64Linux::callsOut(const Function &fn) const {
    InlineScan s;
    s.scan(fn.body());
    for (const Call *c : s.calls) {
        if (c->isAlloca() && !probesStack()) continue;
        if (mathKind(*c) != 0 || inlineTarget(*c) != nullptr) continue;
        return true;
    }
    return false;
}

bool X86_64Linux::mathInPlace(const Call &n) {
    const int kind = mathKind(n);
    if (kind == 0) return false;
    const bool isFabs = kind == 2;
    // **abs and labs are four instructions, no branch**: the sign spread over a register, xored in and taken off.
    if (kind == 1) {
        const int size = n.args()[0]->type()->size(target_);
        n.args()[0]->accept(*this);
        const char *v = size == 8 ? "%rax" : "%eax", *s = size == 8 ? "%rcx" : "%ecx";
        a_->ins("mov", reg(v), reg(s));
        a_->ins("sar", imm(size * 8 - 1), reg(s));
        a_->ins("xor", reg(s), reg(v));
        a_->ins("sub", reg(s), reg(v));
        canonicalise(n.type());
        return true;
    }
    n.args()[0]->accept(*this);
    if (isFabs) {
        // the mask from read-only data, sixteen bytes of it: andpd reads that many
        const unsigned long long mask[2] = { 0x7fffffffffffffffULL, 0x7fffffffffffffffULL };
        const std::string at = pooled(mask, 16);
        a_->ins("andpd", rip(Str(at)), reg("%xmm0"));
        return true;
    }
    const std::string done = label("sqrt", nextLabel());
    a_->ins("sqrtsd", reg("%xmm0"), reg("%xmm1"));
    a_->ins("ucomisd", reg("%xmm1"), reg("%xmm1"));
    a_->ins("jnp", lbl(done));
    const int shadowSlots = abi_.shadowBytes / 8;
    const int pad = (depth_ + shadowSlots) % 2 != 0 ? 1 : 0;
    const int below = (pad + shadowSlots) * 8;
    if (below > 0) a_->ins("sub", imm(below), reg("%rsp"));
    parkXmm(true);
    a_->ins("mov", imm(0), reg("%rax"));
    a_->ins("call", lbl(n.name()));
    parkXmm(false);
    if (below > 0) a_->ins("add", imm(below), reg("%rsp"));
    a_->ins("movapd", reg("%xmm0"), reg("%xmm1"));
    a_->defLabel(done);
    a_->ins("movapd", reg("%xmm1"), reg("%xmm0"));
    return true;
}

void X86_64Linux::visit(const Call &n) {
    if (n.isAlloca()) { genAlloca(n); return; }
    if (mathInPlace(n)) return;
    if (const Function *body = inlineTarget(n)) { walkInPlace(n, *body); return; }
    std::vector<std::vector<bool> > isSse;
    std::vector<std::vector<int> > slot;
    std::vector<bool> onStack;

    std::vector<bool> padBelow;
    bool byRef = abi_.aggregatesByReference;
    bool sret = n.type()->isStructOrUnion() &&
               (containsX87(n.type(), target_) ||
                (byRef ? !msInRegister(n.type()->size(target_))
                       : n.type()->size(target_) > abi_.structReturnLimit));
    int ints = sret ? 1 : 0, sses = sret && abi_.positional ? 1 : 0;
    int stackSlots = 0;
    for (const ExprPtr &arg : n.args()) {
        const Type *t = arg->type();
        std::vector<bool> lanes;
        bool memory;
        if (byRef && t->isStructOrUnion()) {
            lanes.push_back(false);
            memory = ints + 1 > abi_.intCount;
            if (memory) lanes.clear();
            std::vector<int> regs;
            if (memory) stackSlots += 1;
            else        regs.push_back(takeSlot(false, ints, sses));
            onStack.push_back(memory);
            isSse.push_back(lanes);
            slot.push_back(regs);
            padBelow.push_back(false);
            continue;
        }

        memory = isX87(t) || containsX87(t, target_) ||
                 (t->isStructOrUnion() &&
                  t->size(target_) > abi_.structReturnLimit);
        if (!memory) {
            if (t->isStructOrUnion()) lanes = classifyEightbytes(t, target_);
            else                      lanes.push_back(t->isFloating());
            int wantInt = 0, wantSse = 0;
            for (bool sse : lanes) { if (sse) wantSse++; else wantInt++; }
            memory = ints + wantInt > abi_.intCount ||
                     sses + wantSse > abi_.sseCount;
        }

        std::vector<int> regs;
        bool pad = false;
        if (memory) {
            lanes.clear();
            int size = (t->isStructOrUnion() || isX87(t)) ? t->size(target_) : 8;
            if (t->align(target_) >= 16 && stackSlots % 2 != 0) {
                pad = true;
                stackSlots += 1;
            }
            stackSlots += (size + 7) / 8;
        } else {
            for (bool sse : lanes) regs.push_back(takeSlot(sse, ints, sses));
        }
        onStack.push_back(memory);
        isSse.push_back(lanes);
        slot.push_back(regs);
        padBelow.push_back(pad);
    }

    int shadowSlots = abi_.shadowBytes / 8;

    int padSlots = ((depth_ + stackSlots + shadowSlots) % 2 != 0) ? 1 : 0;
    if (padSlots) { a_->ins("sub", immText("8"), reg("%rsp")); depth_++; }

    for (std::size_t i = n.args().size(); i-- > 0; ) {
        if (!onStack[i]) continue;
        const Type *t = n.args()[i]->type();
        n.args()[i]->accept(*this);
        if (byRef && t->isStructOrUnion()) {
            msAggregateToRax(t, n.argSlot(i));
            push();
            if (padBelow[i]) { a_->ins("sub", immText("8"), reg("%rsp")); depth_++; }
            continue;
        }
        if (!t->isStructOrUnion()) {
            if (isX87(t))             pushX87();
            else if (t->isFloating()) pushF();
            else                      push();
            if (padBelow[i]) { a_->ins("sub", immText("8"), reg("%rsp")); depth_++; }
            continue;
        }
        int size = t->size(target_);
        int slots = (size + 7) / 8;
        a_->ins("mov", reg("%rax"), reg("%rcx"));
        for (int k = slots; k-- > 0; ) {
            int off = k * 8;
            int left = size - off;
            if (left >= 8) a_->ins("mov", mem(off, "%rcx"), reg("%rax"));
            else           loadTailToReg("%rax", off, "%rcx", left);
            push();
        }
        if (padBelow[i]) { a_->ins("sub", immText("8"), reg("%rsp")); depth_++; }
    }

    if (n.callee() != nullptr) {
        n.callee()->accept(*this);
        push();
    }

    for (const ExprPtr &arg : n.args()) {
        if (onStack[&arg - &n.args()[0]]) continue;
        arg->accept(*this);
        if (arg->type()->isFloating()) pushF(); else push();
    }
    for (std::size_t i = n.args().size(); i-- > 0; ) {
        if (onStack[i]) continue;
        const Type *t = n.args()[i]->type();
        if (!t->isStructOrUnion()) {
            if (isSse[i][0]) {

                if (abi_.positional && n.isVariadic() &&
                    static_cast<int>(i) >= n.namedArgs())
                    a_->ins("mov", mem("%rsp"), reg(abi_.intRegs[slot[i][0]]));
                popF(abi_.sseRegs[slot[i][0]]);
            } else {
                pop(abi_.intRegs[slot[i][0]]);
            }
            continue;
        }
        pop("%rax");
        if (byRef) {
            msAggregateToRax(t, n.argSlot(i));
            a_->ins("mov", reg("%rax"), reg(abi_.intRegs[slot[i][0]]));
            continue;
        }
        int size = t->size(target_);
        for (std::size_t k = 0; k < isSse[i].size(); k++) {
            int off = static_cast<int>(k) * 8;
            int left = size - off;
            if (isSse[i][k]) {
                a_->ins(left >= 8 ? "movsd" : "movss", mem(off, "%rax"), reg(abi_.sseRegs[slot[i][k]]));
            } else if (left >= 8) {
                a_->ins("mov", mem(off, "%rax"), reg(abi_.intRegs[slot[i][k]]));
            } else {

                loadTailToReg("%r11", off, "%rax", left);
                a_->ins("mov", reg("%r11"), reg(abi_.intRegs[slot[i][k]]));
            }
        }
    }

    if (n.callee() != nullptr) pop("%r11");

    if (sret) a_->ins("lea", mem((-n.resultSlot()), "%rbp"), reg(abi_.intRegs[0]));

    // al says how many vector registers a variadic call uses - System V's rule. Microsoft's ABI has none such: the
    // instruction is left out there in a function that is optimised, and stays as it always was at -O0.
    if (abi_.variadicSseCountInAl || !optimizing())
        a_->ins("mov", imm(((n.isVariadic() && abi_.variadicSseCountInAl) ? sses : 0)), reg("%rax"));

    if (shadowSlots > 0) {
        a_->ins("sub", imm(abi_.shadowBytes), reg("%rsp"));
        depth_ += shadowSlots;
    }

    if (n.callee() != nullptr) a_->ins("call", ind("%r11"));
    else                       a_->ins("call", lbl(n.name()));
    if (&n == finalCall_) markLine(closingBrace_);

    int unwind = stackSlots + padSlots + shadowSlots;
    if (unwind > 0) {
        a_->ins("add", imm(unwind * 8), reg("%rsp"));
        depth_ -= unwind;
    }

    if (sret) {
        a_->ins("lea", mem((-n.resultSlot()), "%rbp"), reg("%rax"));
        return;
    }

    if (byRef && n.type()->isStructOrUnion()) {
        int size = n.type()->size(target_);
        int to = -n.resultSlot();
        if (size == 8)      a_->ins("mov", reg("%rax"), mem(to, "%rbp"));
        else if (size == 4) a_->ins("movl", reg("%eax"), mem(to, "%rbp"));
        else if (size == 2) a_->ins("movw", reg("%ax"), mem(to, "%rbp"));
        else                a_->ins("movb", reg("%al"), mem(to, "%rbp"));
        a_->ins("lea", mem(to, "%rbp"), reg("%rax"));
        return;
    }

    if (n.type()->isStructOrUnion()) {
        std::vector<bool> lanes = classifyEightbytes(n.type(), target_);
        int size = n.type()->size(target_);
        int base = n.resultSlot();
        const char *ret[2] = { "%rax", "%rdx" };
        const char *sret[2] = { "%xmm0", "%xmm1" };
        int nextInt = 0, nextSse = 0;
        for (std::size_t k = 0; k < lanes.size(); k++) {
            int off = static_cast<int>(k) * 8 - base;
            int left = size - static_cast<int>(k) * 8;
            if (lanes[k]) {
                a_->ins(left >= 8 ? "movsd" : "movss", reg(sret[nextSse++]), mem(off, "%rbp"));
            } else {
                const char *r = ret[nextInt++];
                if (left >= 8) a_->ins("mov", reg(r), mem(off, "%rbp"));
                else           storeTailFromReg(r, off, "%rbp", left);
            }
        }
        a_->ins("lea", mem((-base), "%rbp"), reg("%rax"));
        return;
    }

    if (!n.type()->isVoid() && !n.type()->isFloating()) canonicalise(n.type());
}

void X86_64Linux::genTruth(const Expr &e) {
    e.accept(*this);
    if (isX87(e.type())) {
        a_->ins("fldz");
        a_->ins("fucomip", reg("%st(1)"), reg("%st"));
        a_->ins("fstp", reg("%st(0)"));
        a_->ins("setne", reg("%al"));
        a_->ins("setp", reg("%cl"));
        a_->ins("or", reg("%cl"), reg("%al"));
        a_->ins("movzbq", reg("%al"), reg("%rax"));
        return;
    }
    if (!e.type()->isFloating()) return;
    bool isDouble = genKind(e.type()) == Kind::Double;
    a_->ins("pxor", reg("%xmm1"), reg("%xmm1"));
    a_->ins(isDouble ? "ucomisd" : "ucomiss", reg("%xmm1"), reg("%xmm0"));

    a_->ins("setne", reg("%al"));
    a_->ins("setp", reg("%cl"));
    a_->ins("or", reg("%cl"), reg("%al"));
    a_->ins("movzbq", reg("%al"), reg("%rax"));
}

void X86_64Linux::visit(const VaArg &n) {
    n.list().accept(*this);
    const Type *t = n.type();

    if (abi_.positional) {
        a_->ins("mov", mem("%rax"), reg("%rcx"));
        a_->ins("lea", mem(8, "%rcx"), reg("%rdx"));
        a_->ins("mov", reg("%rdx"), mem("%rax"));
        a_->ins("mov", reg("%rcx"), reg("%rax"));
        // A structure of 1, 2, 4 or 8 bytes is its slot; any other came as the address of the caller's copy
        // (msAggregateToRax, the Microsoft ABI), and a structure's value is its address here.
        if (t->isStructOrUnion() && !msInRegister(t->size(target_))) a_->ins("mov", mem("%rax"), reg("%rax"));
        load(t);
        return;
    }

    if (isX87(t)) {
        a_->ins("mov", mem(8, "%rax"), reg("%rdx"));
        a_->ins("add", immText("15"), reg("%rdx"));
        a_->ins("and", immText("-16"), reg("%rdx"));
        a_->ins("lea", mem(16, "%rdx"), reg("%rcx"));
        a_->ins("mov", reg("%rcx"), mem(8, "%rax"));
        a_->ins("mov", reg("%rdx"), reg("%rax"));
        load(t);
        return;
    }

    bool sse = t->isFloating();
    int id = nextLabel();
    std::string onStack = label("va.stack", id);
    std::string done = label("va.done", id);

    a_->ins("movl", (sse ? mem(4, "%rax") : mem("%rax")), reg("%ecx"));
    a_->ins("cmpl", imm((sse ? 176 : 48)), reg("%ecx"));
    a_->ins("jae", lbl(onStack));

    a_->ins("mov", mem(16, "%rax"), reg("%rdx"));
    a_->ins("add", reg("%rcx"), reg("%rdx"));
    a_->ins("addl", imm((sse ? 16 : 8)), reg("%ecx"));
    a_->ins("movl", reg("%ecx"), (sse ? mem(4, "%rax") : mem("%rax")));
    a_->ins("jmp", lbl(done));

    a_->defLabel(onStack);
    a_->ins("mov", mem(8, "%rax"), reg("%rdx"));
    a_->ins("lea", mem(8, "%rdx"), reg("%rcx"));
    a_->ins("mov", reg("%rcx"), mem(8, "%rax"));

    a_->defLabel(done);
    a_->ins("mov", reg("%rdx"), reg("%rax"));
    load(t);
}

void X86_64Linux::visit(const VaStart &n) {
    n.list().accept(*this);
    if (abi_.positional) {
        a_->ins("lea", mem(varOverflow_, "%rbp"), reg("%rcx"));
        a_->ins("mov", reg("%rcx"), mem("%rax"));
        return;
    }
    a_->ins("movl", imm(varGp_), mem("%rax"));
    a_->ins("movl", imm(varFp_), mem(4, "%rax"));
    a_->ins("lea", mem(varOverflow_, "%rbp"), reg("%rcx"));
    a_->ins("mov", reg("%rcx"), mem(8, "%rax"));
    a_->ins("lea", mem((-regSave_), "%rbp"), reg("%rcx"));
    a_->ins("mov", reg("%rcx"), mem(16, "%rax"));
}

void X86_64Linux::defineLabel(const std::string &l) { a_->defLabel(l); }
// **A loop's first instruction at a multiple of 16, at -O2** (1.30). A short loop then sits in one 32-byte block of
// code; without it a quicksort's two scanning loops ran at half speed, a compare and its jump lying across the end
// of such a block (measured: 74 ms to 37 on the same instructions). Not at -O1, which keeps the code small, and not
// under -g, so that -g changes no instruction.
void X86_64Linux::alignLoop() {
    if (optLevel_ >= 2 && optimizing() && lineSource() == nullptr) a_->alignCode(16);
}
void X86_64Linux::jump(const std::string &l) { a_->ins("jmp", lbl(l)); }
void X86_64Linux::branchIfZero(const std::string &l) {
    a_->ins("cmp", immText("0"), reg("%rax"));
    a_->ins("je", lbl(l));
}
void X86_64Linux::branchIfNotZero(const std::string &l) {
    a_->ins("cmp", immText("0"), reg("%rax"));
    a_->ins("jne", lbl(l));
}
void X86_64Linux::caseBranch(long long v, const std::string &l) {
    if (v >= -2147483648L && v <= 2147483647L) {
        a_->ins("cmp", imm(v), reg("%rax"));
    } else {
        a_->ins("movabs", imm(v), reg("%rdx"));
        a_->ins("cmp", reg("%rdx"), reg("%rax"));
    }
    a_->ins("je", lbl(l));
}

void X86_64Linux::visit(const Return &n) {
    markLine(n);
    if (!n.hasValue()) {
        jumpToReturn(n);
        return;
    }
    n.value().accept(*this);

    if (sretSlot_ != 0) {
        a_->ins("mov", mem(-(sretSlot_), "%rbp"), reg(abi_.scratch));
        copyBlock(n.value().type()->size(target_));
        a_->ins("mov", mem(-(sretSlot_), "%rbp"), reg("%rax"));
        jumpToReturn(n);
        return;
    }

    if (n.value().type()->isStructOrUnion()) {
        const Type *t = n.value().type();
        int size = t->size(target_);

        if (abi_.aggregatesByReference) {
            a_->ins("mov", reg("%rax"), reg("%rcx"));
            if (size == 8)      a_->ins("mov", mem("%rcx"), reg("%rax"));
            else if (size == 4) a_->ins("movl", mem("%rcx"), reg("%eax"));
            else if (size == 2) a_->ins("movzwl", mem("%rcx"), reg("%eax"));
            else                a_->ins("movzbl", mem("%rcx"), reg("%eax"));
            jumpToReturn(n);
            return;
        }

        std::vector<bool> lanes = classifyEightbytes(t, target_);
        const char *ret[2] = { "%rax", "%rdx" };
        const char *sret[2] = { "%xmm0", "%xmm1" };
        int nextInt = 0, nextSse = 0;
        a_->ins("mov", reg("%rax"), reg("%rcx"));
        for (std::size_t k = 0; k < lanes.size(); k++) {
            int off = static_cast<int>(k) * 8;
            int left = size - off;
            if (lanes[k]) {
                a_->ins(left >= 8 ? "movsd" : "movss", mem(off, "%rcx"), reg(sret[nextSse++]));
            } else if (left >= 8) {
                a_->ins("mov", mem(off, "%rcx"), reg(ret[nextInt++]));
            } else {
                loadTailToReg(ret[nextInt++], off, "%rcx", left);
            }
        }
    }
    jumpToReturn(n);
}

// **The last statement's return jumps from the closing brace's line**, as cl's falls into
// its epilogue; from its call's return address on when it returns a call, as cl's does.
void X86_64Linux::jumpToReturn(const Return &n) {
    if (&n == finalReturn_) markLine(closingBrace_);
    a_->ins("jmp", lbl(returnLabel_));
}

std::string X86_64Linux::label(const char *kind, int id) const {
    return labelPrefix_ + kind + "." + std::to_string(id);
}

std::string X86_64Linux::userLabel(const std::string &name) const {
    return labelPrefix_ + "user." + name;
}

void X86_64Linux::finishChunk() {
    chunks_.push_back(out_);
    out_.clear();
}

void X86_64Linux::emit(const Function &fn) {
    depth_ = 0;
    clean_ = 0;
    resetLabels();
    labelPrefix_ = ".L." + fn.name() + ".";
    returnLabel_ = ".L.return." + fn.name();

    // At -O2 a function starts on a sixteen-byte line, as cl's and gcc's do: where its loops and branches fall is
    // then its own affair and not that of the functions written before it.
    if (optLevel_ >= 2 && lineSource() == nullptr) {
        a_->textSection();
        a_->alignCode(16);
    }
    a_->functionBegin(fn.name(), !fn.isStatic());
    if (const Source *src = lineSource()) {
        Source::Place at = src->locate(fn.pos());
        DwarfFunction d;
        d.name = fn.name();
        d.begin = ".Lfunc.begin." + fn.name();
        d.end = ".Lfunc.end." + fn.name();
        d.file = at.file + 1;
        d.line = at.line;
        d.external = !fn.isStatic();
        d.returns = fn.returns();
        d.locals = &fn.locals();
        d.symbol = fn.name();
        d.prologEnd = CoffSpelling::prologEnd(fn.name());
        d.codeEnd = CoffSpelling::codeEnd(fn.name());
        d.frameSize = fn.frameSize();
        d.variadic = fn.isVariadic();
        dwarfFns_.push_back(d);
        resetBlocks(fn.blocks());
        a_->defLabel(d.begin);
    }

    // On Windows the entry is named by the `{` line, as cl names it - see openingBrace.
    markLine(marksClosingBrace() ? openingBrace(fn.pos()) : fn.pos());
    // The frames of the leaves walked in place, below this one's: the largest of them, rounded as the frame is.
    inlineBase_ = 0;
    inlineAt_ = alignTo(fn.frameSize(), 16);
    int frame = fn.frameSize();
    {
        InlineScan s;
        s.scan(fn.body());
        int reserve = 0;
        for (const Call *c : s.calls)
            if (const Function *callee = inlineTarget(*c)) reserve = std::max(reserve, callee->frameSize());
        if (reserve > 0) frame = inlineAt_ + alignTo(reserve, 16);
    }
    planRegisters(fn);
    // the slots lie under the registers pushed and the XMM registers saved (16 bytes each, under the pushes)
    const int bias = 8 * static_cast<int>(saved_.size()) + 16 * static_cast<int>(savedXmm_.size());
    if (optimizing()) {
        unsigned kept = 0;
        for (const std::string &r : saved_) kept |= 1u << static_cast<unsigned>(Optimizer::canonical(r));
        for (const std::string &r : savedXmm_) kept |= 1u << static_cast<unsigned>(Optimizer::canonical(r));
        opt_.preserved(kept);
        opt_.callIgnores(abi_.shadowBytes > 0 ? ((1u << 0) | (1u << 10) | (1u << 11)) : ((1u << 10) | (1u << 11)));
        opt_.frameBias(bias);
        frameBias_ = bias;
        opt_.returnUsesRax(!(fn.returns()->isVoid() || fn.returns()->isFloating()) || fn.sretSlot() != 0);
    }
    if (!saved_.empty() || !savedXmm_.empty()) {
        std::vector<std::string> all = saved_;
        all.insert(all.end(), savedXmm_.begin(), savedXmm_.end());
        a_->calleeSaves(all);
    }
    if (lineSource() != nullptr) {
        dwarfFns_.back().frameBias = bias;
        for (std::map<int, const char *>::const_iterator it = regOf_.begin(); it != regOf_.end(); ++it) {
            DwarfFunction::RegisterLocal g;
            g.offset = it->first;
            g.reg = it->second;
            dwarfFns_.back().registers.push_back(g);
        }
    }
    a_->prologue(frame);

    sretSlot_ = fn.sretSlot();
    if (sretSlot_ != 0)
        a_->ins("mov", reg(abi_.intRegs[0]), mem(-(sretSlot_), "%rbp"));

    regSave_ = fn.regSaveSlot();
    if (fn.isVariadic() && abi_.positional) {
        for (int i = 0; i < abi_.intCount; i++)
            a_->ins("mov", reg(abi_.intRegs[i]), mem((16 + i * 8), "%rbp"));
        regSave_ = 0;
    } else if (regSave_ != 0) {
        for (int i = 0; i < 6; i++)
            a_->ins("mov", reg(abi_.intRegs[i]), mem((i * 8 - regSave_), "%rbp"));
        std::string done = ".L.novec." + fn.name();
        a_->ins("testb", reg("%al"), reg("%al"));
        a_->ins("je", lbl(done));
        for (int i = 0; i < 8; i++)
            a_->ins("movaps", reg("%xmm" + std::to_string(i)), mem((48 + i * 16 - regSave_), "%rbp"));
        a_->defLabel(done);
    }

    const std::vector<Param> &ps = fn.params();
    int ints = (sretSlot_ != 0) ? 1 : 0;
    int sses = (sretSlot_ != 0 && abi_.positional) ? 1 : 0;

    // the registers pushed for locals lie under the saved rbp, so what is above it is where it was
    int stackAt = 16 + abi_.shadowBytes;
    bool byRef = abi_.aggregatesByReference;
    for (std::size_t i = 0; i < ps.size(); i++) {
        const Type *pt = ps[i].type;
        const std::map<int, const char *>::const_iterator inRegister = regOf_.find(ps[i].offset);
        const char *paramReg = inRegister == regOf_.end() ? nullptr : inRegister->second;
        const std::map<int, XmmLocal>::const_iterator inXmm = xmmOf_.find(ps[i].offset);
        const char *paramXmm = inXmm == xmmOf_.end() ? nullptr : inXmm->second.reg;
        if (byRef && pt->isStructOrUnion()) {
            bool inReg = ints + 1 <= abi_.intCount;
            std::string src;
            if (inReg) {
                src = abi_.intRegs[takeSlot(false, ints, sses)];
            } else {

                a_->ins("mov", mem(stackAt, "%rbp"), reg("%rax"));
                stackAt += 8;
                src = "%rax";
            }
            int size = pt->size(target_);
            int to = -ps[i].offset;
            if (msInRegister(size)) {
                if (src != "%rax") a_->ins("mov", reg(src), reg("%rax"));
                if (size == 8)      a_->ins("movq", reg("%rax"), mem(to, "%rbp"));
                else if (size == 4) a_->ins("movl", reg("%eax"), mem(to, "%rbp"));
                else if (size == 2) a_->ins("movw", reg("%ax"), mem(to, "%rbp"));
                else                a_->ins("movb", reg("%al"), mem(to, "%rbp"));
            } else {
                msCopyToSlot(pt, ps[i].offset, src.c_str());
            }
            continue;
        }
        bool memory = isX87(pt) || containsX87(pt, target_) ||
                      (pt->isStructOrUnion() &&
                       pt->size(target_) > abi_.structReturnLimit);
        if (!memory) {
            std::vector<bool> lanes;
            if (pt->isStructOrUnion()) lanes = classifyEightbytes(pt, target_);
            else                       lanes.push_back(pt->isFloating());
            int wantInt = 0, wantSse = 0;
            for (bool sse : lanes) { if (sse) wantSse++; else wantInt++; }
            memory = ints + wantInt > abi_.intCount ||
                     sses + wantSse > abi_.sseCount;
        }
        if (memory) {
            int size = pt->size(target_);
            int slots = (size + 7) / 8;

            if (pt->align(target_) >= 16) stackAt = alignTo(stackAt, 16);
            for (int k = 0; k < slots; k++) {
                int from = stackAt + k * 8;
                int to = k * 8 - ps[i].offset;
                int left = size - k * 8;
                if (paramXmm != nullptr) {
                    a_->ins(genKind(pt) == Kind::Float ? "movss" : "movsd", mem(from, "%rbp"), reg(paramXmm));
                } else if (paramReg != nullptr) {
                    // a scalar in one stack word, whose upper bytes are not its caller's to have set
                    a_->ins("mov", mem(from, "%rbp"), reg("%rax"));
                    canonicalise(pt);
                    a_->ins("mov", reg("%rax"), reg(paramReg));
                } else if (left >= 8) {
                    a_->ins("mov", mem(from, "%rbp"), reg("%rax"));
                    a_->ins("movq", reg("%rax"), mem(to, "%rbp"));
                } else {
                    loadTailToReg("%rax", from, "%rbp", left);
                    storeTailFromReg("%rax", to, "%rbp", left);
                }
            }
            stackAt += slots * 8;
            continue;
        }

        if (ps[i].type->isStructOrUnion()) {
            std::vector<bool> lanes = classifyEightbytes(ps[i].type, target_);
            int size = ps[i].type->size(target_);
            for (std::size_t k = 0; k < lanes.size(); k++) {
                int off = static_cast<int>(k) * 8 - ps[i].offset;
                int left = size - static_cast<int>(k) * 8;
                if (lanes[k]) {
                    a_->ins(left >= 8 ? "movsd" : "movss", reg(abi_.sseRegs[takeSlot(true, ints, sses)]), mem(off, "%rbp"));
                } else {
                    a_->ins("mov", reg(abi_.intRegs[takeSlot(false, ints, sses)]), reg("%rax"));
                    if (left >= 8) a_->ins("movq", reg("%rax"), mem(off, "%rbp"));
                    else           storeTailFromReg("%rax", off, "%rbp", left);
                }
            }
            continue;
        }
        if (ps[i].type->isFloating() && paramXmm != nullptr) {
            a_->ins("movapd", reg(abi_.sseRegs[takeSlot(true, ints, sses)]), reg(paramXmm));
            continue;
        }
        if (ps[i].type->isFloating()) {
            a_->ins("movsd", reg(abi_.sseRegs[takeSlot(true, ints, sses)]), reg("%xmm0"));
        } else {
            a_->ins("mov", reg(abi_.intRegs[takeSlot(false, ints, sses)]), reg("%rax"));
        }
        if (paramReg != nullptr) { canonicalise(pt); a_->ins("mov", reg("%rax"), reg(paramReg)); }
        else storeAt(ps[i].type, ps[i].offset);
    }
    for (std::map<std::string, const char *>::const_iterator it = globalReg_.begin(); it != globalReg_.end(); ++it)
        a_->ins("lea", rip(it->first), reg(it->second));
    // **DbgStart: after the parameters are stored** (1.23, the full-scale audit's D6) - where gride-dbg stops for the
    // function's first line, so a one-line function's stop reads its parameters. Before, the prologue's end, where
    // the slots still held what was there.
    if (lineSource() != nullptr && abi_.positional) {
        dwarfFns_.back().bodyStart = ".Lfunc.body." + fn.name();
        a_->blockLabel(dwarfFns_.back().bodyStart);
    }

    varGp_ = ints * 8;
    varFp_ = 48 + sses * 16;
    // **Microsoft: every parameter has a slot, and the variadic part starts past the last** - the four
    // registers' homes, then the parameters the caller put above them. `ints` stops at the four, so with a
    // fifth named parameter va_start pointed at it rather than past it (vd_named_before_dots on Windows).
    varOverflow_ = !abi_.positional ? stackAt : ints < abi_.intCount ? 16 + ints * 8 : stackAt;

    const Block *body = dynamic_cast<const Block *>(&fn.body());
    closingBrace_ = body != nullptr ? body->endPos() : 0;
    finalReturn_ = nullptr;
    finalCall_ = nullptr;
    if (marksClosingBrace() && body != nullptr && !body->body().empty())
        finalReturn_ = dynamic_cast<const Return *>(body->body().back().get());
    if (finalReturn_ != nullptr && finalReturn_->hasValue()) {
        const Expr *value = &finalReturn_->value();
        while (const Cast *c = dynamic_cast<const Cast *>(value)) value = &c->value();
        finalCall_ = dynamic_cast<const Call *>(value);
    }
    fn.body().accept(*this);
    if (marksClosingBrace()) markLine(closingBrace_);

    if (sretSlot_ != 0)                     a_->ins("mov", mem(-(sretSlot_), "%rbp"), reg("%rax"));
    else if (isX87(fn.returns()))           a_->ins("fldz");
    else if (fn.returns()->isFloating())    a_->ins("pxor", reg("%xmm0"), reg("%xmm0"));
    else                                    a_->ins("mov", immText("0"), reg("%rax"));
    a_->defLabel(returnLabel_);
    // the XMM registers saved under the pushed ones, back first: they are no part of the epilogue the unwinder reads
    if (!savedXmm_.empty()) {
        opt_.frameBias(0);
        for (std::size_t k = 0; k < savedXmm_.size(); k++)
            a_->ins("movaps", mem(-bias + 16 * static_cast<int>(k), "%rbp"), reg(savedXmm_[k]));
    }
    if (!saved_.empty()) {
        // rsp to the last register pushed under rbp, and each back: `lea rsp, [rbp-k]`, pops and ret is an epilogue
        // as Windows' unwinder knows one
        opt_.frameBias(0);
        a_->ins("lea", mem(-8 * static_cast<int>(saved_.size()), "%rbp"), reg("%rsp"));
        for (std::size_t k = saved_.size(); k-- > 0;) a_->ins("pop", reg(saved_[k]));
    } else {
        a_->ins("mov", reg("%rbp"), reg("%rsp"));
    }
    a_->ins("pop", reg("%rbp"));
    a_->ins("ret");
    a_->functionEnd(fn.name());
    if (lineSource()) {
        a_->defLabel(".Lfunc.end." + fn.name());

        dwarfFns_.back().blocks = blocks();
    }

    if (depth_ != 0) {
        std::fprintf(stderr, "codegen: stack depth %d at the end of %s\n",
                     depth_, fn.name().c_str());
        std::exit(1);
    }
    finishChunk();
}

void X86_64Linux::emitGlobal(const Global &g, Segment seg) {
    int size = g.type->size(target_);
    if (!g.isStatic) a_->globl(g.name);

    if (abi_.elfSymbolAttributes) {
        a_->objectType(g.name);
        a_->objectSize(g.name, size);
    }
    a_->align(objectAlign(g.type, target_));
    a_->defLabel(g.name);

    if (seg == Segment::Bss) { a_->zero(size); return; }

    int at = 0;
    for (const GlobalPiece &p : g.init) {
        if (p.offset > at) a_->zero((p.offset - at));

        if (!p.symbol.empty()) {
            a_->dataSym(p.symbol, p.value);
            at = p.offset + p.size;
            continue;
        }

        switch (p.size) {
        case 1: a_->dataInt(1, p.value); break;
        case 2: a_->dataInt(2, p.value); break;
        case 4: a_->dataInt(4, p.value); break;
        default: a_->dataInt(8, p.value); break;
        }
        at = p.offset + p.size;
    }
    if (at < size) a_->zero((size - at));
}

void X86_64Linux::emitData(const Program &program) {
    bool rodataOpen = false;
    if (!program.strings.empty()) {
        a_->rodataSection();
        rodataOpen = true;

        for (const StringLit &s : program.strings) {
            a_->defLabel(s.label);
            a_->dataBytes(s.bytes);
        }
    }

    struct Bucket { Segment seg; bool alreadyOpen; };
    const Bucket order[] = {
        { Segment::Const, rodataOpen },

        { Segment::ConstRelocated, rodataOpen },
        { Segment::Data,  false },
        { Segment::Bss,   false },
    };
    for (const Bucket &b : order) {
        bool opened = b.alreadyOpen;
        for (const Global &g : program.globals) {
            if (segmentFor(g) != b.seg) continue;
            if (!opened) {
                if (b.seg == Segment::Const ||
                    b.seg == Segment::ConstRelocated) a_->rodataSection();
                else if (b.seg == Segment::Data) a_->dataSection();
                else                             a_->bssSection();
                opened = true;
            }
            emitGlobal(g, b.seg);
        }
    }
}

void X86_64Linux::writeDebug(const std::vector<DwarfFunction> &fns,
                             const std::vector<DwarfGlobal> &globals) {
    writeDwarf(out_, kElfDwarf, target_, lineSource()->files().front(), compDir(), fns, globals);
}

void X86_64Linux::run(const Program &program) {
    enums_ = &program.enums;

    std::vector<std::string> defined;
    for (const Function &fn : program.functions) { defined.push_back(fn.name()); bodies_[fn.name()] = &fn; }
    for (const Global &g : program.globals) defined.push_back(g.name);
    for (const StringLit &s : program.strings) defined.push_back(s.label);
    a_->predefine(defined);

    if (const Source *src = lineSource()) {
        const std::vector<std::string> &names = src->files();
        for (std::size_t i = 0; i < names.size(); i++)
            a_->fileEntry(static_cast<int>(i) + 1, debugFileName(names[i]));
    }

    emitData(program);
    finishChunk();
    for (const Function &fn : program.functions) emit(fn);
    // the constants the functions named, in read-only data - written last and put before the first function, where
    // every assembler has them defined before they are used
    if (!poolOrder_.empty()) {
        const std::size_t first = chunks_.size() - program.functions.size();
        emitPool();
        finishChunk();
        std::rotate(chunks_.begin() + static_cast<std::ptrdiff_t>(first), chunks_.end() - 1, chunks_.end());
    }

    if (lineSource() != nullptr && writesDwarf()) {
        for (const Global &g : program.globals) {
            DwarfGlobal dg;
            dg.name = g.name;
            dg.symbol = g.name;
            dg.type = g.type;
            dg.external = !g.isStatic;
            dg.enumType = g.enumType;
            dwarfGlobals_.push_back(dg);
        }
        writeDebug(dwarfFns_, dwarfGlobals_);
        finishChunk();
    }

    a_->finishText(chunks_);
    a_->preamble(sink_);
    for (const std::string &chunk : chunks_) sink_ << chunk;
    a_->postamble(sink_);
}

// ---- loops that take several elements a turn (-O2, after 1.30) ---------------
// **A counted loop over global arrays, written a second time ahead of itself with SSE2**: `for (...; i < n; i++)`
// whose body is one statement - a sum of whole numbers (`s += e`) or a store of one element (`a[i + c] = e`) -
// takes four elements a turn (two of double) while four are left, and the loop as it was written takes the rest,
// from the i the first one stops at. Only where the result is the scalar loop's bit for bit: whole-number
// arithmetic, which wraps the same in any order, and floating arithmetic element by element, never a floating sum.
// The arrays are named global arrays, so two of them never overlap; a store to an array the expression also reads
// is taken only where every read is of the element stored. Nothing here under -g, in a function that touches
// volatile storage, takes `...` or calls setjmp, or with a counter or a sum whose address is formed.
namespace {
const char *const kVecReg[] = { "%xmm0", "%xmm1", "%xmm2", "%xmm3", "%xmm4" };
const char *const kVecSum = "%xmm5";
}

// The function's body where it is one `return e;` - what a call of it is worth, its parameters the arguments.
static const Return *soleReturn(const Function &fn) {
    const Stmt *s = &fn.body();
    for (;;) {
        const Block *b = dynamic_cast<const Block *>(s);
        if (b == nullptr) break;
        if (b->body().size() != 1) return nullptr;
        s = b->body()[0].get();
    }
    const Return *r = dynamic_cast<const Return *>(s);
    return r != nullptr && r->hasValue() ? r : nullptr;
}

// `a[i + c]` of a global array a of numbers, i the loop's counter: the array, the element's type and c.
X86_64Linux::VecElem X86_64Linux::vecElement(const Expr &e, const VecEnv *env) const {
    VecElem r;
    const Unary *u = dynamic_cast<const Unary *>(&e);
    if (u == nullptr || u->op() != '*' || u->type() == nullptr || !u->type()->isArithmetic()) return r;
    const Binary *add = dynamic_cast<const Binary *>(&u->operand());
    if (add == nullptr || add->op() != BinOp::Add) return r;
    const Expr *b = &add->lhs();
    while (const Cast *c = dynamic_cast<const Cast *>(b)) {
        if (c->type() == nullptr || !c->type()->isPointer()) return r;
        b = &c->value();
    }
    const Var *arr = dynamic_cast<const Var *>(b);
    if (arr == nullptr || arr->isLocal() || arr->type() == nullptr || !arr->type()->isArray() ||
        arr->type()->pointee() == nullptr || arr->type()->pointee()->kind() != u->type()->kind())
        return r;
    const int size = u->type()->size(target_);
    const Expr *ix = &add->rhs();
    const Binary *mul = dynamic_cast<const Binary *>(ix);
    if (mul != nullptr && mul->op() == BinOp::Mul) {
        const Num *k = dynamic_cast<const Num *>(&mul->rhs());
        if (k == nullptr || k->value() != size) return r;
        ix = &mul->lhs();
    } else if (size != 1) return r;
    // the index: i, i + c, c + i or i - c, under any widening the parser gave it
    long long off = 0;
    for (int turn = 0; turn < 2; turn++) {
        while (const Cast *c = dynamic_cast<const Cast *>(ix)) {
            if (c->type() == nullptr || !c->type()->isInteger() || c->type()->size(target_) < 4) return r;
            ix = &c->value();
        }
        const Binary *sum = dynamic_cast<const Binary *>(ix);
        if (sum == nullptr || turn == 1) break;
        if (sum->op() != BinOp::Add && sum->op() != BinOp::Sub) return r;
        const Leaf right = leafOf(sum->rhs()), left = leafOf(sum->lhs());
        if (right.isImm) { off = sum->op() == BinOp::Add ? right.imm : -right.imm; ix = &sum->lhs(); }
        else if (left.isImm && sum->op() == BinOp::Add) { off = left.imm; ix = &sum->rhs(); }
        else return r;
    }
    const Var *i = dynamic_cast<const Var *>(ix);
    // a parameter of a function walked here stands for its argument
    while (i != nullptr && i->isLocal() && env != nullptr) {
        const std::map<int, const Expr *>::const_iterator a = env->args.find(i->offset());
        if (a == env->args.end()) return r;
        i = dynamic_cast<const Var *>(a->second);
        env = env->outer;
    }
    if (i == nullptr || !i->isLocal() || i->offset() != vec_->iOff || off < -65536 || off > 65536) return r;
    r.ok = true;
    r.array = arr->name();
    r.elem = u->type();
    r.off = off;
    return r;
}

// The array is one the loop reads or writes: counted on the first pass, and refused where the loop stores to it at
// another element than this one - a later turn would read what an earlier one wrote.
bool X86_64Linux::vecNote(const VecElem &el) {
    Vec &v = *vec_;
    if (v.hasStore && el.array == v.storeArray && el.off != v.storeOff) return false;
    if (!v.emit && std::find(v.arrays.begin(), v.arrays.end(), el.array) == v.arrays.end()) v.arrays.push_back(el.array);
    return true;
}

// A constant of the lanes' kind, as sixteen bytes of read-only data an instruction can name: its label. (Not zero
// among whole numbers, which pxor makes.)
bool X86_64Linux::vecConstant(const Expr &e, std::string &label16) {
    const Vec &v = *vec_;
    const Type *t = e.type();
    if (t == nullptr) return false;
    if (v.kind == 0) {
        const Num *n = dynamic_cast<const Num *>(&e);
        if (n == nullptr || !t->isInteger() || t->size(target_) > 4) return false;
        const unsigned int k = static_cast<unsigned int>(n->value());
        if (k == 0) return false;
        const unsigned int four[4] = { k, k, k, k };
        if (v.emit) label16 = pooled(four, 16);
        return true;
    }
    const bool single = v.kind == 1;
    long double k = 0;
    if (!t->isFloating() || isX87(t) || genKind(t) != (single ? Kind::Float : Kind::Double) || !floatConstant(e, k)) return false;
    if (!v.emit) return true;
    if (single) { const float f = static_cast<float>(k); const float four[4] = { f, f, f, f }; label16 = pooled(four, 16); }
    else        { const double g = static_cast<double>(k); const double two[2] = { g, g }; label16 = pooled(two, 16); }
    return true;
}

// A variable the loop does not change, in every lane: a local whose address is not formed, or a global.
bool X86_64Linux::vecInvariant(const Var &var, int d) {
    Vec &v = *vec_;
    const Type *t = var.type();
    if (t == nullptr || t->isArray() || isX87(t)) return false;
    const bool fits = v.kind == 0 ? (t->isInteger() && t->size(target_) == 4)
                                  : (t->isFloating() && genKind(t) == (v.kind == 1 ? Kind::Float : Kind::Double));
    if (!fits) return false;
    const char *x = kVecReg[d];
    if (var.isLocal()) {
        if (var.offset() == v.iOff || (v.reduce && var.offset() == v.sOff)) return false;
        const std::map<int, LocalUse>::const_iterator u = uses_.find(var.offset());
        if (u == uses_.end() || u->second.addressed) return false;
        if (!v.emit) return true;
        if (v.kind == 0) {
            if (const char *r = regFor(var)) a_->ins("movd", reg(narrower(r, 4)), reg(x));
            else                             a_->ins("movd", mem(-var.offset(), "%rbp"), reg(x));
        } else if (const char *r = xmmFor(var)) a_->ins("movaps", reg(r), reg(x));
        else a_->ins(v.kind == 1 ? "movss" : "movsd", mem(-var.offset(), "%rbp"), reg(x));
    } else {
        if (!v.emit) return true;
        a_->ins(v.kind == 0 ? "movd" : v.kind == 1 ? "movss" : "movsd", rip(var.name()), reg(x));
    }
    if (v.kind != 2) a_->ins("punpckldq", reg(x), reg(x));
    a_->ins("punpcklqdq", reg(x), reg(x));
    return true;
}

// e in every lane of xmm d, the registers above d free for working it out. False where e is not something the
// lanes can hold exactly as the scalar code would; the first pass (emit off) asks only that and writes nothing.
bool X86_64Linux::vecExpr(const Expr &e, int d, const VecEnv *env) {
    Vec &v = *vec_;
    const Type *t = e.type();
    if (d > 4 || t == nullptr) return false;
    const char *x = kVecReg[d];
    const char *x1 = d < 4 ? kVecReg[d + 1] : nullptr;
    const char *x2 = d < 3 ? kVecReg[d + 2] : nullptr;
    const bool emit = v.emit;
    const int size = t->isArithmetic() ? t->size(target_) : 0;
    const bool whole4 = t->isInteger() && size == 4;
    const Kind fkind = v.kind == 1 ? Kind::Float : Kind::Double;

    // an element
    if (const Unary *u = dynamic_cast<const Unary *>(&e)) {
        if (u->op() == '*') {
            const VecElem el = vecElement(e, env);
            if (!el.ok) return false;
            if (v.kind == 0 ? !(t->isInteger() && (size == 1 || size == 2 || size == 4))
                            : !(t->isFloating() && !isX87(t) && genKind(t) == fkind))
                return false;
            if (!vecNote(el)) return false;
            if (!emit) return true;
            const std::string at = v.base[el.array] + "," + v.idx + "," + std::to_string(size);
            const long long disp = (el.off + v.shift) * size;
            const Op m = disp == 0 ? mem(Str(at)) : mem(disp, Str(at));
            if (v.kind != 0)    a_->ins("movups", m, reg(x));
            else if (size == 4) a_->ins("movdqu", m, reg(x));
            else {
                // four shorts or four chars, each widened as its type says: doubled into the upper half and shifted down
                const bool sign = t->isSigned(target_);
                if (size == 2) a_->ins("movq", m, reg(x));
                else { a_->ins("movd", m, reg(x)); a_->ins("punpcklbw", reg(x), reg(x)); }
                a_->ins("punpcklwd", reg(x), reg(x));
                a_->ins(sign ? "psrad" : "psrld", imm(size == 2 ? 16 : 24), reg(x));
            }
            return true;
        }
    }
    // a parameter of a function walked here, or a variable the loop leaves alone
    if (const Var *var = dynamic_cast<const Var *>(&e)) {
        if (var->isLocal() && env != nullptr) {
            const std::map<int, const Expr *>::const_iterator a = env->args.find(var->offset());
            if (a == env->args.end()) return false;
            return vecExpr(*a->second, d, env->outer);
        }
        return vecInvariant(*var, d);
    }
    // a small function of one expression: the expression, its parameters the arguments
    if (const Call *c = dynamic_cast<const Call *>(&e)) {
        if (v.kind == 0 && mathKind(*c) == 1) {
            // abs: x ^ m - m, m the sign in every bit
            const Type *a = c->args()[0]->type();
            if (!whole4 || a == nullptr || a->size(target_) != 4 || x1 == nullptr) return false;
            if (!vecExpr(*c->args()[0], d, env)) return false;
            if (emit) {
                a_->ins("movdqa", reg(x), reg(x1));
                a_->ins("psrad", imm(31), reg(x1));
                a_->ins("pxor", reg(x1), reg(x));
                a_->ins("psubd", reg(x1), reg(x));
            }
            return true;
        }
        const Function *fn = inlineTarget(*c);
        if (fn == nullptr || fn->touchesVolatile() || v.depth > 8) return false;
        const Return *ret = soleReturn(*fn);
        if (ret == nullptr || ret->value().type() == nullptr) return false;
        struct Fits {
            static bool lane(const X86_64Linux &g, int kind, const Type *p) {
                if (p == nullptr || g.isX87(p)) return false;
                return kind == 0 ? (p->isInteger() && p->size(g.target_) == 4)
                                 : (p->isFloating() && g.genKind(p) == (kind == 1 ? Kind::Float : Kind::Double));
            }
        };
        if (!Fits::lane(*this, v.kind, fn->returns())) return false;
        VecEnv inner;
        inner.outer = env;
        for (std::size_t k = 0; k < fn->params().size(); k++) {
            if (!Fits::lane(*this, v.kind, fn->params()[k].type) || !Fits::lane(*this, v.kind, c->args()[k]->type())) return false;
            inner.args[fn->params()[k].offset] = c->args()[k].get();
        }
        v.depth++;
        const bool ok = vecExpr(ret->value(), d, &inner);
        v.depth--;
        return ok;
    }

    if (v.kind != 0) {
        // float or double, element by element
        if (!t->isFloating() || isX87(t) || genKind(t) != fkind) return false;
        const bool single = v.kind == 1;
        long double k = 0;
        if (floatConstant(e, k)) {
            if (!emit) return true;
            std::string l;
            if (single) { const float f = static_cast<float>(k); const float four[4] = { f, f, f, f }; l = pooled(four, 16); }
            else        { const double g = static_cast<double>(k); const double two[2] = { g, g }; l = pooled(two, 16); }
            a_->ins("movaps", rip(Str(l)), reg(x));
            return true;
        }
        if (const Binary *b = dynamic_cast<const Binary *>(&e)) {
            const char *op = nullptr;
            switch (b->op()) {
            case BinOp::Add: op = single ? "addps" : "addpd"; break;
            case BinOp::Sub: op = single ? "subps" : "subpd"; break;
            case BinOp::Mul: op = single ? "mulps" : "mulpd"; break;
            case BinOp::Div: op = single ? "divps" : "divpd"; break;
            default: return false;
            }
            std::string k16;
            if (vecConstant(b->rhs(), k16)) {
                // a constant is read where it lies: sixteen bytes on a sixteen-byte line
                if (!vecExpr(b->lhs(), d, env)) return false;
                if (emit) a_->ins(op, rip(Str(k16)), reg(x));
                return true;
            }
            if (x1 == nullptr || !vecExpr(b->lhs(), d, env) || !vecExpr(b->rhs(), d + 1, env)) return false;
            if (emit) a_->ins(op, reg(x1), reg(x));
            return true;
        }
        if (const Unary *u = dynamic_cast<const Unary *>(&e)) {
            if (u->op() != '-' || !vecExpr(u->operand(), d, env)) return false;
            if (emit) {
                std::string l;
                if (single) { const unsigned int m[4] = { 0x80000000u, 0x80000000u, 0x80000000u, 0x80000000u }; l = pooled(m, 16); }
                else        { const unsigned long long m[2] = { 0x8000000000000000ULL, 0x8000000000000000ULL }; l = pooled(m, 16); }
                a_->ins(single ? "xorps" : "xorpd", rip(Str(l)), reg(x));
            }
            return true;
        }
        return false;
    }

    // whole numbers, four of 32 bits
    if (const Num *n = dynamic_cast<const Num *>(&e)) {
        if (!t->isInteger() || size > 4) return false;
        if (emit) {
            const unsigned int k = static_cast<unsigned int>(n->value());
            if (k == 0) a_->ins("pxor", reg(x), reg(x));
            else {
                const unsigned int four[4] = { k, k, k, k };
                const std::string l = pooled(four, 16);
                a_->ins("movdqa", rip(Str(l)), reg(x));
            }
        }
        return true;
    }
    if (const Cast *c = dynamic_cast<const Cast *>(&e)) {
        // int and unsigned are the same lanes; a short or a char element came widened as its own type says
        const Type *f = c->value().type();
        if (!whole4 || f == nullptr || !f->isInteger() || f->size(target_) > 4) return false;
        return vecExpr(c->value(), d, env);
    }
    if (const Unary *u = dynamic_cast<const Unary *>(&e)) {
        // -x is ~x + 1: x ^ -1, less -1 - no register beside its own
        if (u->op() != '-' || !whole4 || !vecExpr(u->operand(), d, env)) return false;
        if (emit) {
            const unsigned int ones[4] = { 0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu };
            const std::string l = pooled(ones, 16);
            a_->ins("pxor", rip(Str(l)), reg(x));
            a_->ins("psubd", rip(Str(l)), reg(x));
        }
        return true;
    }
    if (const Conditional *q = dynamic_cast<const Conditional *>(&e)) {
        // c ? a : b as (a & m) | (b & ~m), m the comparison in every bit of its lane
        const Binary *c = dynamic_cast<const Binary *>(&q->cond());
        if (!whole4 || c == nullptr || x2 == nullptr) return false;
        const Type *lt = c->lhs().type(), *rt = c->rhs().type();
        if (lt == nullptr || rt == nullptr || !lt->isInteger() || !rt->isInteger() ||
            lt->size(target_) > 4 || rt->size(target_) > 4)
            return false;
        const bool ordered = c->op() == BinOp::Lt || c->op() == BinOp::Le || c->op() == BinOp::Gt || c->op() == BinOp::Ge;
        if (ordered && ((lt->size(target_) == 4 && !lt->isSigned(target_)) || (rt->size(target_) == 4 && !rt->isSigned(target_))))
            return false;
        const Expr *first = &c->lhs(), *second = &c->rhs();
        bool swap = false;
        const char *cmp = "pcmpgtd";
        switch (c->op()) {
        case BinOp::Gt: break;
        case BinOp::Lt: std::swap(first, second); break;
        case BinOp::Le: swap = true; break;
        case BinOp::Ge: std::swap(first, second); swap = true; break;
        case BinOp::Eq: cmp = "pcmpeqd"; break;
        case BinOp::Ne: cmp = "pcmpeqd"; swap = true; break;
        default: return false;
        }
        std::string k16;
        if (vecConstant(*second, k16)) {
            if (!vecExpr(*first, d, env)) return false;
            if (emit) a_->ins(cmp, rip(Str(k16)), reg(x));
        } else {
            if (!vecExpr(*first, d, env) || !vecExpr(*second, d + 1, env)) return false;
            if (emit) a_->ins(cmp, reg(x1), reg(x));
        }
        const Expr &yes = swap ? q->elseArm() : q->thenArm(), &no = swap ? q->thenArm() : q->elseArm();
        if (!vecExpr(yes, d + 1, env)) return false;
        if (emit) a_->ins("pand", reg(x), reg(x1));
        if (!vecExpr(no, d + 2, env)) return false;
        if (emit) { a_->ins("pandn", reg(x2), reg(x)); a_->ins("por", reg(x1), reg(x)); }
        return true;
    }
    const Binary *b = dynamic_cast<const Binary *>(&e);
    if (b == nullptr || !whole4) return false;
    switch (b->op()) {
    case BinOp::Add: case BinOp::Sub: case BinOp::BitAnd: case BinOp::BitOr: case BinOp::BitXor: {
        const char *op = b->op() == BinOp::Add ? "paddd" : b->op() == BinOp::Sub ? "psubd" :
                         b->op() == BinOp::BitAnd ? "pand" : b->op() == BinOp::BitOr ? "por" : "pxor";
        std::string k16;
        if (vecConstant(b->rhs(), k16)) {
            if (!vecExpr(b->lhs(), d, env)) return false;
            if (emit) a_->ins(op, rip(Str(k16)), reg(x));
            return true;
        }
        if (x1 == nullptr || !vecExpr(b->lhs(), d, env) || !vecExpr(b->rhs(), d + 1, env)) return false;
        if (emit) a_->ins(op, reg(x1), reg(x));
        return true;
    }
    case BinOp::Shl: case BinOp::Shr: {
        const Leaf k = leafOf(b->rhs());
        const Type *lt = b->lhs().type();
        if (!k.isImm || k.imm < 0 || k.imm > 31 || lt == nullptr || !lt->isInteger() || lt->size(target_) > 4) return false;
        if (!vecExpr(b->lhs(), d, env)) return false;
        // a short or a char is an int by the time it is shifted
        const bool sign = lt->size(target_) < 4 || lt->isSigned(target_);
        if (emit && k.imm != 0) a_->ins(b->op() == BinOp::Shl ? "pslld" : sign ? "psrad" : "psrld", imm(k.imm), reg(x));
        return true;
    }
    case BinOp::Mul: {
        if (x2 == nullptr) return false;
        // two short elements: their words with a zero word above each, and pmaddwd's sum of products is the product
        const Expr *side[2] = { &b->lhs(), &b->rhs() };
        VecElem el[2];
        for (int k = 0; k < 2; k++) {
            const Expr *s = side[k];
            const VecEnv *at = env;
            for (;;) {
                if (const Cast *c = dynamic_cast<const Cast *>(s)) {
                    if (c->type() == nullptr || !c->type()->isInteger() || c->type()->size(target_) != 4) break;
                    s = &c->value();
                    continue;
                }
                const Var *p = dynamic_cast<const Var *>(s);
                if (p == nullptr || !p->isLocal() || at == nullptr) break;
                const std::map<int, const Expr *>::const_iterator a = at->args.find(p->offset());
                if (a == at->args.end()) break;
                s = a->second;
                at = at->outer;
            }
            const VecElem one = vecElement(*s, at);
            if (one.ok && one.elem->isInteger() && one.elem->size(target_) == 2 && one.elem->isSigned(target_)) el[k] = one;
        }
        if (el[0].ok && el[1].ok) {
            if (!vecNote(el[0]) || !vecNote(el[1])) return false;
            if (emit) {
                a_->ins("pxor", reg(x2), reg(x2));
                for (int k = 0; k < 2; k++) {
                    const std::string at = v.base[el[k].array] + "," + v.idx + ",2";
                    const long long disp = (el[k].off + v.shift) * 2;
                    a_->ins("movq", disp == 0 ? mem(Str(at)) : mem(disp, Str(at)), reg(k == 0 ? x : x1));
                    a_->ins("punpcklwd", reg(x2), reg(k == 0 ? x : x1));
                }
                a_->ins("pmaddwd", reg(x1), reg(x));
            }
            return true;
        }
        // the low 32 bits of each product, from the two 32 by 32 to 64 multiplications SSE2 has
        if (!vecExpr(b->lhs(), d, env) || !vecExpr(b->rhs(), d + 1, env)) return false;
        if (emit) {
            const unsigned int low[4] = { 0xffffffffu, 0, 0xffffffffu, 0 };
            const std::string l = pooled(low, 16);
            a_->ins("movdqa", reg(x), reg(x2));
            a_->ins("pmuludq", reg(x1), reg(x2));
            a_->ins("psrlq", imm(32), reg(x));
            a_->ins("psrlq", imm(32), reg(x1));
            a_->ins("pmuludq", reg(x1), reg(x));
            a_->ins("pand", rip(Str(l)), reg(x2));
            a_->ins("psllq", imm(32), reg(x));
            a_->ins("por", reg(x2), reg(x));
        }
        return true;
    }
    default:
        return false;
    }
}

// Called by the walker once the loop's first clause is written: the loop over the elements four at a time, where
// it is one this can take, which leaves the counter at the first element the loop as written must still do.
void X86_64Linux::loopAhead(const For &n) { vecLoop(n, true); }

// The step of a counted loop: i++, ++i, i += 1.
bool X86_64Linux::stepsByOne(const Expr &step, int offset) const {
    if (const Postfix *p = dynamic_cast<const Postfix *>(&step)) {
        const Var *t = dynamic_cast<const Var *>(&p->target());
        return t != nullptr && t->isLocal() && t->offset() == offset && p->increment() && p->step() == 1;
    }
    if (const Assign *a = dynamic_cast<const Assign *>(&step)) {
        const Var *t = dynamic_cast<const Var *>(&a->target());
        const Binary *sum = dynamic_cast<const Binary *>(&a->value());
        const Var *self = sum != nullptr && sum->op() == BinOp::Add ? dynamic_cast<const Var *>(&sum->lhs()) : nullptr;
        return t != nullptr && t->isLocal() && t->offset() == offset && self != nullptr && self->isLocal() &&
               self->offset() == offset && leafOf(sum->rhs()).isImm && leafOf(sum->rhs()).imm == 1;
    }
    return false;
}

// **A short loop of a known count written out turn by turn** (-O2): `for (k = 2; k < 18; k++) s += a[k] * b[k * 16 + j];`
// is its body sixteen times, k a constant in each - so what is indexed by k is at a displacement, and nothing
// counts or tests. Up to sixteen turns of a body of expression statements that does not write the counter; the
// counter is still given each turn's value where it lives (the optimizer drops the ones nothing reads) and the
// value it leaves with. Not a loop taken four elements a turn, and never under -g.
bool X86_64Linux::loopInFull(const For &n) {
    if (optLevel_ < 2 || !optimizing() || lineSource() != nullptr || inPlace_ || !planned_ || fnVolatile_) return false;
    if (n.init() == nullptr || n.cond() == nullptr || n.step() == nullptr || !constOf_.empty()) return false;
    const ExprStmt *first = dynamic_cast<const ExprStmt *>(n.init());
    const Assign *set = first != nullptr ? dynamic_cast<const Assign *>(&first->expr()) : nullptr;
    const Var *k = set != nullptr ? dynamic_cast<const Var *>(&set->target()) : nullptr;
    if (k == nullptr || !k->isLocal() || k->type() == nullptr || !k->type()->isInteger() ||
        k->type()->size(target_) != 4 || !k->type()->isSigned(target_))
        return false;
    const std::map<int, LocalUse>::const_iterator u = uses_.find(k->offset());
    if (u == uses_.end() || u->second.addressed || u->second.size != 4 || u->second.floating || u->second.pointer) return false;
    const Leaf from = leafOf(set->value());
    const Binary *c = dynamic_cast<const Binary *>(n.cond());
    if (!from.isImm || c == nullptr || (c->op() != BinOp::Lt && c->op() != BinOp::Le)) return false;
    const Var *tested = dynamic_cast<const Var *>(&c->lhs());
    const Leaf to = leafOf(c->rhs());
    if (tested == nullptr || !tested->isLocal() || tested->offset() != k->offset() || !to.isImm) return false;
    if (!stepsByOne(*n.step(), k->offset())) return false;
    const long long turns = to.imm - from.imm + (c->op() == BinOp::Le ? 1 : 0);
    if (turns < 2 || turns > 16) return false;
    struct Plain {
        static bool expressions(const Stmt &s) {
            if (const Block *b = dynamic_cast<const Block *>(&s)) {
                for (const StmtPtr &one : b->body()) if (!expressions(*one)) return false;
                return true;
            }
            return dynamic_cast<const ExprStmt *>(&s) != nullptr;
        }
    };
    if (!Plain::expressions(n.body())) return false;
    InlineScan scan;
    scan.watch = k->offset();
    scan.scan(n.body());
    if (scan.bad || scan.written || scan.nodes == 0 || scan.nodes * turns > 640) return false;
    if (vecLoop(n, false)) return false;
    const char *r = regFor(*k);
    for (long long t = 0; t <= turns; t++) {
        const long long now = from.imm + t;
        if (r == nullptr)  a_->ins("movl", imm(now), mem(-k->offset(), "%rbp"));
        else if (now >= 0) a_->ins("mov", imm(now), reg(narrower(r, 4)));
        else               a_->ins("mov", imm(now), reg(r));
        if (t == turns) break;
        constOf_[k->offset()] = now;
        n.body().accept(*this);
        constOf_.clear();
    }
    return true;
}

// Whether the loop is one to take four elements a turn - and, with `write`, that loop written.
bool X86_64Linux::vecLoop(const For &n, bool write) {
    if (optLevel_ < 2 || !optimizing() || lineSource() != nullptr || inPlace_ || !planned_ || fnVolatile_) return false;
    if (n.cond() == nullptr || n.step() == nullptr) return false;
    struct Plain {
        // a local int whose address is never formed
        static bool var(const X86_64Linux &g, const Var *v) {
            if (v == nullptr || !v->isLocal() || v->type() == nullptr || !v->type()->isInteger() ||
                v->type()->size(g.target_) != 4)
                return false;
            const std::map<int, LocalUse>::const_iterator u = g.uses_.find(v->offset());
            return u != g.uses_.end() && !u->second.addressed && u->second.size == 4 && !u->second.floating && !u->second.pointer;
        }
    };
    // the test: i < n or i <= n, both signed ints
    const Binary *c = dynamic_cast<const Binary *>(n.cond());
    if (c == nullptr || (c->op() != BinOp::Lt && c->op() != BinOp::Le)) return false;
    const Var *i = dynamic_cast<const Var *>(&c->lhs());
    if (!Plain::var(*this, i) || !i->type()->isSigned(target_)) return false;
    const Leaf bound = leafOf(c->rhs());
    const Var *limit = bound.isImm ? nullptr : dynamic_cast<const Var *>(&c->rhs());
    if (!bound.isImm) {
        if (limit == nullptr || limit->type() == nullptr || !limit->type()->isInteger() ||
            limit->type()->size(target_) != 4 || !limit->type()->isSigned(target_))
            return false;
        if (limit->isLocal() && (!Plain::var(*this, limit) || limit->offset() == i->offset())) return false;
    }
    if (!stepsByOne(*n.step(), i->offset())) return false;
    // the body: one statement, an assignment
    const Stmt *s = &n.body();
    for (;;) {
        const Block *b = dynamic_cast<const Block *>(s);
        if (b == nullptr) break;
        if (b->body().size() != 1) return false;
        s = b->body()[0].get();
    }
    const ExprStmt *es = dynamic_cast<const ExprStmt *>(s);
    const Assign *as = es != nullptr ? dynamic_cast<const Assign *>(&es->expr()) : nullptr;
    if (as == nullptr || as->target().type() == nullptr || as->value().type() == nullptr) return false;

    Vec v;
    vec_ = &v;
    struct Done { Vec **slot; ~Done() { *slot = nullptr; } } done = { &vec_ };
    v.iOff = i->offset();
    const Expr *value = nullptr;
    VecElem to;
    const Var *sum = dynamic_cast<const Var *>(&as->target());
    if (sum != nullptr) {
        // s += e, s a local of 32 bits: the lanes' sums added to it after the loop
        if (!Plain::var(*this, sum) || sum->offset() == i->offset() || (limit != nullptr && limit->isLocal() && limit->offset() == sum->offset()))
            return false;
        const Expr *e = &as->value();
        while (const Cast *k = dynamic_cast<const Cast *>(e)) {
            if (k->type() == nullptr || !k->type()->isInteger() || k->type()->size(target_) != 4 ||
                k->value().type() == nullptr || !k->value().type()->isInteger() || k->value().type()->size(target_) != 4)
                return false;
            e = &k->value();
        }
        const Binary *b = dynamic_cast<const Binary *>(e);
        if (b == nullptr || b->op() != BinOp::Add || b->type() == nullptr || !b->type()->isInteger() || b->type()->size(target_) != 4) return false;
        const Expr *self = &b->lhs();
        value = &b->rhs();
        for (int turn = 0; turn < 2; turn++) {
            const Expr *x = self;
            while (const Cast *k = dynamic_cast<const Cast *>(x)) {
                if (k->type() == nullptr || !k->type()->isInteger() || k->type()->size(target_) != 4) break;
                x = &k->value();
            }
            const Var *sv = dynamic_cast<const Var *>(x);
            if (sv != nullptr && sv->isLocal() && sv->offset() == sum->offset()) break;
            if (turn == 1) return false;
            self = &b->rhs();
            value = &b->lhs();
        }
        v.reduce = true;
        v.sOff = sum->offset();
        v.kind = 0;
    } else {
        // a[i + c] = e
        to = vecElement(as->target(), nullptr);
        if (!to.ok || isX87(to.elem)) return false;
        const int size = to.elem->size(target_);
        if (to.elem->isInteger() && size == 4) v.kind = 0;
        else if (to.elem->isFloating() && genKind(to.elem) == Kind::Float) v.kind = 1;
        else if (to.elem->isFloating() && genKind(to.elem) == Kind::Double) v.kind = 2;
        else return false;
        v.hasStore = true;
        v.storeArray = to.array;
        v.storeOff = to.off;
        v.arrays.push_back(to.array);
        value = &as->value();
        const Type *vt = value->type();
        if (v.kind == 0 ? !(vt->isInteger() && vt->size(target_) <= 4) : !(vt->isFloating() && !isX87(vt) && genKind(vt) == genKind(to.elem)))
            return false;
    }
    const int lanes = v.kind == 2 ? 2 : 4;
    const int back = c->op() == BinOp::Lt ? lanes : lanes - 1;
    if (bound.isImm && (bound.imm - back - lanes < -2147483647LL || bound.imm > 2147483647LL)) return false;
    v.emit = false;
    if (!vecExpr(*value, 0, nullptr)) return false;

    // registers: the counter's own or rcx, rdx for the limit, the arrays' addresses in what a call may change
    static const char *const kMsFree[] = { "%r8", "%r9", "%r10", "%r11", "%rax" };
    static const char *const kSysVFree[] = { "%r8", "%r9", "%r10", "%r11", "%rax", "%rsi", "%rdi" };
    const bool ms = abi_.shadowBytes > 0;
    const char *const *freeRegs = ms ? kMsFree : kSysVFree;
    const std::size_t freeCount = ms ? 5 : 7;
    std::size_t used = 0;
    for (const std::string &name : v.arrays) {
        const std::map<std::string, const char *>::const_iterator g = globalReg_.find(name);
        if (g != globalReg_.end()) { v.base[name] = g->second; continue; }
        if (used == freeCount) return false;
        v.base[name] = freeRegs[used++];
    }
    if (!write) return true;

    v.emit = true;
    const int id = nextLabel();
    const std::string body = label("four", id), test = label("fours", id);
    const char *ir = regFor(*i);
    if (ir == nullptr) a_->ins("movslq", mem(-i->offset(), "%rbp"), reg("%rcx"));
    v.idx = ir != nullptr ? ir : "%rcx";
    if (!bound.isImm) {
        if (const char *r = limit->isLocal() ? regFor(*limit) : nullptr) a_->ins("mov", reg(r), reg("%rdx"));
        else if (limit->isLocal()) a_->ins("movslq", mem(-limit->offset(), "%rbp"), reg("%rdx"));
        else                       a_->ins("movslq", rip(limit->name()), reg("%rdx"));
        a_->ins("sub", imm(back + lanes), reg("%rdx"));      // the last counter from which two turns fit
    }
    for (const std::string &name : v.arrays)
        if (globalReg_.find(name) == globalReg_.end()) a_->ins("lea", rip(name), reg(v.base[name]));
    if (v.reduce) a_->ins("pxor", reg(kVecSum), reg(kVecSum));
    // the loop takes two turns a time - the second on the elements after the first's - and one turn more follows
    // it where that many elements are left
    const std::string last = label("fourth", id);
    jump(test);
    alignLoop();
    defineLabel(body);
    for (int turn = 0; turn < 3; turn++) {
        if (turn == 2) {
            a_->ins("add", imm(2 * lanes), reg(v.idx));
            defineLabel(test);
            if (bound.isImm) a_->ins("cmp", imm(bound.imm - back - lanes), reg(v.idx));
            else             a_->ins("cmp", reg("%rdx"), reg(v.idx));
            a_->ins("jle", lbl(body));
            if (bound.isImm) a_->ins("cmp", imm(bound.imm - back), reg(v.idx));
            else {
                a_->ins("add", imm(lanes), reg("%rdx"));
                a_->ins("cmp", reg("%rdx"), reg(v.idx));
            }
            a_->ins("jg", lbl(last));
        }
        v.shift = turn == 1 ? lanes : 0;
        vecExpr(*value, 0, nullptr);
        if (v.reduce) a_->ins("paddd", reg(kVecReg[0]), reg(kVecSum));
        else {
            const int size = to.elem->size(target_);
            const std::string at = v.base[to.array] + "," + v.idx + "," + std::to_string(size);
            const long long disp = (to.off + v.shift) * size;
            a_->ins(v.kind == 0 ? "movdqu" : "movups", reg(kVecReg[0]), disp == 0 ? mem(Str(at)) : mem(disp, Str(at)));
        }
    }
    a_->ins("add", imm(lanes), reg(v.idx));
    defineLabel(last);
    if (ir == nullptr) a_->ins("movl", reg("%ecx"), mem(-i->offset(), "%rbp"));
    if (v.reduce) {
        // the four lanes into one, and that onto the sum
        a_->ins("movdqa", reg(kVecSum), reg(kVecReg[0]));
        a_->ins("psrldq", imm(8), reg(kVecReg[0]));
        a_->ins("paddd", reg(kVecReg[0]), reg(kVecSum));
        a_->ins("movdqa", reg(kVecSum), reg(kVecReg[0]));
        a_->ins("psrldq", imm(4), reg(kVecReg[0]));
        a_->ins("paddd", reg(kVecReg[0]), reg(kVecSum));
        a_->ins("movd", reg(kVecSum), reg("%eax"));
        if (const char *r = regFor(*sum)) {
            a_->ins("add", reg("%eax"), reg(narrower(r, 4)));
            canonicaliseIn(sum->type(), r);
        } else a_->ins("addl", reg("%eax"), mem(-sum->offset(), "%rbp"));
    }
    return true;
}
