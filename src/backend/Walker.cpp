#include "Walker.h"

#include "../Source.h"

void Walker::markLine(const Stmt &n) { markLine(n.pos()); }

void Walker::markLine(std::size_t pos) {
    if (lines_ == nullptr) return;

    if (pos == 0) return;
    Source::Place at = lines_->locate(pos);
    std::size_t before = emittedSize();
    emitLoc(at.file + 1, at.line, at.column);

    notCode_ += emittedSize() - before;
}

void Walker::markClosingBrace(const Stmt &body) {
    if (!marksClosingBrace()) return;
    if (const Block *b = dynamic_cast<const Block *>(&body)) markLine(b->endPos());
}

void Walker::markBackEdge(const Stmt &body, std::size_t loopPos) {
    if (!marksBackEdge() || lines_ == nullptr) return;
    const Block *b = dynamic_cast<const Block *>(&body);
    markLine(b != nullptr && b->endPos() != 0 ? b->endPos() : loopPos);
}

std::size_t Walker::openingBrace(std::size_t pos) const {
    if (lines_ == nullptr) return pos;
    const std::string &text = lines_->text();
    int depth = 0;
    for (std::size_t at = pos; at < text.size(); at++) {
        const char c = text[at];
        if (c == '(') depth++;
        else if (c == ')') depth--;
        else if (c == ';' && depth == 0) return pos;
        else if (c == '{' && depth == 0) return at;
    }
    return pos;
}

void Walker::visit(const ExprStmt &n) { markLine(n); n.expr().accept(*this); }

void Walker::resetBlocks(const std::vector<int> &parents) {
    blocks_.clear();
    marks_.clear();
    notCode_ = 0;
    for (std::size_t i = 0; i < parents.size(); i++) {
        DwarfBlock b;
        b.parent = parents[i];
        blocks_.push_back(b);
    }
}

void Walker::openBlock(int scope) {
    if (lines_ == nullptr || scope <= 0) return;
    if (static_cast<std::size_t>(scope) >= blocks_.size()) return;
    std::size_t before = emittedSize();
    blocks_[scope].begin = label("blk.b", scope);
    defineBlockLabel(blocks_[scope].begin);
    notCode_ += emittedSize() - before;
    Mark m;
    m.size = emittedSize();
    m.notCode = notCode_;
    marks_.push_back(m);
}

void Walker::closeBlock(int scope) {
    if (lines_ == nullptr || scope <= 0) return;
    if (static_cast<std::size_t>(scope) >= blocks_.size()) return;
    if (marks_.empty()) return;
    Mark m = marks_.back();
    marks_.pop_back();
    bool code = (emittedSize() - m.size) > (notCode_ - m.notCode);

    std::size_t before = emittedSize();
    blocks_[scope].end = label("blk.e", scope);
    defineBlockLabel(blocks_[scope].end);
    notCode_ += emittedSize() - before;

    if (!code) {
        blocks_[scope].begin.clear();
        blocks_[scope].end.clear();
    }
}

void Walker::visit(const Block &n) {
    markLine(n);
    openBlock(n.scope());
    for (const StmtPtr &s : n.body()) s->accept(*this);
    closeBlock(n.scope());
}

void Walker::visit(const If &n) {
    markLine(n);
    int id = nextLabel();
    genTruth(n.cond());
    if (n.elseArm()) {
        branchIfZero(label("else", id));
        n.thenArm().accept(*this);
        jump(label("end", id));
        defineLabel(label("else", id));
        n.elseArm()->accept(*this);
    } else {
        branchIfZero(label("end", id));
        n.thenArm().accept(*this);
    }
    defineLabel(label("end", id));
}

void Walker::visit(const While &n) {
    markLine(n);
    int id = nextLabel();
    // **The test at the bottom, under -O** (1.30): one branch a turn, not two - the loop is entered by a jump to its
    // test, which `continue` goes to as well.
    if (optimizing()) {
        jumps_.push_back({ label("end", id), label("test", id) });
        jump(label("test", id));
        alignLoop();
        defineLabel(label("begin", id));
        n.body().accept(*this);
        markClosingBrace(n.body());
        defineLabel(label("test", id));
        markLine(n);
        genTruth(n.cond());
        branchIfNotZero(label("begin", id));
        alignAfterLoop();
        defineLabel(label("end", id));
        jumps_.pop_back();
        return;
    }
    jumps_.push_back({ label("end", id), label("begin", id) });
    defineLabel(label("begin", id));
    genTruth(n.cond());
    branchIfZero(label("end", id));
    n.body().accept(*this);
    markClosingBrace(n.body());
    markBackEdge(n.body(), n.pos());
    jump(label("begin", id));
    defineLabel(label("end", id));
    jumps_.pop_back();
}

