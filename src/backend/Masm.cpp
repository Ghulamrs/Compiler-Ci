#include "../Name.h"
#include "../Source.h"
#include "Masm.h"
#include "CodeView.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <ostream>
#include <set>
#include <string>
#include <vector>

namespace {

[[noreturn]] void give_up(const std::string &what, const std::string &why) {
    std::fprintf(stderr, "%s: masm: %s\n  for: %s\n", program::kName, why.c_str(),
                 what.c_str());
    std::exit(1);
}

// **The words ml64 reserves** (c90 1.22, the mending plan's WP2.4, item C4): the list ml64 itself gave - see
// MasmReservedWords.inc. Before, 337 of them were listed here, and a C name among the rest - `str`, `code`,
// `option`, `frame`, `addr`, `echo`, `repeat` - stopped ml64 with "syntax error". The list says which names are
// given up, which are registers' and which clash with a word the file writes (see spelt). Made once, in the
// initialiser of a static - cpp11 compiles on threads, and its copy of this is the same.
std::set<std::string> masmReservedWords() {
    static const char kWords[] =
#include "MasmReservedWords.inc"
        ;
    std::set<std::string> words;
    std::string w;
    for (const char *p = kWords;; ++p) {
        if (*p == ' ' || *p == 0) { if (!w.empty()) words.insert(w); w.clear(); if (*p == 0) break; }
        else w += *p;
    }
    return words;
}

const std::set<std::string> &masmReserved() {
    static const std::set<std::string> words = masmReservedWords();
    return words;
}

std::string lowered(const std::string &name) {
    std::string lower;
    for (char c : name) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower;
}

// **A C name is held in the text until the whole file is written** (1.22, corrected after Fable 5.2's review of
// WP2.4): mangle writes it between these two marks, and finishText, which has every chunk, settles it - see mangle.
const char kNameOpen = '\x01', kNameClose = '\x02';

// A name that could be a word of the assembler: letters, digits and `_` only. A C++ name (`?f@@YAHH@Z`) and an
// internal one (`$_L_3`) cannot be, and are written as they are.
bool plainName(const std::string &name) {
    if (name.empty() || std::isdigit(static_cast<unsigned char>(name[0]))) return false;
    for (char c : name)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') return false;
    return true;
}

// **The words a text writes as they are**, in lower case: every word outside a comment, a string and a held name -
// the instructions, registers, sizes and directives this file really has, and any symbol written without mangle.
// A word with a held name inside it (`$LNend$` and the name) is that symbol's, not a word. `.CODE`, `.DATA` and
// `.DATA?` are words of their own (`code` stays free), but they open the segments _TEXT, _DATA and _BSS.
void writtenWords(const std::string &text, std::set<std::string> &into) {
    std::string w;
    bool held = false, comment = false;
    char quote = 0;
    for (std::size_t i = 0; i <= text.size(); i++) {
        const char c = i < text.size() ? text[i] : '\n';
        const bool inWord = !comment && quote == 0 && c != '\n' &&
                            (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$' || c == '?' ||
                             c == '@' || c == '.' || c == kNameOpen || c == kNameClose);
        if (inWord) {
            if (c == kNameOpen || c == kNameClose) held = true;
            else w += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            continue;
        }
        if (!w.empty() && !held && !std::isdigit(static_cast<unsigned char>(w[0]))) {
            into.insert(w);
            if (w == ".code") into.insert("_text");
            else if (w == ".data") into.insert("_data");
            else if (w == ".data?") into.insert("_bss");
            else if (w == ".const") into.insert("const");
        }
        w.clear();
        held = false;
        if (c == '\n') { comment = false; quote = 0; }
        else if (comment) continue;
        else if (quote != 0) { if (c == quote) quote = 0; }
        else if (c == ';') comment = true;
        else if (c == '"' || c == '\'') quote = c;
    }
}

// **A word the file writes, that a symbol cannot also be**: one ml64 reserves; `section`, which GRIDE's masm
// reserves and ml64 does not (the CodeView records' `DW SECTION x`); and `_bss`, the segment `.DATA?` opens. Any other
// word the file writes - PRIVATE, NOKEYWORD - is one neither assembler minds as a name, and is left as it is.
bool clashesWithWritten(const std::string &lower) {
    return masmReserved().count(lower) != 0 || lower == "section" || lower == "_bss";
}

// **Only a word ml64 knows is given up** (measured after the sweep of the corrected compilers): in
// `OPTION NOKEYWORD:<...>` a word that is no keyword of ml64's is not ignored - ml64 may give up another word for
// it: `<push_back>` gives up PUSH, `<mov2>` and `<xxmov>` MOV, `<popq>` POP, `<v_option>` OPTION, `<r10x>` R10, and
// the file's own `push rax` is then a syntax error (`<amov>`, `<main>`, `<printf>` give up nothing; no rule was
// found). A listed word gives up itself alone - all of them at once lose a generated file no word. So a name is
// given up when MasmReservedWords.inc lists it, and `section`, GRIDE's masm's word, which gives up nothing in
// ml64 (each listed word was tried after it); any other name is written as it is and left out of the OPTION line.
bool givenUpByName(const std::string &lower) {
    return masmReserved().count(lower) != 0 || lower == "section";
}

// **A C name that is one of the registers xmm0-xmm15 is refused** (1.22, the mending plan's question Q3, as the
// user decided it): those sixteen are the registers compiled Windows code carries floating-point values in, which
// c90 writes. Every other register's name - `k1`, `ymm2`, `zmm31`, `cr0`, `xmm16`, and the general registers'
// `si`, `cl`, `sp` - is a name like any other word: neither back end writes those registers, and given up with
// OPTION NOKEYWORD, both ml64 and GRIDE's masm take them as names (measured in the review of WP2.4).
bool isRefusedRegister(const std::string &lower) {
    if (lower.size() < 4 || lower.size() > 5 || lower.compare(0, 3, "xmm") != 0) return false;
    if (lower.find_first_not_of("0123456789", 3) != std::string::npos) return false;
    if (lower.size() == 5 && lower[3] == '0') return false;                      // xmm01 is no register
    return std::stoi(lower.substr(3)) <= 15;
}

int registerNumber(const std::string &r, int *bits) {
    static const char *const k64[] = { "rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi" };
    static const char *const k32[] = { "eax","ecx","edx","ebx","esp","ebp","esi","edi" };
    for (int i = 0; i < 8; i++) {
        if (r == k64[i]) { *bits = 64; return i; }
        if (r == k32[i]) { *bits = 32; return i; }
    }
    if (r.size() < 2 || r[0] != 'r' || !std::isdigit(static_cast<unsigned char>(r[1]))) return -1;
    std::size_t k = 1;
    int n = 0;
    while (k < r.size() && std::isdigit(static_cast<unsigned char>(r[k]))) n = n * 10 + (r[k++] - '0');
    if (n < 8 || n > 15) return -1;
    if (k == r.size()) { *bits = 64; return n; }
    if (r.substr(k) == "d") { *bits = 32; return n; }
    return -1;
}

const char *ptrFor(int bytes) {
    switch (bytes) {
    case 1: return "BYTE PTR ";
    case 2: return "WORD PTR ";
    case 4: return "DWORD PTR ";
    case 8: return "QWORD PTR ";
    case 16: return "XMMWORD PTR ";
    default: return "";
    }
}

struct Rule {
    const char *att;
    const char *masm;
    int width;

};

const Rule kRules[] = {
    { "movb", "mov", 1 }, { "movw", "mov", 2 },
    { "movl", "mov", 4 }, { "movq", "mov", 8 },
    { "mov",  "mov", 0 }, { "movabs", "mov", 0 },
    { "movslq", "movsxd", 4 },
    { "movsbq", "movsx", 1 }, { "movswq", "movsx", 2 },

    { "movzbq", "movzx", 1 }, { "movzwq", "movzx", 2 },
    { "movzbl", "movzx", 1 }, { "movzwl", "movzx", 2 },

    { "lea", "lea", 0 },
    { "push", "push", 0 }, { "pop", "pop", 0 },

    { "add", "add", 0 }, { "sub", "sub", 0 }, { "imul", "imul", 0 },
    { "idiv", "idiv", 0 }, { "div", "div", 0 }, { "neg", "neg", 0 },
    { "and", "and", 0 }, { "or", "or", 0 }, { "orb", "or", 1 }, { "xor", "xor", 0 },
    { "shl", "shl", 0 }, { "shr", "shr", 0 }, { "sar", "sar", 0 },
    { "cmp", "cmp", 0 }, { "cdq", "cdq", 0 }, { "cqo", "cqo", 0 },
    { "addl", "add", 4 }, { "cmpl", "cmp", 4 }, { "testb", "test", 1 },

    { "call", "call", 0 }, { "ret", "ret", 0 },
    { "jmp", "jmp", 0 }, { "je", "je", 0 }, { "jne", "jne", 0 },
    { "jae", "jae", 0 }, { "jns", "jns", 0 },
    // What shorten() writes: `leave` for the epilogue pair, and `test` where a
    // comparison against zero is one instruction shorter.
    { "leave", "leave", 0 },
    { "test", "test", 0 }, { "testq", "test", 8 }, { "testl", "test", 4 },
    { "testw", "test", 2 },
    // The branches foldCompareBranch writes, reading a comparison by its flags.
    { "jl", "jl", 0 }, { "jge", "jge", 0 }, { "jle", "jle", 0 },
    { "jg", "jg", 0 }, { "jb", "jb", 0 }, { "jbe", "jbe", 0 },
    { "ja", "ja", 0 }, { "jp", "jp", 0 }, { "jnp", "jnp", 0 },

    { "sete", "sete", 0 }, { "setne", "setne", 0 },
    { "setl", "setl", 0 }, { "setle", "setle", 0 },
    { "setg", "setg", 0 }, { "setge", "setge", 0 },
    { "seta", "seta", 0 }, { "setae", "setae", 0 },
    { "setb", "setb", 0 }, { "setbe", "setbe", 0 },
    { "setp", "setp", 0 }, { "setnp", "setnp", 0 },

    { "movsd", "movsd", 8 }, { "movss", "movss", 4 },
    { "movapd", "movapd", 16 }, { "movaps", "movaps", 16 },
    { "sqrtsd", "sqrtsd", 8 }, { "andpd", "andpd", 16 },         // sqrt and fabs as instructions (2026-12-20)
    { "movd", "movd", 4 },
    // loops that take four elements a turn (X86_64Linux::loopAhead)
    { "movdqu", "movdqu", 16 }, { "movdqa", "movdqa", 16 }, { "movups", "movups", 16 },
    { "paddd", "paddd", 16 }, { "psubd", "psubd", 16 }, { "pmaddwd", "pmaddwd", 16 }, { "pmuludq", "pmuludq", 16 },
    { "pand", "pand", 16 }, { "pandn", "pandn", 16 }, { "por", "por", 16 },
    { "pcmpgtd", "pcmpgtd", 16 }, { "pcmpeqd", "pcmpeqd", 16 },
    { "punpcklbw", "punpcklbw", 16 }, { "punpcklwd", "punpcklwd", 16 }, { "punpckldq", "punpckldq", 16 },
    { "punpcklqdq", "punpcklqdq", 16 },
    { "psrad", "psrad", 0 }, { "psrld", "psrld", 0 }, { "pslld", "pslld", 0 },
    { "psrlq", "psrlq", 0 }, { "psllq", "psllq", 0 }, { "psrldq", "psrldq", 0 },
    { "addps", "addps", 16 }, { "subps", "subps", 16 }, { "mulps", "mulps", 16 }, { "divps", "divps", 16 },
    { "addpd", "addpd", 16 }, { "subpd", "subpd", 16 }, { "mulpd", "mulpd", 16 }, { "divpd", "divpd", 16 },
    // an operand in memory is said at its width: a constant in read-only data, a variable, an element
    { "addsd", "addsd", 8 }, { "subsd", "subsd", 8 },
    { "mulsd", "mulsd", 8 }, { "divsd", "divsd", 8 },
    { "addss", "addss", 4 }, { "subss", "subss", 4 },
    { "mulss", "mulss", 4 }, { "divss", "divss", 4 },
    { "ucomisd", "ucomisd", 8 }, { "ucomiss", "ucomiss", 4 },
    { "pxor", "pxor", 16 }, { "xorpd", "xorpd", 16 }, { "xorps", "xorps", 16 },
    { "cvtsi2sdq", "cvtsi2sd", 8 }, { "cvtsi2ssq", "cvtsi2ss", 8 },
    { "cvttsd2si", "cvttsd2si", 0 }, { "cvttss2si", "cvttss2si", 0 },
    { "cvtss2sd", "cvtss2sd", 4 }, { "cvtsd2ss", "cvtsd2ss", 8 },
    { "andps", "andps", 16 },
};

const Rule *ruleFor(const std::string &m) {
    for (const Rule &r : kRules)
        if (m == r.att) return &r;
    return nullptr;
}

}

