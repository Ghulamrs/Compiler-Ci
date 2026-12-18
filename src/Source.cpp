#include "Source.h"

#include <cctype>

#include <cstdio>
#include <cstdlib>

Source::Source(std::string name, std::string text)
    : name_(std::move(name)), text_(std::move(text)) {
    if (text_.empty() || text_.back() != '\n') text_.push_back('\n');
    files_.push_back(name_);
}

Source::Source(std::string name, std::string text, std::vector<std::string> files,
               std::vector<Line> lines)
    : name_(std::move(name)), text_(std::move(text)),
      files_(std::move(files)), lines_(std::move(lines)) {
    if (text_.empty() || text_.back() != '\n') text_.push_back('\n');

    if (files_.empty()) files_.push_back(name_);
}

Source Source::fromFile(const std::string &path) {
    std::FILE *fp = std::fopen(path.c_str(), "rb");
    if (!fp) {
        std::fprintf(stderr, "cannot open %s\n", path.c_str());
        std::exit(1);
    }
    std::string buf;
    char chunk[4096];
    std::size_t n;
    while ((n = std::fread(chunk, 1, sizeof chunk, fp)) > 0) buf.append(chunk, n);
    std::fclose(fp);
    return Source(path, std::move(buf));
}

void Source::indexLines() const {
    lineStarts_.push_back(0);
    for (std::size_t i = 0; i < text_.size(); i++)
        if (text_[i] == '\n' && i + 1 < text_.size()) lineStarts_.push_back(i + 1);
}

void Source::lineAt(std::size_t pos, int *line, std::size_t *start) const {
    if (lineStarts_.empty()) indexLines();

    std::size_t lo = 0, hi = lineStarts_.size() - 1;
    while (lo < hi) {
        std::size_t mid = lo + (hi - lo + 1) / 2;
        if (lineStarts_[mid] <= pos) lo = mid; else hi = mid - 1;
    }
    *line = static_cast<int>(lo) + 1;
    *start = lineStarts_[lo];
}

Source::Place Source::locate(std::size_t pos) const {
    if (pos > text_.size()) pos = text_.size();

    int lineNo = 1;
    std::size_t lineStart = 0;
    lineAt(pos, &lineNo, &lineStart);

    Place at;
    at.file = 0;
    at.line = lineNo;
    at.column = static_cast<int>(pos - lineStart) + 1;

    if (!lines_.empty() && static_cast<std::size_t>(lineNo) <= lines_.size()) {
        const Line &l = lines_[static_cast<std::size_t>(lineNo) - 1];
        if (l.file >= 0 && static_cast<std::size_t>(l.file) < files_.size())
            at.file = l.file;
        at.line = l.line;
    }
    return at;
}


