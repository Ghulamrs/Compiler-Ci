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
        { "%r11", "%r11d", "%r11w", "%r11b" },
    };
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
        if (v->isLocal()) a_->ins("lea", mem(-(v->offset() + inlineBase_), "%rbp"), reg("%rax"));
        else              a_->ins("lea", rip(v->name()), reg("%rax"));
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

    if (isX87(t))                    { a_->ins("fldt", mem("%rax")); return; }
    if (genKind(t) == Kind::Float)   { a_->ins("movss", mem("%rax"), reg("%xmm0")); return; }
    if (genKind(t) == Kind::Double)  { a_->ins("movsd", mem("%rax"), reg("%xmm0")); return; }

    int sz = t->size(target_);
    bool sign = t->isSigned(target_);
    if (sz == 1)      a_->ins(sign ? "movsbq" : "movzbq", mem("%rax"), reg("%rax"));
    else if (sz == 2) a_->ins(sign ? "movswq" : "movzwq", mem("%rax"), reg("%rax"));
    else if (sz == 4) if (sign) a_->ins("movslq", mem("%rax"), reg("%rax")); else a_->ins("movl", mem("%rax"), reg("%eax"));
    else              a_->ins("movq", mem("%rax"), reg("%rax"));
}

void X86_64Linux::store(const Type *t) {
    const char *at = abi_.scratch;
    if (isX87(t))                   { a_->ins("fstpt", mem(at)); return; }
    if (genKind(t) == Kind::Float)  { a_->ins("movss", reg("%xmm0"), mem(at)); return; }
    if (genKind(t) == Kind::Double) { a_->ins("movsd", reg("%xmm0"), mem(at)); return; }

    switch (t->size(target_)) {
    case 1: a_->ins("movb", reg("%al"), mem(at)); return;
    case 2: a_->ins("movw", reg("%ax"), mem(at)); return;
    case 4: a_->ins("movl", reg("%eax"), mem(at)); return;
    default: a_->ins("movq", reg("%rax"), mem(at)); return;
    }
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
    genAddr(n);
    load(n.type());
}

void X86_64Linux::visit(const StrLit &n) { genAddr(n); }

void X86_64Linux::visit(const MemberAccess &n) {
    if (n.isBitField()) {
        bitFieldUnitAddr(n);
        bitFieldExtract(n);
        return;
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
    if (n.op() == '-' && n.type()->isFloating()) {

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
static bool returnsTwiceName(const std::string &name) {
    std::size_t at = 0;
    while (at < 2 && at < name.size() && name[at] == '_') at++;
    static const char *const kNames[] = { "setjmp", "setjmpex", "sigsetjmp", "savectx", "vfork", "getcontext" };
    for (const char *k : kNames)
        if (name.compare(at, std::string::npos, k) == 0) return true;
    return false;
}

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

    if (swapped) a_->ins(std::string("ucomi") + sfx, reg("%xmm0"), reg("%xmm1"));
    else         a_->ins(std::string("ucomi") + sfx, reg("%xmm1"), reg("%xmm0"));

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

    const Type *t = n.lhs().type();
    const char *a = acc(t);
    const char *d = rhs(t);
    bool sign = t->isSigned(target_);
    bool wide = t->size(target_) == 8;

    switch (n.op()) {
    case BinOp::Add: a_->ins("add", reg(d), reg(a)); canonicalise(n.type()); return;
    case BinOp::Sub: a_->ins("sub", reg(d), reg(a)); canonicalise(n.type()); return;
    case BinOp::Mul: a_->ins("imul", reg(d), reg(a)); canonicalise(n.type()); return;
    case BinOp::BitAnd: a_->ins("and", reg(d), reg(a)); canonicalise(n.type()); return;
    case BinOp::BitOr:  a_->ins("or", reg(d), reg(a)); canonicalise(n.type()); return;
    case BinOp::BitXor: a_->ins("xor", reg(d), reg(a)); canonicalise(n.type()); return;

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
    a_->ins("cmp", reg(d), reg(a));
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
    std::vector<const Call *> calls;
    void scan(const Node &n) { n.accept(*this); }

    void visit(const Num &) override { nodes++; }
    void visit(const Var &) override { nodes++; }
    void visit(const StrLit &) override { nodes++; }
    void visit(const VaStart &) override { bad = true; }
    void visit(const VaArg &) override { bad = true; }
    void visit(const Assign &n) override { nodes++; scan(n.target()); scan(n.value()); }
    void visit(const Unary &n) override { nodes++; scan(n.operand()); }
    void visit(const Postfix &n) override { nodes++; scan(n.target()); }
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
bool X86_64Linux::mathInPlace(const Call &n) {
    if (!optimizing() || n.callee() != nullptr || n.args().size() != 1) return false;
    const bool isFabs = n.name() == "fabs", isSqrt = n.name() == "sqrt";
    const bool isAbs = n.name() == "abs" || n.name() == "labs";
    if ((!isFabs && !isSqrt && !isAbs) || bodies_.count(n.name()) != 0) return false;
    const Type *a = n.args()[0]->type();
    // **abs and labs are four instructions, no branch**: the sign spread over a register, xored in and taken off.
    if (isAbs) {
        const int size = a->size(target_);
        if (!a->isInteger() || !a->isSigned(target_) || (size != 4 && size != 8) || n.type()->size(target_) != size)
            return false;
        n.args()[0]->accept(*this);
        const char *v = size == 8 ? "%rax" : "%eax", *s = size == 8 ? "%rcx" : "%ecx";
        a_->ins("mov", reg(v), reg(s));
        a_->ins("sar", imm(size * 8 - 1), reg(s));
        a_->ins("xor", reg(s), reg(v));
        a_->ins("sub", reg(s), reg(v));
        canonicalise(n.type());
        return true;
    }
    if (isX87(a) || isX87(n.type()) || genKind(a) != Kind::Double || genKind(n.type()) != Kind::Double)
        return false;
    n.args()[0]->accept(*this);
    if (isFabs) {
        a_->ins("movabs", imm(0x7fffffffffffffffLL), reg("%rax"));
        a_->ins("movq", reg("%rax"), reg("%xmm1"));
        a_->ins("andpd", reg("%xmm1"), reg("%xmm0"));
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
    a_->ins("mov", imm(0), reg("%rax"));
    a_->ins("call", lbl(n.name()));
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

    int stackAt = 16 + abi_.shadowBytes;
    bool byRef = abi_.aggregatesByReference;
    for (std::size_t i = 0; i < ps.size(); i++) {
        const Type *pt = ps[i].type;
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
                if (left >= 8) {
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
        if (ps[i].type->isFloating()) {
            a_->ins("movsd", reg(abi_.sseRegs[takeSlot(true, ints, sses)]), reg("%xmm0"));
        } else {
            a_->ins("mov", reg(abi_.intRegs[takeSlot(false, ints, sses)]), reg("%rax"));
        }
        storeAt(ps[i].type, ps[i].offset);
    }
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
    a_->ins("mov", reg("%rbp"), reg("%rsp"));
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