std::string MasmSpelling::mangle(const std::string &name) {
    if (name.find(kNameOpen) != std::string::npos) return name;     // made of a name held already
    if (name.find('.') != std::string::npos) {
        std::string out = "$";
        for (char c : name) out += (c == '.') ? '_' : c;
        return out;
    }
    if (!plainName(name)) return name;
    if (isRefusedRegister(lowered(name)))
        give_up(name, "'" + name + "' is one of the registers xmm0-xmm15, which Windows code carries floating-point "
                      "values in, and c90 refuses those sixteen as names of functions and objects - give it "
                      "another name");
    // **Held, and settled when the file is whole** - see spelt. Whether a name clashes is a question of what this
    // file writes, and that is known only at its end: `test` is a name like any other in a file with no `test`
    // instruction.
    return kNameOpen + name + kNameClose;
}

// **A C name's spelling, the file being whole** (1.22, corrected after the review of WP2.4). Three cases:
// - the file does not write the word: the name keeps its spelling, and a word of the assembler's is given up with
//   `OPTION NOKEYWORD` (givenUpByName: the listed words, to which `jnz`, `setz`, `fwait` and 226 more were added
//   after the review - the first 1.22 stopped ml64 on them). `div` and `dup` are given up even when written: finishText writes the instruction as its bytes
//   and the fills out;
// - the file writes it and a symbol cannot also be it (clashesWithWritten): defined here it is `$name`, which only
//   this file can name, and said so when the name is external; imported, it cannot be spelled and is refused.
//   `push` is such a word in every file with a function, `test` only where a `test` instruction is;
// - the file writes it and neither assembler minds (`private`): the name as it is, not given up.
std::string MasmSpelling::spelt(const std::string &name) {
    const std::map<std::string, std::string>::const_iterator known = spelt_.find(name);
    if (known != spelt_.end()) return known->second;
    const std::string lower = lowered(name);
    std::string out = name;
    if (lower == "div" || lower == "dup") {
        unreserved_.insert(name);
    } else if (written_.count(lower) == 0) {
        if (givenUpByName(lower)) unreserved_.insert(name);
    } else if (clashesWithWritten(lower)) {
        if (defined_.find(name) == defined_.end())
            give_up(name, "'" + name + "' is a word the assembler reserves and this file writes as one, so a "
                          "function or an object of that name defined in another file cannot be named here");
        if (exported_.find(name) != exported_.end() && renamed_.insert(name).second)      // a static's is its own
            std::fprintf(stderr, "%s: masm: warning: '%s' is a word the assembler reserves and this file also "
                                 "writes as one, so it is defined as '$%s' - only this file can name it\n",
                         program::kName, name.c_str(), name.c_str());
        out = "$" + name;
    }
    spelt_[name] = out;
    return out;
}