// **An error that lands on one of TI's C6000 extensions says whose it is** (the electrical engineer's trial of
// cpp11 1.83: `interrupt void isr(void)` was "expected a type", `restrict` "expected ','", `_sadd` a function with
// no prototype). Only where an error is already reported: these are ordinary names to ISO C and C++, and a program
// may use them so. The word under the error's position, and what to write instead.
static std::string tiExtensionNote(const std::string &text, std::size_t pos) {
    auto ident = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
    auto wordAt = [&](std::size_t p) -> std::string {
        if (p >= text.size() || !ident(text[p])) return std::string();
        std::size_t from = p, to = p;
        while (from > 0 && ident(text[from - 1])) from--;
        while (to < text.size() && ident(text[to])) to++;
        return text.substr(from, to - from);
    };
    auto keyword = [](const std::string &w) -> std::string {
        if (w == "interrupt" || w == "__interrupt")
            return "'" + w + "' is TI's word for an interrupt service routine: it goes before a function at file scope "
                   "that returns void and takes nothing - interrupt void isr(void) - and nowhere else";
        if (w == "cregister")
            return "'cregister' is TI's word for a control register: it goes in a declaration at file scope - extern "
                   "cregister volatile unsigned int CSR; - and nowhere else";
        if (w == "restrict" || w == "__restrict")
            return "'" + w + "' is C99's and TI's, not C90's: c90 takes it just after a '*', where it qualifies a "
                   "pointer (and ignores it), and nowhere else - it only promises that two pointers do not alias";
        if (w == "near" || w == "far" || w == "__near" || w == "__far")
            return "'" + w + "' is a keyword of TI's C6000 compiler (the data's memory model), which GRIDE's compilers "
                   "do not have - leave it out";
        return std::string();
    };
    auto intrinsic = [](const std::string &w) -> std::string {
        static const char *const kIntrinsics[] = {
            "_abs", "_abs2", "_add2", "_add4", "_amem2", "_amem4", "_amem8", "_amemd8", "_avg2", "_bitc4", "_bitr",
            "_clr", "_cmpeq2", "_cmpgt2", "_deal", "_dotp2", "_dotpn2", "_dotpsu4", "_dotpu4", "_ext", "_extu", "_ftoi",
            "_hi", "_itod", "_itof", "_labs", "_lmbd", "_lnorm", "_lo", "_lsadd", "_lssub", "_max2", "_mem2", "_mem4",
            "_mem8", "_memd8", "_min2", "_mpy", "_mpy2", "_mpyh", "_mpyhl", "_mpylh", "_mpysp2dp", "_mpyu", "_mvd",
            "_nassert", "_norm", "_pack2", "_packh2", "_packlh2", "_rotl", "_sadd", "_sadd2", "_sat", "_set", "_shfl",
            "_smpy", "_smpyh", "_spack2", "_sshl", "_ssub", "_ssub2", "_sub2", "_sub4", "_subc", "_swap4", nullptr };
        for (const char *const *i = kIntrinsics; *i != nullptr; i++)
            if (w == *i)
                return "'" + w + "' is an intrinsic of TI's C6000 compiler (one instruction), and GRIDE's compilers "
                       "have none of them - write what it does in C";
        return std::string();
    };
    // the word under the error: `interrupt void isr(void)`, `_sadd(a, b)`
    const std::string here = wordAt(pos);
    std::string note = keyword(here);
    if (note.empty()) note = intrinsic(here);
    if (!note.empty()) return note;
    // the word before it: `int * restrict p` is read as far as `p`, restrict having been taken for the name
    std::size_t b = pos < text.size() ? pos : text.size();
    while (b > 0 && (text[b - 1] == ' ' || text[b - 1] == '\t' || text[b - 1] == '*' || text[b - 1] == '&')) b--;
    if (b > 0 && b < pos) {
        note = keyword(wordAt(b - 1));
        if (!note.empty()) return note;
    }
    // a keyword further along the line: `extern cregister volatile unsigned int TSCL;` is refused at its start
    for (std::size_t p = pos; p < text.size() && text[p] != '\n'; ) {
        if (!ident(text[p])) { p++; continue; }
        const std::string w = wordAt(p);
        note = keyword(w);
        if (!note.empty()) return note;
        p += w.size();
    }
    return std::string();
}

void Source::fail(std::size_t pos, const std::string &message) const {
    const std::string text = report(pos, "error", message);
    std::fwrite(text.data(), 1, text.size(), stderr);
    std::exit(1);
}

static int warningCount = 0;

void Source::warn(std::size_t pos, const std::string &message) const {
    const std::string text = report(pos, "warning", message);
    std::fwrite(text.data(), 1, text.size(), stderr);
    warningCount++;
}

int Source::warnings() { return warningCount; }

std::string Source::report(std::size_t pos, const char *kind, const std::string &message) const {
    if (pos > text_.size()) pos = text_.size();

    int lineNo = 1;
    std::size_t lineStart = 0;
    lineAt(pos, &lineNo, &lineStart);

    std::size_t lineEnd = text_.find('\n', pos);
    if (lineEnd == std::string::npos) lineEnd = text_.size();

    Place at = locate(pos);
    const std::string &file = files_[static_cast<std::size_t>(at.file)];

    std::string text = file + ":" + std::to_string(at.line) + ":" +
                       std::to_string(at.column) + ": " + kind + ": " +
                       message + "\n";

    text += "    ";
    text.append(text_, lineStart, lineEnd - lineStart);
    text += "\n    ";

    for (std::size_t i = lineStart; i < pos; i++)
        text += (text_[i] == '\t') ? '\t' : ' ';
    text += "^\n";
    const std::string ti = tiExtensionNote(text_, pos);
    if (!ti.empty()) text += file + ":" + std::to_string(at.line) + ":" + std::to_string(at.column) + ": note: " + ti + "\n";
    return text;
}