void Walker::visit(const For &n) {
    markLine(n);

    openBlock(n.scope());
    int id = nextLabel();
    jumps_.push_back({ label("end", id), label("step", id) });

    if (n.init()) n.init()->accept(*this);
    // the test at the bottom, under -O (see While): the step falls into it
    if (optimizing() && n.cond()) {
        if (loopInFull(n)) {
            closeBlock(n.scope());
            jumps_.pop_back();
            return;
        }
        loopAhead(n);
        jump(label("test", id));
        alignLoop();
        defineLabel(label("begin", id));
        n.body().accept(*this);
        defineLabel(label("step", id));
        if (n.step()) {
            markLine(n);
            n.step()->accept(*this);
        }
        defineLabel(label("test", id));
        markLine(n);
        genTruth(*n.cond());
        branchIfNotZero(label("begin", id));
        alignAfterLoop();
        defineLabel(label("end", id));
        closeBlock(n.scope());
        jumps_.pop_back();
        return;
    }
    defineLabel(label("begin", id));
    if (n.cond()) {

        markLine(n);
        genTruth(*n.cond());
        branchIfZero(label("end", id));
    }
    n.body().accept(*this);
    // cl's loop jumps back from the brace, so the brace gets an instruction of its own here - at -O0, where the code is
    // the source's; under -O the brace's line goes on the step, so that -g changes no instruction (1.63).
    if (lines_ != nullptr && marksClosingBrace() && !optimizing() && dynamic_cast<const Block *>(&n.body()) != nullptr) {
        markClosingBrace(n.body());
        jump(label("step", id));
    }
    defineLabel(label("step", id));
    if (n.step()) {
        markLine(n);
        n.step()->accept(*this);
    } else markBackEdge(n.body(), n.pos());
    jump(label("begin", id));
    defineLabel(label("end", id));
    closeBlock(n.scope());

    jumps_.pop_back();
}

void Walker::visit(const DoWhile &n) {
    markLine(n);
    int id = nextLabel();
    jumps_.push_back({ label("end", id), label("step", id) });

    if (optimizing()) alignLoop();
    defineLabel(label("begin", id));
    n.body().accept(*this);
    defineLabel(label("step", id));
    // the condition after the body's `}`, on its line: `} while (c);`
    if (dynamic_cast<const Block *>(&n.body()) != nullptr) markBackEdge(n.body(), 0);
    genTruth(n.cond());
    branchIfNotZero(label("begin", id));
    if (optimizing()) alignAfterLoop();
    defineLabel(label("end", id));

    jumps_.pop_back();
}

void Walker::visit(const Switch &n) {
    markLine(n);
    int id = nextLabel();

    n.cond().accept(*this);
    // The cases are named by this walk of the switch as well as by their own ids: a body walked in place at -O2 is
    // walked once a call, and a second call in one function defined its case labels twice (1.28).
    const int outer = switch_;
    switch_ = id;
    for (const Case *c : n.cases())
        caseBranch(c->value(), caseLabel(*c));
    jump(n.defaultCase() ? caseLabel(*n.defaultCase()) : label("end", id));

    jumps_.push_back({ label("end", id), "" });
    n.body().accept(*this);
    jumps_.pop_back();
    switch_ = outer;
    defineLabel(label("end", id));
}

std::string Walker::caseLabel(const Case &n) const {
    return label(n.isDefault() ? "default" : "case", switch_) + "_" + std::to_string(n.id());
}

void Walker::visit(const Case &n) {
    markLine(n);
    defineLabel(caseLabel(n));
    n.body().accept(*this);
}

void Walker::visit(const Goto &n) { markLine(n); jump(userLabel(n.label())); }

void Walker::visit(const Label &n) {
    markLine(n);
    defineLabel(userLabel(n.name()));
    n.body().accept(*this);
}

void Walker::visit(const Conditional &n) {
    int id = nextLabel();
    genTruth(n.cond());
    branchIfZero(label("else", id));
    n.thenArm().accept(*this);
    jump(label("end", id));
    defineLabel(label("else", id));
    n.elseArm().accept(*this);
    defineLabel(label("end", id));
}

void Walker::visit(const Comma &n) {
    n.left().accept(*this);
    n.right().accept(*this);
}

void Walker::visit(const Break &n) { markLine(n); jump(jumps_.back().brk); }

void Walker::visit(const AsmStmt &n) { markLine(n); inlineAsm(n.text()); }

void Walker::visit(const Continue &n) {
    markLine(n);
    for (std::size_t i = jumps_.size(); i-- > 0;) {
        if (!jumps_[i].cont.empty()) {
            jump(jumps_[i].cont);
            return;
        }
    }
}

// ---- LocalScan (1.30) -------------------------------------------------------
bool returnsTwiceName(const std::string &name) {
    std::size_t at = 0;
    while (at < 2 && at < name.size() && name[at] == '_') at++;
    static const char *const kNames[] = { "setjmp", "setjmpex", "sigsetjmp", "savectx", "vfork", "getcontext" };
    for (const char *k : kNames)
        if (name.compare(at, std::string::npos, k) == 0) return true;
    return false;
}