// A text with every held name settled.
std::string MasmSpelling::settled(const std::string &text) {
    if (text.find(kNameOpen) == std::string::npos) return text;
    std::string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t open = text.find(kNameOpen, at);
        if (open == std::string::npos) { out.append(text, at, std::string::npos); break; }
        out.append(text, at, open - at);
        const std::size_t close = text.find(kNameClose, open);
        if (close == std::string::npos) give_up(text.substr(open + 1, 40), "a held name with no end");
        out += spelt(text.substr(open + 1, close - open - 1));
        at = close + 1;
    }
    return out;
}

MasmSpelling::Rendered MasmSpelling::render(const Op &x) {
    switch (x.kind) {
    case Op::Reg: {

        Str name = x.text.substr(1);
        return { std::string(name), false, false, name.startsWith("xmm") };
    }
    case Op::Imm: {
        if (!x.immNumeric) return { std::string(x.text), false, true, false };
        std::string v = x.immNeg ? "-" + std::to_string(x.uimm)
                                 : std::to_string(x.uimm);
        return { v, false, true, false };
    }
    case Op::Mem: {

        std::string t = "[" + std::string(x.text.substr(1));
        // 1.30: `%base,%index,scale` is [base+index*scale]
        const std::size_t comma = t.find(',');
        if (comma != std::string::npos) {
            const std::size_t second = t.find(',', comma + 1);
            t = t.substr(0, comma) + "+" + t.substr(comma + 2, second - comma - 2) + "*" + t.substr(second + 1);
        }
        if (x.hasDisp && x.disp != 0) {
            if (x.disp < 0) t += std::to_string(x.disp);
            else            t += "+" + std::to_string(x.disp);
        }
        t += "]";
        return { t, true, false, false };
    }
    case Op::Rip: {

        std::string sym(x.text);
        referenced_.insert(sym);
        return { "[" + mangle(sym) + "]", true, false, false };
    }
    case Op::Ind:
        return { std::string(x.text.substr(1)), false, false, false };
    case Op::Lbl: {
        std::string sym(x.text);
        referenced_.insert(sym);
        return { mangle(sym), false, false, false };
    }
    }
    return {};
}

void MasmSpelling::ins(const std::string &m) {
    const Rule *r = ruleFor(m);
    if (r == nullptr) give_up(m, "an instruction this spelling does not know");
    o_ += "  "; o_ += r->masm; o_ += '\n';
}

void MasmSpelling::ins(const std::string &m, const Op &a) {
    const Rule *r = ruleFor(m);
    if (r == nullptr) give_up(m, "an instruction this spelling does not know");
    Rendered x = render(a);
    std::string t = x.text;
    if (x.isMem && r->width != 0) t = std::string(ptrFor(r->width)) + t;
    o_ += "  "; o_ += r->masm; o_ += ' '; o_ += t; o_ += '\n';
}

void MasmSpelling::ins(const std::string &m, const Op &a, const Op &b) {
    const Rule *r = ruleFor(m);
    if (r == nullptr) give_up(m, "an instruction this spelling does not know");

    Rendered src = render(a), dst = render(b);

    std::string name = r->masm;
    if (m == "movq" && (src.isXmm || dst.isXmm)) name = "movq";

    std::string sTxt = src.text, dTxt = dst.text;
    if (r->width != 0) {
        if (src.isMem) sTxt = std::string(ptrFor(r->width)) + sTxt;
        else if (dst.isMem && m != "movsxd")
            dTxt = std::string(ptrFor(r->width)) + dTxt;
    }

    if (r->width == 0 && dst.isMem && src.isImm)
        give_up(m, "a store of an immediate with no width to infer");

    o_ += "  "; o_ += name; o_ += ' '; o_ += dTxt; o_ += ", "; o_ += sTxt; o_ += '\n';
}

void MasmSpelling::defLabel(const std::string &l) {
    if (seg_ == Code) {

        // internal: the walker's own (.L.), and under -g the function's bounds (.Lfunc.)
        if (l.compare(0, 3, ".L.") != 0 && l.compare(0, 7, ".Lfunc.") != 0)
            give_up(l, "a label in code that is not an internal one");
        defined_.insert(l);
        o_ += mangle(l); o_ += ":\n";
        return;
    }
    defined_.insert(l);
    flushPending();
    pending_ = mangle(l);
}

void MasmSpelling::alignCode(int bytes) {
    if (seg_ == Code) o_ += "ALIGN " + std::to_string(bytes) + "\n";
}

void MasmSpelling::functionBegin(const std::string &name, bool exported) {
    inFunction_ = true;
    function_ = name;
    lastLoc_.clear();
    lastLocFile_ = lastLocLine_ = 0;
    linesRun_.clear();
    entries_ = 0;
    defined_.insert(name);
    if (exported) exported_.insert(name);
    flushPending();
    if (seg_ != Code) { o_ += "\n.CODE\n"; seg_ = Code; }

    // **`PROC`, not `PROC FRAME`, and the unwind data written by hand** (1.22, corrected after the review of WP2.4),
    // as cpp11 writes it: FRAME was a word of every file with a function, so a C function called `frame` could be
    // defined only as `$frame` and never called from another file. The labels mark where each instruction of the
    // prologue ends; functionEnd makes the function's .pdata and .xdata from them, the bytes ml64 made of
    // .PUSHREG, .SETFRAME and .ALLOCSTACK (compared with dumpbin -unwindinfo), and the preamble writes them at the
    // head of the file, before any word is given up - so SEGMENT, READONLY, IMAGEREL and ENDS, which they need,
    // are not words of the text either, and `segment` stays a name two files can share.
    o_ += mangle(name); o_ += " PROC\n";
    o_ += "$LNbeg$"; o_ += mangle(name); o_ += ":\n";
}

void MasmSpelling::prologue(int frameSize) {
    const std::string m = mangle(function_);
    frameSize_ = frameSize;
    o_ += "  push rbp\n";
    o_ += "$LNpush$" + m + ":\n";
    o_ += "  mov rbp, rsp\n";
    o_ += "$LNfp$" + m + ":\n";
    // 1.30: the registers kept for locals, pushed under the saved rbp - see functionEnd for what the unwind data says
    // The XMM registers among them come last in the list (xmms_): saved under the pushes, 16 bytes each.
    xmms_.clear();
    while (!saves_.empty() && saves_.back().compare(0, 4, "%xmm") == 0) { xmms_.insert(xmms_.begin(), saves_.back()); saves_.pop_back(); }
    for (std::size_t i = 0; i < saves_.size(); i++) {
        o_ += "  push " + saves_[i].substr(1) + "\n";
        o_ += "$LNsave" + std::to_string(i) + "$" + m + ":\n";
    }
    if (!xmms_.empty()) {
        o_ += "  sub rsp, "; appendNum(o_, static_cast<int>(16 * xmms_.size())); o_ += '\n';
        o_ += "$LNxalloc$" + m + ":\n";
        for (std::size_t i = 0; i < xmms_.size(); i++) {
            o_ += "  movaps XMMWORD PTR [rsp+" + std::to_string(16 * i) + "], " + xmms_[i].substr(1) + "\n";
            o_ += "$LNxsave" + std::to_string(i) + "$" + m + ":\n";
        }
    }
    if (frameSize >= kStackProbeFrom) {
        // a page or more: probed, as cl does (Spelling.h)
        o_ += "  mov eax, "; appendNum(o_, frameSize); o_ += '\n';
        o_ += "  call "; o_ += render(lbl("__chkstk")).text; o_ += '\n';
        o_ += "  sub rsp, rax\n";
    } else if (frameSize > 0) {
        o_ += "  sub rsp, "; appendNum(o_, frameSize); o_ += '\n';
    }
    if (frameSize > 0) o_ += "$LNalloc$" + m + ":\n";
    if (debug_) { o_ += mangle(CoffSpelling::prologEnd(function_)); o_ += ":\n"; }
}