void LocalScan::scan(const Function &fn) {
    slots.clear();
    globalArrays.clear();
    maxArgs = 0;
    hasCall = hasLoop = returnsTwice = false;
    depth_ = forced_ = 0;
    fn.body().accept(*this);
    // A parameter is written once on entry, whatever the body does with it.
    for (const Param &p : fn.params()) {
        std::map<int, LocalUse>::iterator it = slots.find(p.offset);
        if (it == slots.end()) continue;
        const Type *t = p.type;
        if (t == nullptr || t->isStructOrUnion() || t->isArray() || t->size(target_) != it->second.size ||
            t->isFloating() != it->second.floating)
            it->second.addressed = true;
        else
            it->second.weight += 1;
    }
}

void LocalScan::note(const Var &v, int times) {
    if (!v.isLocal()) return;
    LocalUse &u = slots[v.offset()];
    const Type *t = v.type();
    if (forced_ > 0 || t == nullptr || t->isStructOrUnion() || t->isArray() || t->isFunction() || t->isVoid()) {
        u.addressed = true;
        return;
    }
    const int size = t->size(target_);
    const bool sign = !t->isFloating() && !t->isPointer() && t->isSigned(target_);
    if (u.size != 0 && (u.size != size || u.isSigned != sign || u.floating != t->isFloating() || u.pointer != t->isPointer()))
        u.addressed = true;     // two kinds of variable on one slot
    u.size = size;
    u.isSigned = sign;
    u.floating = t->isFloating();
    u.pointer = t->isPointer();
    u.weight += static_cast<long>(times) << (depth_ > 4 ? 12 : 3 * depth_);
}

void LocalScan::visit(const Var &n) {
    note(n, 1);
    if (!n.isLocal() && n.type() != nullptr && n.type()->isArray())
        globalArrays[n.name()] += 1L << (depth_ > 4 ? 12 : 3 * depth_);
}

void LocalScan::address(const Expr &e) {
    if (const Var *v = dynamic_cast<const Var *>(&e)) {
        if (v->isLocal()) slots[v->offset()].addressed = true;
        return;
    }
    if (const Unary *u = dynamic_cast<const Unary *>(&e)) {
        if (u->op() == '*') { u->operand().accept(*this); return; }
    }
    if (const MemberAccess *m = dynamic_cast<const MemberAccess *>(&e)) { address(m->object()); return; }
    if (dynamic_cast<const StrLit *>(&e) != nullptr) return;
    if (dynamic_cast<const Call *>(&e) != nullptr || dynamic_cast<const Conditional *>(&e) != nullptr) {
        e.accept(*this);
        return;
    }
    forced_++;
    e.accept(*this);
    forced_--;
}

void LocalScan::visit(const Assign &n) {
    const Var *v = dynamic_cast<const Var *>(&n.target());
    if (v != nullptr && v->isLocal() && n.type() != nullptr && !n.type()->isStructOrUnion() && v->type() != nullptr &&
        v->type()->size(target_) == n.type()->size(target_) && v->type()->isFloating() == n.type()->isFloating())
        note(*v, 1);
    else
        address(n.target());
    n.value().accept(*this);
}

void LocalScan::visit(const Unary &n) {
    if (n.op() == '&') { address(n.operand()); return; }
    n.operand().accept(*this);
}

void LocalScan::visit(const Postfix &n) {
    const Var *v = dynamic_cast<const Var *>(&n.target());
    if (v != nullptr && v->isLocal() && v->type() != nullptr && n.type() != nullptr &&
        v->type()->size(target_) == n.type()->size(target_) && v->type()->isFloating() == n.type()->isFloating())
        note(*v, 2);
    else
        address(n.target());
}

void LocalScan::visit(const Call &n) {
    hasCall = true;
    if (n.args().size() > maxArgs) maxArgs = n.args().size();
    if (n.callee() != nullptr) n.callee()->accept(*this);
    else if (returnsTwiceName(n.name())) returnsTwice = true;
    for (const ExprPtr &a : n.args()) a->accept(*this);
}

void LocalScan::visit(const While &n) {
    hasLoop = true;
    depth_++;
    n.cond().accept(*this);
    n.body().accept(*this);
    depth_--;
}

void LocalScan::visit(const For &n) {
    hasLoop = true;
    if (n.init()) n.init()->accept(*this);
    depth_++;
    if (n.cond()) n.cond()->accept(*this);
    if (n.step()) n.step()->accept(*this);
    n.body().accept(*this);
    depth_--;
}

void LocalScan::visit(const DoWhile &n) {
    hasLoop = true;
    depth_++;
    n.body().accept(*this);
    n.cond().accept(*this);
    depth_--;
}