// **The function's RUNTIME_FUNCTION and UNWIND_INFO** (see functionBegin): version 1 and no handler; the prologue's
// size; the count of code slots; rbp the frame register, at offset 0; then the codes, last instruction first -
// the allocation (UWOP_ALLOC_SMALL to 128 bytes, _LARGE with the size in 8s to 512K, in bytes past that),
// UWOP_SET_FPREG, UWOP_PUSH_NONVOL rbp - each with the offset its instruction ends at, a label difference, since the
// assembler chooses the instructions' lengths. The slots are padded to an even count.
void MasmSpelling::functionEnd(const std::string &name) {
    inFunction_ = false;
    const std::string m = mangle(name);
    if (debug_) { o_ += mangle(CoffSpelling::codeEnd(name)); o_ += ":\n"; }
    o_ += "$LNend$" + m + ":\n";
    o_ += m + " ENDP\n\n";

    std::string &u = unwind_;
    u += ".pdata SEGMENT READONLY ALIGN(4) 'DATA'\n";
    u += "$pdata$" + m + " DD imagerel $LNbeg$" + m + "\n";
    u += "  DD imagerel $LNend$" + m + "\n";
    u += "  DD imagerel $unwind$" + m + "\n";
    u += ".pdata ENDS\n";

    const std::string beg = "-$LNbeg$" + m;
    int slots = 2;
    std::string alloc;
    if (frameSize_ > 0 && frameSize_ <= 128) {
        alloc = "  DB $LNalloc$" + m + beg + ", " + std::to_string(((frameSize_ - 8) / 8) * 16 + 2) + "\n";
        slots += 1;
    } else if (frameSize_ > 0 && frameSize_ < 512 * 1024) {
        alloc = "  DB $LNalloc$" + m + beg + ", 1\n  DW " + std::to_string(frameSize_ / 8) + "\n";
        slots += 2;
    } else if (frameSize_ > 0) {
        alloc = "  DB $LNalloc$" + m + beg + ", 17\n  DD " + std::to_string(frameSize_) + "\n";
        slots += 3;
    }
    // **The registers pushed under rbp** (1.30): UWOP_PUSH_NONVOL each, and UWOP_SET_FPREG said at the last of them
    // with the frame offset 8 a register (an even count: the offset is in 16s) - so an unwinder takes rsp back to
    // the last register pushed, whatever the body has pushed or _alloca taken since, pops them, then rbp. The `mov
    // rbp, rsp` itself ran before the pushes; inside the prologue, before the last push, rsp is still the frame.
    // **The XMM registers saved under them**: the 16 bytes each are an allocation of their own (UWOP_ALLOC_SMALL,
    // to 128 bytes: eight registers), the frame is said to be set after it - rbp is then the pushes and that
    // allocation above rsp, 16 a step - and each save is UWOP_SAVE_XMM128 with its offset from there in 16s, which
    // is where an unwinder reads them from before it takes rsp back.
    const std::size_t saved = saves_.size();
    const std::size_t xmms = xmms_.size();
    const std::string lastPush = saved == 0 ? "$LNfp$" + m : "$LNsave" + std::to_string(saved - 1) + "$" + m;
    const std::string lastSave = xmms == 0 ? lastPush : "$LNxalloc$" + m;
    const std::string prologEnd = frameSize_ > 0 ? "$LNalloc$" + m : xmms == 0 ? lastPush : "$LNxsave" + std::to_string(xmms - 1) + "$" + m;
    slots += static_cast<int>(saved) + (xmms == 0 ? 0 : 1 + 2 * static_cast<int>(xmms));
    u += ".xdata SEGMENT READONLY ALIGN(8) 'DATA'\n";
    u += "$unwind$" + m + " DB 1\n";
    u += std::string("  DB ") + prologEnd + beg + "\n";
    u += "  DB " + std::to_string(slots) + "\n";
    u += "  DB " + std::to_string((saved / 2 + xmms) * 16 + 5) + "\n";
    u += alloc;
    for (std::size_t i = xmms; i-- > 0;) {
        u += "  DB $LNxsave" + std::to_string(i) + "$" + m + beg + ", " + std::to_string(std::atoi(xmms_[i].c_str() + 4) * 16 + 8) + "\n";
        u += "  DW " + std::to_string(i) + "\n";
    }
    u += "  DB " + lastSave + beg + ", 3\n";
    if (xmms != 0) u += "  DB $LNxalloc$" + m + beg + ", " + std::to_string(((16 * xmms - 8) / 8) * 16 + 2) + "\n";
    xmms_.clear();
    for (std::size_t i = saved; i-- > 0;) {
        static const char *const kNames[] = { "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                                              "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15" };
        int number = 0;
        for (int k = 0; k < 16; k++) if (saves_[i].substr(1) == kNames[k]) number = k;
        u += "  DB $LNsave" + std::to_string(i) + "$" + m + beg + ", " + std::to_string(number * 16) + "\n";
    }
    saves_.clear();
    u += "  DB $LNpush$" + m + beg + ", 80\n";
    if (slots % 2 != 0) u += "  DW 0\n";
    u += ".xdata ENDS\n\n";
}

// `.FILE n, "path"` names source file n for GRIDE's masm, which writes the CodeView line table
// from the `.LINE`s; the path arrives absolute (debugFileName).
void MasmSpelling::fileEntry(int n, const std::string &name) {
    debug_ = true;
    o_ += ".FILE "; appendNum(o_, n); o_ += ", \""; o_ += name; o_ += "\"\n";
}

// Every name in an expression as this spelling writes it: `.Lcv.r3.e-.Lcv.r3.b` and the like.
std::string MasmSpelling::mangleNames(const std::string &expr) {
    std::string out;
    for (std::size_t i = 0; i < expr.size();) {
        const char c = expr[i];
        if (c == kNameOpen) {                               // a name mangle holds already
            std::size_t j = expr.find(kNameClose, i);
            j = j == std::string::npos ? expr.size() : j + 1;
            out.append(expr, i, j - i);
            i = j;
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '$' || c == '?' || c == '@') {
            std::size_t j = i;
            while (j < expr.size() && (std::isalnum(static_cast<unsigned char>(expr[j])) || expr[j] == '_' ||
                                       expr[j] == '.' || expr[j] == '$' || expr[j] == '?' || expr[j] == '@'))
                j++;
            out += mangle(expr.substr(i, j - i));
            i = j;
        } else {
            out += c;
            i++;
        }
    }
    return out;
}

// **The CodeView writeCodeView makes for clang, in MASM** - one writer of the records, two
// spellings of them. `.section .debug$S` and `.debug$T` become SEGMENTs GRIDE's masm carries
// into the object; `.long`, `.short`, `.byte` and `.asciz` its DD, DW and DB; `.secrel32` and
// `.secidx` SECTIONREL and SECTION; a label its MASM name. The line table, the file checksums and
// the string table are left to masm, which makes them from the `.LINE`s after these records.
void MasmSpelling::codeView(const std::string &gnu) {
    flushPending();
    std::string open;
    for (std::size_t at = 0; at < gnu.size();) {
        std::size_t nl = gnu.find('\n', at);
        if (nl == std::string::npos) nl = gnu.size();
        const std::string line = gnu.substr(at, nl - at);
        at = nl + 1;
        std::size_t b = line.find_first_not_of(" \t");
        if (b == std::string::npos) continue;
        const std::string t = line.substr(b);
        if (b == 0 && t[t.size() - 1] == ':') {
            o_ += mangle(t.substr(0, t.size() - 1)); o_ += ":\n";
            continue;
        }
        const std::size_t sp = t.find_first_of(" \t");
        const std::string d = t.substr(0, sp);
        const std::string rest = sp == std::string::npos ? std::string() : t.substr(t.find_first_not_of(" \t", sp));
        if (d == ".section") {
            if (!open.empty()) o_ += open + " ENDS\n";
            open = rest.compare(0, 8, ".debug$T") == 0 ? ".debug$T" : ".debug$S";
            o_ += "\n" + open + " SEGMENT\n";
        } else if (d == ".p2align") {
            o_ += "  ALIGN "; appendNum(o_, 1LL << std::atoi(rest.c_str())); o_ += '\n';
        } else if (d == ".long") {
            o_ += "  DD " + mangleNames(rest) + "\n";
        } else if (d == ".short") {
            o_ += "  DW " + mangleNames(rest) + "\n";
        } else if (d == ".byte") {
            o_ += "  DB " + rest + "\n";
        } else if (d == ".asciz") {
            // the GNU string's escapes undone, MASM's one escape - a doubled quote - made
            std::string s;
            for (std::size_t k = 1; k + 1 < rest.size(); k++) {
                if (rest[k] == '\\' && k + 2 < rest.size()) k++;
                if (rest[k] == '"') s += '"';
                s += rest[k];
            }
            o_ += s.empty() ? "  DB 0\n" : "  DB \"" + s + "\", 0\n";
        } else if (d == ".secrel32") {
            o_ += "  DD SECTIONREL " + mangleNames(rest) + "\n";
        } else if (d == ".secidx") {
            o_ += "  DW SECTION " + mangleNames(rest) + "\n";
        } else if (d != ".cv_linetable" && d != ".cv_filechecksums" && d != ".cv_stringtable") {
            give_up(line, "a CodeView directive the MASM spelling has no words for");
        }
    }
    if (!open.empty()) o_ += open + " ENDS\n";
}

void MasmCodeGen::writeDebug(const std::vector<DwarfFunction> &fns,
                             const std::vector<DwarfGlobal> &globals) {
    std::string gnu;
    writeCodeView(gnu, masmTarget_, codeViewPath(compDir(), lineSource()->files().front() + ".obj"),
                  fns, globals, *enums_);
    masm_.codeView(gnu);
}

// Whether text holds an instruction: a line indented, and not a directive.
static bool holdsInstruction(const std::string &text) {
    for (std::size_t at = 0; at < text.size();) {
        if (text.compare(at, 2, "  ") == 0 && at + 2 < text.size() && text[at + 2] != '.') return true;
        const std::size_t nl = text.find('\n', at);
        if (nl == std::string::npos) break;
        at = nl + 1;
    }
    return false;
}

// `.LINE line, file` before the instructions of a line, as CoffSpelling writes `.cv_loc`: one entry
// per run of a line, no second run of it in a function (cdb refuses `bp` on a line entered twice),
// and one no instruction follows replaced by the next. **But the body's start**: a first statement
// on the entry's own `{` line (a one-line function) is entered again after the prologue and the
// parameters' stores, so a debugger stops where the parameters are stored (gride-dbg's bodyStart
// takes a function's second entry of its first line as its body).
void MasmSpelling::location(int file, int line, int) {
    if (!inFunction_) return;
    const bool bodyStart = entries_ == 1 && file == lastLocFile_ && line == lastLocLine_ &&
                           lastLocAt_ + lastLoc_.size() <= o_.size() && holdsInstruction(o_.substr(lastLocAt_ + lastLoc_.size()));
    if (!bodyStart) {
        if (file == lastLocFile_ && line == lastLocLine_) return;
        if (!linesRun_.insert(std::make_pair(file, line)).second) return;
    }
    entries_++;
    lastLocFile_ = file;
    lastLocLine_ = line;
    if (!lastLoc_.empty() && lastLocAt_ + lastLoc_.size() <= o_.size() &&
        o_.compare(lastLocAt_, lastLoc_.size(), lastLoc_) == 0 &&
        !holdsInstruction(o_.substr(lastLocAt_ + lastLoc_.size())))
        o_.erase(lastLocAt_, lastLoc_.size());
    lastLocAt_ = o_.size();
    o_ += "  .LINE "; appendNum(o_, line); o_ += ", "; appendNum(o_, file); o_ += '\n';
    lastLoc_ = o_.substr(lastLocAt_);
}

std::string MasmCodeGen::debugFileName(const std::string &name) const {
    const bool absolute = (name.size() > 1 && name[1] == ':') ||
                          (!name.empty() && (name[0] == '/' || name[0] == '\\'));
    const std::string full = absolute || compDir().empty() ? name : compDir() + "\\" + name;
    std::string out;
    for (char c : full) {
        if (c == '/') c = '\\';
        if (c == '"') out += '"';
        out += c;
    }
    return out;
}

void MasmSpelling::globl(const std::string &name) { exported_.insert(name); }

void MasmSpelling::textSection() {
    flushPending();
    if (seg_ != Code) { o_ += "\n.CODE\n"; seg_ = Code; }
}

void MasmSpelling::rodataSection() {
    flushPending();
    if (seg_ != Const) { o_ += "\n.CONST\n"; seg_ = Const; }
}

void MasmSpelling::dataSection() {
    flushPending();
    if (seg_ != Data) { o_ += "\n.DATA\n"; seg_ = Data; }
}

void MasmSpelling::bssSection() {
    flushPending();
    if (seg_ != Bss) { o_ += "\n.DATA?\n"; seg_ = Bss; }
}

void MasmSpelling::objectType(const std::string &) {}
void MasmSpelling::objectSize(const std::string &, int) {}

void MasmSpelling::align(int n) {
    flushPending();
    o_ += "  ALIGN "; appendNum(o_, n); o_ += '\n';
}

void MasmSpelling::zero(int n) {
    if (n == 0) return;
    items("DB", { std::to_string(n) +
                  (seg_ == Bss ? " DUP (?)" : " DUP (0)") });
}

void MasmSpelling::dataInt(int size, long long v) {
    const char *dir = size == 1 ? "DB" : size == 2 ? "DW"
                    : size == 4 ? "DD" : "DQ";
    items(dir, { std::to_string(v) });
}

// A symbol's address in data is a reference like one in code: an object or function this file only
// declares, named in an initialiser and nowhere else (`static char *const t[] = { &foo };`), gets its
// EXTERN, or masm finds it not defined.
void MasmSpelling::dataSym(const std::string &sym, long long off) {
    referenced_.insert(sym);
    std::string t = mangle(sym);
    if (off > 0) t += "+" + std::to_string(off);
    else if (off < 0) t += "-" + std::to_string(-off);
    items("DQ", { t });
}

void MasmSpelling::dataBytes(const std::string &bytes) {
    std::vector<std::string> it;
    it.reserve(bytes.size());
    for (char c : bytes)
        it.push_back(std::to_string(
            static_cast<int>(static_cast<unsigned char>(c))));
    items("DB", it);
}

void MasmSpelling::flushPending() {
    if (!pending_.empty()) {
        o_ += pending_; o_ += " LABEL BYTE\n";
        pending_.clear();
    }
}

void MasmSpelling::items(const char *dir, const std::vector<std::string> &it) {
    const std::size_t kPerLine = 16;
    for (std::size_t i = 0; i < it.size(); i += kPerLine) {
        std::string chunk;
        for (std::size_t j = i; j < it.size() && j < i + kPerLine; j++) {
            if (!chunk.empty()) chunk += ", ";
            chunk += it[j];
        }
        if (i == 0 && !pending_.empty()) {
            o_ += pending_; o_ += ' '; o_ += dir; o_ += ' '; o_ += chunk; o_ += '\n';
            pending_.clear();
        } else {
            o_ += "  "; o_ += dir; o_ += ' '; o_ += chunk; o_ += '\n';
        }
    }
}

void MasmSpelling::predefine(const std::vector<std::string> &names) {
    for (const std::string &n : names) defined_.insert(n);
}

// **`div` named a symbol is no instruction in this file**, as in cpp11's backend: NOKEYWORD gives the
// word up for the whole file, so every `div reg` the code generator wrote becomes its bytes - F7 /6 on
// the register, REX.W for a 64-bit one and REX.B for r8-r15 - and keeps the text as a comment.
// **`dup` named a symbol** (2026-11-10, Microsoft's names - `dup` is POSIX's for _dup): NOKEYWORD gives the word up
// for the file, as it gives `div` up, so a zero fill this spelling wrote as `DB n DUP (0)` - or `(?)` in .DATA? - is
// written out instead, 32 bytes to a line. Only a file that names dup pays for it.
static void expandDupFills(std::vector<std::string> &chunks, const std::set<std::string> &unreserved)
{
    bool given = false;
    for (const std::string &u : unreserved) {
        std::string lower;
        for (char c : u) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (lower == "dup") given = true;
    }
    if (!given) return;
    for (std::string &text : chunks) {
        std::string out;
        std::size_t at = 0;
        while (at < text.size()) {
            std::size_t nl = text.find('\n', at);
            const std::size_t end = nl == std::string::npos ? text.size() : nl + 1;
            const std::string line = text.substr(at, end - at);
            at = end;
            const std::size_t d = line.find(" DUP (");
            const std::size_t db = d == std::string::npos ? std::string::npos : line.rfind("DB ", d);
            if (db == std::string::npos) { out += line; continue; }
            const std::string head = line.substr(0, db);
            long long n = std::atoll(line.substr(db + 3, d - db - 3).c_str());
            const char *fill = line.compare(d + 6, 1, "?") == 0 ? "?" : "0";
            bool first = true;
            while (n > 0) {
                const long long k = n > 32 ? 32 : n;
                out += first ? head : std::string("  ");
                out += "DB ";
                for (long long i = 0; i < k; i++) { if (i != 0) out += ','; out += fill; }
                out += '\n';
                n -= k;
                first = false;
            }
        }
        text.swap(out);
    }
}
void MasmSpelling::finishText(std::vector<std::string> &chunks) {
    // **The names settled, now that the file is whole** (1.22): what the text writes as it is, then each held name
    // by it - the text's, and the ones the preamble will list. PROC, PRIVATE and NOKEYWORD, PUBLIC and EXTERN are the
    // preamble's own words, END the postamble's.
    for (const std::string &text : chunks) writtenWords(text, written_);
    // `_text` and `_data` are ml64's own segments in every file, whether or not .CODE and .DATA are written.
    for (const char *w : { "dotname", "noscoped", "proc", "private", "nokeyword", "public", "extern", "end", "_text",
                           "_data" })
        written_.insert(w);
    for (std::string &text : chunks) text = settled(text);
    for (const std::string &e : exported_) settled(mangle(e));
    for (const std::string &r : referenced_)
        if (defined_.find(r) == defined_.end()) settled(mangle(r));

    expandDupFills(chunks, unreserved_);
    bool given = false;
    for (const std::string &u : unreserved_)
        if (lowered(u) == "div") given = true;
    if (!given) return;

    for (std::string &text : chunks) {
        std::string out;
        std::size_t at = 0;
        while (at < text.size()) {
            std::size_t nl = text.find('\n', at);
            const std::size_t end = nl == std::string::npos ? text.size() : nl + 1;
            const std::string line = text.substr(at, end - at);
            at = end;
            if (line.compare(0, 6, "  div ") != 0) { out += line; continue; }
            std::string reg = line.substr(6);
            while (!reg.empty() && (reg.back() == '\n' || reg.back() == '\r' || reg.back() == ' ')) reg.pop_back();
            int bits = 0;
            const int n = registerNumber(reg, &bits);
            if (n < 0)
                give_up(line, "'div' names a symbol in this file, so its instruction is written as "
                              "bytes, and these bytes are for a 64- or 32-bit register only");
            char bytes[64];
            const int rex = (bits == 64 ? 0x48 : 0x40) | (n >= 8 ? 1 : 0);
            const int modrm = 0xC0 | (6 << 3) | (n & 7);
            if (rex != 0x40) std::snprintf(bytes, sizeof bytes, "  DB 0%02XH, 0F7H, 0%02XH", rex, modrm);
            else             std::snprintf(bytes, sizeof bytes, "  DB 0F7H, 0%02XH", modrm);
            out += bytes;
            out += "  ; div ";
            out += reg;
            out += '\n';
        }
        text.swap(out);
    }
}

// **The words a C name gives up, a few to a line** (1.22): one OPTION NOKEYWORD line each had been written, and once
// `option` is among them every later OPTION line fails; so `option` is the last word - every spelling of it on one
// last line, since GRIDE's masm keeps `Option` and `option` apart as names and reads OPTION in any case.
static void writeNoKeyword(std::ostream &sink, const std::set<std::string> &words) {
    std::string line, last;
    for (const std::string &w : words) {
        if (lowered(w) == "option") { last += last.empty() ? w : " " + w; continue; }
        if (!line.empty() && line.size() + w.size() > 80) { sink << "OPTION NOKEYWORD:<" << line << ">\n"; line.clear(); }
        line += line.empty() ? w : " " + w;
    }
    if (!line.empty()) sink << "OPTION NOKEYWORD:<" << line << ">\n";
    if (!last.empty()) sink << "OPTION NOKEYWORD:<" << last << ">\n";
    if (!words.empty()) sink << "\n";
}

void MasmSpelling::preamble(std::ostream &sink) {
    sink << "; Generated by cc1 for x86_64-windows, in MASM syntax for ml64.\n";
    sink << "; The instruction selection is the same one the Linux backend makes;\n";
    sink << "; only the spelling is Microsoft's. See src/backend/Masm.cpp.\n\n";

    // **A PROC is this file's own unless PUBLIC says otherwise** (1.17), as cpp11 writes it: MASM makes every PROC
    // public by default, so a static function - and an inline definition, which is this file's own - was public too,
    // and two files with a `static int h(void)` each failed to link with LNK2005 (found beside Fable 5.2's review of
    // 2026-12-15). The functions that are external are listed PUBLIC just below.
    // DOTNAME lets a segment be called `.pdata`, and NOSCOPED lets the unwind data name the labels inside a
    // procedure (1.22, see functionBegin), as in cpp11's files.
    sink << "OPTION DOTNAME\n";
    sink << "OPTION NOSCOPED\n";
    sink << "OPTION PROC:PRIVATE\n\n";
    // Every function's unwind data, here because no word is given up yet (functionBegin); the labels are the
    // code's, further down.
    sink << settled(unwind_);
    unwind_.clear();
    // The words given up, after the file's other OPTION line, and `option` last of all: an OPTION line after
    // NOKEYWORD:<option> is a syntax error (1.22).
    writeNoKeyword(sink, unreserved_);
    for (const std::string &e : exported_)
        sink << "PUBLIC " << settled(mangle(e)) << "\n";
    for (const std::string &r : referenced_)
        if (defined_.find(r) == defined_.end())
            sink << "EXTERN " << settled(mangle(r)) << ":PROC\n";
    sink << "\n";
}

void MasmSpelling::postamble(std::ostream &sink) {

    if (!pending_.empty())
        give_up(pending_, "a data label left dangling at the end of the file");
    sink << "\nEND\n";
}
