#include "Preprocessor.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

bool identStart(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}
bool identCont(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

std::string trim(const std::string &s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

std::vector<std::string> splitLines(const std::string &text) {
    std::vector<std::string> out;
    std::string current;
    std::size_t i = 0;
    while (i < text.size()) {
        char c = text[i];
        if (c == '\n') {
            if (!current.empty() && current.back() == '\\') {
                current.pop_back();
                i++;
                continue;
            }
            out.push_back(current);
            current.clear();
            i++;
            continue;
        }
        if (c == '\r') { i++; continue; }
        current.push_back(c);
        i++;
    }
    if (!current.empty()) out.push_back(current);
    return out;
}

// **Trigraphs** (1.20, C22; C90 5.1.1.2 phase 1, 5.2.1.1): the nine ??x sequences are replaced before anything else,
// a ??/ at a line's end splicing the next line as a backslash does. How many were replaced, and the first one's line (from 1)
// and column, for the one warning a file gets - Microsoft's cl does not replace them unless asked (/Zc:trigraphs).
// 1.26: one in a comment is replaced as well but not counted - `// if required(??)` is a comment either way, and
// TI's cl6x (8.2.2, 8.3.13, 8.5.0) replaces them all without a word - save a ??/ that ends a // comment's line, which
// splices the next line into the comment. The counted ones are those in code, strings and character constants.
int replaceTrigraphs(std::string &text, int *firstLine, std::size_t *firstColumn) {
    static const char from[] = "=(/)'<!>-", to[] = "#[\\]^{|}~";
    enum { Code, String, Char, Block, Line } state = Code;
    int count = 0, replaced = 0, line = 1;
    std::size_t lineStart = 0, blockFrom = 0;
    bool escaped = false;
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        if (c == '\n') { line++; lineStart = i + 1; }
        bool counted = false;
        if (c == '?' && i + 2 < text.size() && text[i + 1] == '?') {
            const char *k = std::strchr(from, text[i + 2]);
            if (k != nullptr && text[i + 2] != '\0') {
                c = to[k - from];
                replaced++;
                if (state == Line) {
                    std::size_t j = i + 3;
                    if (j < text.size() && text[j] == '\r') j++;
                    counted = c == '\\' && j < text.size() && text[j] == '\n';
                } else {
                    counted = state != Block;
                }
                if (counted && count++ == 0) { *firstLine = line; *firstColumn = i - lineStart; }
                i += 2;
            }
        }
        // where the text now is, from the characters as replaced: a backslash keeps the next character in a string or
        // a character constant, and a backslash before a line's end keeps a // comment going
        const char before = out.empty() ? '\0' : out.back();
        switch (state) {
        case Code:
            if (c == '"') state = String;
            else if (c == '\'') state = Char;
            else if (c == '/' && before == '/') state = Line;
            else if (c == '*' && before == '/') { state = Block; blockFrom = out.size(); }
            break;
        case String:
        case Char:
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == (state == String ? '"' : '\'') || c == '\n') state = Code;
            break;
        case Block:
            if (c == '/' && before == '*' && out.size() > blockFrom + 1) state = Code;
            break;
        case Line:
            if (c == '\n') {
                std::size_t b = out.size();
                if (b > 0 && out[b - 1] == '\r') b--;
                if (b == 0 || out[b - 1] != '\\') state = Code;
            }
            break;
        }
        out += c;
    }
    if (replaced != 0) text.swap(out);
    return count;
}

const int kMaxIncludeDepth = 32;

const char kSeparators[] = "/\\";

bool isAbsolute(const std::string &name) {
    if (name.empty()) return false;
    if (name[0] == '/' || name[0] == '\\') return true;
    return name.size() >= 3 && name[1] == ':' &&
           (name[2] == '/' || name[2] == '\\');
}

}

std::string Preprocessor::directoryOf(const std::string &path) {
    std::size_t slash = path.find_last_of(kSeparators);
    return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
}

std::string Preprocessor::resolveInclude(const std::string &name, bool angled,
                                         int fileIndex,
                                         std::vector<std::string> &tried) const {
    auto opens = [](const std::string &p) {
        std::FILE *fp = std::fopen(p.c_str(), "rb");
        if (!fp) return false;
        std::fclose(fp);
        return true;
    };

    if (isAbsolute(name)) {
        tried.push_back(name);
        return opens(name) ? name : std::string();
    }

    if (!angled) {
        std::string beside = directoryOf(files_[fileIndex]) + "/" + name;
        tried.push_back(beside);
        if (opens(beside)) return beside;
    }
    for (const std::string &dir : searchPath_) {
        std::string path = dir + "/" + name;
        tried.push_back(path);
        if (opens(path)) return path;
    }
    return std::string();
}

void Preprocessor::fail(int fileIndex, int lineNo, const std::string &line,
                        std::size_t column, const std::string &message) const {
    if (column > line.size()) column = line.size();
    std::string head = files_[fileIndex] + ":" + std::to_string(lineNo) + ": ";
    std::string text = head + line + "\n";
    text.append(head.size() + column, ' ');
    text += "^ " + message + "\n";
    std::fwrite(text.data(), 1, text.size(), stderr);
    std::exit(1);
}

void Preprocessor::warn(int fileIndex, int lineNo, const std::string &line,
                        std::size_t column, const std::string &message) const {
    if (column > line.size()) column = line.size();
    std::string head = files_[fileIndex] + ":" + std::to_string(lineNo) + ": ";
    std::string text = head + line + "\n";
    text.append(head.size() + column, ' ');
    text += "^ warning: " + message + "\n";
    std::fwrite(text.data(), 1, text.size(), stderr);
}

bool Preprocessor::parentEmitting() const {
    for (std::size_t i = 0; i + 1 < conds_.size(); i++)
        if (!conds_[i].active) return false;
    return true;
}

bool Preprocessor::emitting() const {
    for (const Cond &c : conds_)
        if (!c.active) return false;
    return true;
}

void Preprocessor::emitLine(const std::string &text, int fileIndex, int lineNo) {
    out_ += text;
    out_ += '\n';
    lines_.push_back(Source::Line{ fileIndex, lineNo });
}

std::string Preprocessor::stringify(const std::string &arg) {
    std::string out = "\"";
    for (char c : trim(arg)) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    out += '"';
    return out;
}

std::vector<std::string> Preprocessor::collectArgs(const std::string &s, std::size_t &i,
                                                   const std::string &name,
                                                   int fileIndex, int lineNo) {
    std::vector<std::string> args;
    std::string current;
    int depth = 0;
    i++;

    for (; i < s.size(); i++) {
        char c = s[i];
        if (c == '"' || c == '\'') {
            char quote = c;
            current += c;
            i++;
            while (i < s.size()) {
                if (s[i] == '\\' && i + 1 < s.size()) { current += s[i]; current += s[i + 1]; i += 2; continue; }
                current += s[i];
                if (s[i] == quote) break;
                i++;
            }
            continue;
        }
        if (c == '(' || c == '[') { depth++; current += c; continue; }
        if (c == ']') { depth--; current += c; continue; }
        if (c == ')') {
            if (depth == 0) { i++; args.push_back(current); return args; }
            depth--;
            current += c;
            continue;
        }
        if (c == ',' && depth == 0) { args.push_back(current); current.clear(); continue; }
        current += c;
    }
    fail(fileIndex, lineNo, reportLine_, 0,
         "the call to '" + name + "' is missing its ')'");
}

std::string Preprocessor::substitute(const Macro &m, const std::vector<std::string> &args,
                                     std::vector<std::string> &busy,
                                     int fileIndex, int lineNo) {
    auto indexOf = [&m](const std::string &name) -> int {
        for (std::size_t k = 0; k < m.params.size(); k++)
            if (m.params[k] == name) return static_cast<int>(k);
        return -1;
    };

    std::string va;
    if (m.variadic) {
        for (std::size_t k = m.params.size(); k < args.size(); k++) {
            if (k > m.params.size()) va += ", ";
            va += trim(args[k]);
        }
    }
    const std::string kVaName = "__VA_ARGS__";

    const std::string &body = m.body;
    std::string out;
    std::size_t i = 0;

    while (i < body.size()) {
        if (body.compare(i, 2, "##") == 0) {
            while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back())))
                out.pop_back();
            i += 2;
            while (i < body.size() && std::isspace(static_cast<unsigned char>(body[i]))) i++;
            if (i < body.size() && identStart(body[i])) {
                std::size_t start = i;
                while (i < body.size() && identCont(body[i])) i++;
                std::string name = body.substr(start, i - start);
                if (m.variadic && name == kVaName) {
                    if (va.empty()) {
                        while (!out.empty() &&
                               std::isspace(static_cast<unsigned char>(out.back())))
                            out.pop_back();
                        if (!out.empty() && out.back() == ',') out.pop_back();
                    } else {
                        out += va;
                    }
                    continue;
                }
                int p = indexOf(name);
                out += (p >= 0) ? trim(args[static_cast<std::size_t>(p)]) : name;
            } else if (i < body.size()) {
                out += body[i++];
            }
            continue;
        }
        if (body[i] == '#') {
            std::size_t j = i + 1;
            while (j < body.size() && std::isspace(static_cast<unsigned char>(body[j]))) j++;
            std::size_t start = j;
            while (j < body.size() && identCont(body[j])) j++;
            std::string name = body.substr(start, j - start);
            if (m.variadic && name == kVaName) {
                out += stringify(va);
                i = j;
                continue;
            }
            int p = indexOf(name);
            if (p < 0)
                fail(fileIndex, lineNo, reportLine_, 0,
                     "'#' needs a parameter of this macro after it, and '" + name +
                     "' is not one");
            out += stringify(args[static_cast<std::size_t>(p)]);
            i = j;
            continue;
        }
        if (body[i] == '"' || body[i] == '\'') {
            char quote = body[i];
            out += body[i++];
            while (i < body.size()) {
                if (body[i] == '\\' && i + 1 < body.size()) { out += body[i]; out += body[i + 1]; i += 2; continue; }
                out += body[i];
                if (body[i] == quote) { i++; break; }
                i++;
            }
            continue;
        }
        if (identStart(body[i])) {
            std::size_t start = i;
            while (i < body.size() && identCont(body[i])) i++;
            std::string name = body.substr(start, i - start);
            if (m.variadic && name == kVaName) {
                std::vector<std::string> vaBusy = busy;
                out += expandText(va, vaBusy, fileIndex, lineNo, false);
                continue;
            }
            int p = indexOf(name);
            if (p < 0) { out += name; continue; }
            std::vector<std::string> argBusy = busy;
            out += expandText(args[static_cast<std::size_t>(p)], argBusy,
                              fileIndex, lineNo, false);
            continue;
        }
        out += body[i++];
    }
    return out;
}

bool Preprocessor::hasOpenCall(const std::string &s) const {
    std::size_t i = 0;
    while (i < s.size()) {
        if (s[i] == '"' || s[i] == '\'') {
            char quote = s[i++];
            while (i < s.size()) {
                if (s[i] == '\\' && i + 1 < s.size()) { i += 2; continue; }
                if (s[i] == quote) { i++; break; }
                i++;
            }
            continue;
        }
        if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '/') return false;
        if (!identStart(s[i])) { i++; continue; }
        std::size_t start = i;
        while (i < s.size() && identCont(s[i])) i++;
        auto it = macros_.find(s.substr(start, i - start));
        if (it == macros_.end() || !it->second.functionLike) continue;

        std::size_t j = i;
        while (j < s.size() && std::isspace(static_cast<unsigned char>(s[j]))) j++;
        if (j >= s.size()) return true;
        if (s[j] != '(') continue;
        int depth = 0;
        for (; j < s.size(); j++) {
            if (s[j] == '(') depth++;
            else if (s[j] == ')') { depth--; if (depth == 0) break; }
        }
        if (depth != 0) return true;
        i = j;
    }
    return false;
}

std::string Preprocessor::expandText(const std::string &s, std::vector<std::string> &busy,
                                     int fileIndex, int lineNo, bool trackComments) {
    std::string out;
    std::size_t i = 0;

    while (i < s.size()) {
        if (trackComments && inBlockComment_) {
            std::size_t end = s.find("*/", i);
            if (end == std::string::npos) { out += s.substr(i); return out; }
            out += s.substr(i, end + 2 - i);
            i = end + 2;
            inBlockComment_ = false;
            continue;
        }

        char c = s[i];

        if (trackComments && c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            out += s.substr(i);
            return out;
        }
        if (trackComments && c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
            out += "/*";
            i += 2;
            inBlockComment_ = true;
            continue;
        }
        if (c == '"' || c == '\'') {
            char quote = c;
            out += c;
            i++;
            while (i < s.size()) {
                if (s[i] == '\\' && i + 1 < s.size()) { out += s[i]; out += s[i + 1]; i += 2; continue; }
                out += s[i];
                if (s[i] == quote) { i++; break; }
                i++;
            }
            continue;
        }
        if (!identStart(c)) { out += c; i++; continue; }

        std::size_t start = i;
        while (i < s.size() && identCont(s[i])) i++;
        std::string name = s.substr(start, i - start);

        if (name == "__LINE__") { out += std::to_string(lineNo); continue; }
        if (name == "__FILE__") {
            // A Windows path is full of backslashes: escape them, and any quote, for the literal.
            out += '"';
            for (char f : files_[fileIndex]) {
                if (f == '\\' || f == '"') out += '\\';
                out += f;
            }
            out += '"';
            continue;
        }

        auto it = macros_.find(name);
        if (it == macros_.end()) { out += name; continue; }

        bool recursing = false;
        for (const std::string &b : busy)
            if (b == name) { recursing = true; break; }
        if (recursing) { out += name; continue; }

        if (!it->second.functionLike) {
            busy.push_back(name);
            out += expandText(it->second.body, busy, fileIndex, lineNo, false);
            busy.pop_back();
            continue;
        }

        std::size_t j = i;
        while (j < s.size() && std::isspace(static_cast<unsigned char>(s[j]))) j++;
        if (j >= s.size() || s[j] != '(') { out += name; continue; }

        i = j;
        std::vector<std::string> args = collectArgs(s, i, name, fileIndex, lineNo);
        if (args.size() == 1 && trim(args[0]).empty() && it->second.params.empty())
            args.clear();
        if (it->second.variadic) {
            if (args.size() < it->second.params.size())
                fail(fileIndex, lineNo, reportLine_, 0,
                     "'" + name + "' takes at least " +
                     std::to_string(it->second.params.size()) +
                     " argument(s) before its '...', given " +
                     std::to_string(args.size()));
        } else if (args.size() != it->second.params.size()) {
            fail(fileIndex, lineNo, reportLine_, 0,
                 "'" + name + "' takes " + std::to_string(it->second.params.size()) +
                 " argument(s), given " + std::to_string(args.size()));
        }

        std::string replaced = substitute(it->second, args, busy, fileIndex, lineNo);
        busy.push_back(name);
        out += expandText(replaced, busy, fileIndex, lineNo, false);
        busy.pop_back();
    }
    return out;
}

std::string Preprocessor::expandLine(const std::string &line, int fileIndex,
                                     int lineNo) {
    std::vector<std::string> busy;
    reportLine_ = line;
    return expandText(line, busy, fileIndex, lineNo, true);
}

std::string Preprocessor::resolveDefined(const std::string &expr, int fileIndex,
                                         int lineNo, const std::string &line) {
    std::string out;
    std::size_t i = 0;
    while (i < expr.size()) {
        if (!identStart(expr[i])) { out += expr[i++]; continue; }
        std::size_t start = i;
        while (i < expr.size() && identCont(expr[i])) i++;
        std::string name = expr.substr(start, i - start);
        if (name != "defined") { out += name; continue; }

        while (i < expr.size() && std::isspace(static_cast<unsigned char>(expr[i]))) i++;
        bool paren = (i < expr.size() && expr[i] == '(');
        if (paren) {
            i++;
            while (i < expr.size() && std::isspace(static_cast<unsigned char>(expr[i]))) i++;
        }
        std::size_t nameStart = i;
        while (i < expr.size() && identCont(expr[i])) i++;
        std::string operand = expr.substr(nameStart, i - nameStart);
        if (operand.empty() || !identStart(operand[0]))
            fail(fileIndex, lineNo, line, 0, "'defined' needs a name");
        if (paren) {
            while (i < expr.size() && std::isspace(static_cast<unsigned char>(expr[i]))) i++;
            if (i >= expr.size() || expr[i] != ')')
                fail(fileIndex, lineNo, line, 0, "'defined(' is missing its ')'");
            i++;
        }
        out += macros_.count(operand) ? "1" : "0";
    }
    return out;
}

long long Preprocessor::evalCondition(const std::string &raw, int fileIndex, int lineNo,
                                 const std::string &line) {
    std::string expanded = resolveDefined(raw, fileIndex, lineNo, line);
    expanded = expandLine(expanded, fileIndex, lineNo);

    struct E {
        Preprocessor *pp;
        const std::string &s;
        int fileIndex;
        int lineNo;
        const std::string &line;
        std::size_t i = 0;
        // **An operand that is not evaluated raises no error** (1.20, C14; C90 6.4, 6.8.1): the right of '||' after
        // a true left, of '&&' after a false one, and the arm of '?:' not taken - `#if 2 || 1 / 0` is 1. Above 0
        // while such an operand is read: a division by zero in it is 0, not "division by zero in this condition".
        int dead = 0;

        void skip() {
            while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) i++;
        }
        bool take(const char *op) {
            skip();
            std::size_t n = 0;
            while (op[n]) n++;
            if (s.compare(i, n, op) != 0) return false;
            if (n == 1 && i + 1 < s.size()) {
                char a = s[i], b = s[i + 1];
                if ((a == '&' && b == '&') || (a == '|' && b == '|')) return false;
                if ((a == '<' || a == '>') && (b == '=' || b == a)) return false;
                if ((a == '=' || a == '!') && b == '=') return false;
            }
            i += n;
            return true;
        }
        [[noreturn]] void bad(const std::string &m) { pp->fail(fileIndex, lineNo, line, 0, m); }

        // **A condition's nesting is bounded** (1.20, the review of WP2.1): each '(', prefix operator and '?:' is one
        // level of this evaluator's own, and three million parentheses ended c90 with a stack overflow and no word.
        int depth = 0;
        void deeper() {
            if (++depth > 2048)
                bad("this condition is nested more than 2048 levels deep - parentheses, prefix operators and '?:' "
                    "counted together");
        }

        long long primary() {
            skip();
            if (i >= s.size()) bad("this condition ends too early");
            if (take("(")) {
                deeper();
                long long v = cond();
                depth--;
                skip();
                if (!take(")")) bad("this condition is missing a ')'");
                return v;
            }
            if (s[i] == '\'') {
                i++;
                long long v = 0;
                if (i < s.size() && s[i] == '\\') {
                    i++;
                    char c = i < s.size() ? s[i++] : '0';
                    v = (c == 'n') ? 10 : (c == 't') ? 9 : (c == '0') ? 0 : c;
                } else if (i < s.size()) {
                    v = static_cast<unsigned char>(s[i++]);
                }
                if (i < s.size() && s[i] == '\'') i++;
                return v;
            }
            if (std::isdigit(static_cast<unsigned char>(s[i]))) {
                char *stop = nullptr;
                long long v = std::strtoll(s.c_str() + i, &stop, 0);
                i = static_cast<std::size_t>(stop - s.c_str());
                while (i < s.size() && (s[i] == 'u' || s[i] == 'U' ||
                                        s[i] == 'l' || s[i] == 'L')) i++;
                return v;
            }
            if (identStart(s[i])) {
                while (i < s.size() && identCont(s[i])) i++;
                return 0;
            }
            bad(std::string("this condition has a stray '") + s[i] + "'");
        }
        long long unary() {
            skip();
            const char op = i < s.size() ? s[i] : '\0';
            if (take("!") || take("~") || take("-") || take("+")) {
                deeper();
                const long long v = unary();
                depth--;
                return op == '!' ? !v : op == '~' ? ~v : op == '-' ? -v : v;
            }
            return primary();
        }
        long long mul() {
            long long v = unary();
            for (;;) {
                skip();
                if (take("*")) v = v * unary();
                else if (take("/") || take("%")) {
                    const bool divide = s[i - 1] == '/';
                    long long r = unary();
                    if (r == 0) { if (!dead) bad("division by zero in this condition"); v = 0; continue; }
                    // LLONG_MIN / -1 overflows: as the machine would wrap it, without the trap
                    if (r == -1) { v = divide ? static_cast<long long>(0ULL - static_cast<unsigned long long>(v)) : 0; continue; }
                    v = divide ? v / r : v % r;
                }
                else return v;
            }
        }
        long long add() {
            long long v = mul();
            for (;;) {
                skip();
                if (take("+")) v = v + mul();
                else if (take("-")) v = v - mul();
                else return v;
            }
        }
        long long shift() {
            long long v = add();
            for (;;) {
                skip();
                if (take("<<")) v = v << add();
                else if (take(">>")) v = v >> add();
                else return v;
            }
        }
        long long rel() {
            long long v = shift();
            for (;;) {
                skip();
                if (take("<=")) v = v <= shift();
                else if (take(">=")) v = v >= shift();
                else if (take("<")) v = v < shift();
                else if (take(">")) v = v > shift();
                else return v;
            }
        }
        long long eq() {
            long long v = rel();
            for (;;) {
                skip();
                if (take("==")) v = v == rel();
                else if (take("!=")) v = v != rel();
                else return v;
            }
        }
        long long bitAnd() { long long v = eq(); for (;;) { skip(); if (take("&")) v = v & eq(); else return v; } }
        long long bitXor() { long long v = bitAnd(); for (;;) { skip(); if (take("^")) v = v ^ bitAnd(); else return v; } }
        long long bitOr()  { long long v = bitXor(); for (;;) { skip(); if (take("|")) v = v | bitXor(); else return v; } }
        long long land() {
            long long v = bitOr();
            for (;;) {
                skip();
                if (!take("&&")) return v;
                const bool skipped = !v;
                if (skipped) dead++;
                long long r = bitOr();
                if (skipped) dead--;
                v = (v && r);
            }
        }
        long long lor() {
            long long v = land();
            for (;;) {
                skip();
                if (!take("||")) return v;
                const bool skipped = v != 0;
                if (skipped) dead++;
                long long r = land();
                if (skipped) dead--;
                v = (v || r);
            }
        }
        long long cond() {
            long long c = lor();
            skip();
            if (!take("?")) return c;
            deeper();
            if (!c) dead++;
            long long a = cond();
            if (!c) dead--;
            skip();
            if (!take(":")) bad("this condition is missing the ':' of a '?:'");
            if (c) dead++;
            long long b = cond();
            if (c) dead--;
            depth--;
            return c ? a : b;
        }
    };

    if (trim(expanded).empty())
        fail(fileIndex, lineNo, line, 0, "this directive needs a condition");

    E e{ this, expanded, fileIndex, lineNo, line };
    long long v = e.cond();
    e.skip();
    if (e.i != expanded.size())
        fail(fileIndex, lineNo, line, 0,
             "this condition has something left over: '" + expanded.substr(e.i) + "'");
    return v;
}

static std::string stripComments(const std::string &s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ) {
        if (s[i] == '"' || s[i] == '\'') {
            char quote = s[i];
            out += s[i++];
            while (i < s.size() && s[i] != quote) {
                if (s[i] == '\\' && i + 1 < s.size()) out += s[i++];
                if (i < s.size()) out += s[i++];
            }
            if (i < s.size()) out += s[i++];
            continue;
        }
        if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '*') {
            i += 2;
            while (i + 1 < s.size() && !(s[i] == '*' && s[i + 1] == '/')) i++;
            i = i + 1 < s.size() ? i + 2 : s.size();
            out += ' ';
            continue;
        }
        if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '/') { out += ' '; break; }
        out += s[i++];
    }
    return out;
}

void Preprocessor::directive(const std::string &line, int fileIndex, int lineNo) {
    std::size_t i = line.find('#') + 1;
    while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) i++;

    std::size_t nameStart = i;
    while (i < line.size() && identCont(line[i])) i++;
    std::string what = line.substr(nameStart, i - nameStart);
    std::string rest = trim(line.substr(i));

    if (what == "ifdef" || what == "ifndef") {
        // One name, a comment being whitespace by now: `#ifndef _WIN32 /* why */` asks about _WIN32.
        std::string name = trim(stripComments(rest));
        if (name.empty() || !identStart(name[0]))
            fail(fileIndex, lineNo, line, nameStart, "'#" + what + "' needs a name");
        std::size_t e = 0;
        while (e < name.size() && identCont(name[e])) e++;
        if (!trim(name.substr(e)).empty())
            fail(fileIndex, lineNo, line, nameStart, "'#" + what + "' takes one name, and '" + trim(name.substr(e)) + "' follows it");
        name = name.substr(0, e);
        bool defined = macros_.count(name) != 0;
        bool want = (what == "ifdef") ? defined : !defined;
        bool on = emitting() && want;
        conds_.push_back(Cond{ on, on, false });
        return;
    }
    if (what == "if") {
        bool on = emitting() && evalCondition(stripComments(rest), fileIndex, lineNo, line) != 0;
        conds_.push_back(Cond{ on, on, false });
        return;
    }
    if (what == "elif") {
        if (conds_.empty())
            fail(fileIndex, lineNo, line, nameStart, "'#elif' with no '#if'");
        if (conds_.back().seenElse)
            fail(fileIndex, lineNo, line, nameStart, "'#elif' after '#else'");
        Cond &c = conds_.back();
        if (c.taken || !parentEmitting()) {
            c.active = false;
            return;
        }
        c.active = evalCondition(stripComments(rest), fileIndex, lineNo, line) != 0;
        if (c.active) c.taken = true;
        return;
    }
    if (what == "else") {
        if (conds_.empty())
            fail(fileIndex, lineNo, line, nameStart, "'#else' with no '#if'");
        if (conds_.back().seenElse)
            fail(fileIndex, lineNo, line, nameStart, "a second '#else'");
        Cond &c = conds_.back();
        c.seenElse = true;
        c.active = !c.taken && parentEmitting();
        c.taken = true;
        return;
    }
    if (what == "endif") {
        if (conds_.empty())
            fail(fileIndex, lineNo, line, nameStart, "'#endif' with no '#if'");
        conds_.pop_back();
        return;
    }
    if (!emitting()) return;

    if (what == "define") {
        std::size_t j = 0;
        while (j < rest.size() && identCont(rest[j])) j++;
        std::string name = rest.substr(0, j);
        if (name.empty() || !identStart(name[0]))
            fail(fileIndex, lineNo, line, nameStart, "'#define' needs a name");
        if (j < rest.size() && rest[j] == '(') {
            std::vector<std::string> params;
            bool variadic = false;
            std::size_t k = j + 1;
            for (;;) {
                while (k < rest.size() && std::isspace(static_cast<unsigned char>(rest[k]))) k++;
                if (k < rest.size() && rest[k] == ')') { k++; break; }
                if (rest.compare(k, 3, "...") == 0) {
                    variadic = true;
                    k += 3;
                    while (k < rest.size() &&
                           std::isspace(static_cast<unsigned char>(rest[k]))) k++;
                    if (k >= rest.size() || rest[k] != ')')
                        fail(fileIndex, lineNo, line, nameStart,
                             "'...' has to be the last thing in a parameter list");
                    k++;
                    break;
                }
                std::size_t start = k;
                while (k < rest.size() && identCont(rest[k])) k++;
                std::string param = rest.substr(start, k - start);
                if (param.empty() || !identStart(param[0]))
                    fail(fileIndex, lineNo, line, nameStart,
                         "'" + name + "' has a parameter list this is not a name in");
                for (const std::string &p : params)
                    if (p == param)
                        fail(fileIndex, lineNo, line, nameStart,
                             "'" + name + "' names the parameter '" + param + "' twice");
                params.push_back(param);
                while (k < rest.size() && std::isspace(static_cast<unsigned char>(rest[k]))) k++;
                if (rest.compare(k, 3, "...") == 0)
                    fail(fileIndex, lineNo, line, nameStart,
                         "'" + param + "...' is GNU's named variadic parameter, "
                         "which is not supported - write '...' and use __VA_ARGS__");
                if (k < rest.size() && rest[k] == ',') {
                    k++;
                    std::size_t look = k;
                    while (look < rest.size() &&
                           std::isspace(static_cast<unsigned char>(rest[look]))) look++;
                    if (look < rest.size() && rest[look] == ')')
                        fail(fileIndex, lineNo, line, nameStart,
                             "'" + name + "' has a ',' with no parameter after it");
                    continue;
                }
                if (k < rest.size() && rest[k] == ')') { k++; break; }
                fail(fileIndex, lineNo, line, nameStart,
                     "'" + name + "' has a parameter list that is missing its ')'");
            }
            Macro m;
            m.body = trim(stripComments(rest.substr(k)));
            m.functionLike = true;
            m.params = params;
            m.variadic = variadic;

            if (!variadic) {
                std::size_t v = m.body.find("__VA_ARGS__");
                if (v != std::string::npos)
                    fail(fileIndex, lineNo, line, nameStart,
                         "'" + name + "' uses __VA_ARGS__ but has no '...' in its "
                         "parameter list");
            }

            for (std::size_t q = 0; q < m.body.size(); q++) {
                if (m.body[q] == '"' || m.body[q] == '\'') {
                    char quote = m.body[q++];
                    while (q < m.body.size() && m.body[q] != quote) {
                        if (m.body[q] == '\\') q++;
                        q++;
                    }
                    continue;
                }
                if (m.body[q] != '#') continue;
                if (q + 1 < m.body.size() && m.body[q + 1] == '#') { q++; continue; }
                std::size_t r = q + 1;
                while (r < m.body.size() &&
                       std::isspace(static_cast<unsigned char>(m.body[r]))) r++;
                std::size_t startName = r;
                while (r < m.body.size() && identCont(m.body[r])) r++;
                std::string after = m.body.substr(startName, r - startName);
                bool isParam = (variadic && after == "__VA_ARGS__");
                for (const std::string &pn : params)
                    if (pn == after) { isParam = true; break; }
                if (!isParam)
                    fail(fileIndex, lineNo, line, nameStart,
                         after.empty()
                             ? "'#' needs a parameter of '" + name + "' after it"
                             : "'#' needs a parameter of '" + name + "' after it, and '" +
                               after + "' is not one");
                q = r - 1;
            }
            m.file = fileIndex;
            m.line = lineNo;
            defineMacro(name, m, fileIndex, lineNo, line, nameStart);
            return;
        }
        Macro m;
        m.body = trim(stripComments(rest.substr(j)));
        m.file = fileIndex;
        m.line = lineNo;
        defineMacro(name, m, fileIndex, lineNo, line, nameStart);
        return;
    }
    if (what == "undef") {
        if (rest.empty())
            fail(fileIndex, lineNo, line, nameStart, "'#undef' needs a name");
        macros_.erase(rest);
        return;
    }
    if (what == "include") {

        if (!rest.empty() && rest[0] != '"' && rest[0] != '<') {
            rest = expandLine(rest, fileIndex, lineNo);
            while (!rest.empty() && (rest.back() == ' ' || rest.back() == '\t'))
                rest.pop_back();
        }
        if (rest.empty() || (rest[0] != '"' && rest[0] != '<'))
            fail(fileIndex, lineNo, line, nameStart,
                 "'#include' needs \"a file\" in quotes or <a file> in angle brackets");
        bool angled = rest[0] == '<';
        char closer = angled ? '>' : '"';
        std::size_t close = rest.find(closer, 1);
        if (close == std::string::npos)
            fail(fileIndex, lineNo, line, nameStart,
                 std::string("'#include' is missing its '") + closer + "'");
        std::string name = rest.substr(1, close - 1);
        if (name.empty())
            fail(fileIndex, lineNo, line, nameStart, "'#include' names no file");

        if (depth_ >= kMaxIncludeDepth)
            fail(fileIndex, lineNo, line, nameStart,
                 "'#include' is more than " + std::to_string(kMaxIncludeDepth) +
                 " deep - a file probably includes itself");

        std::vector<std::string> tried;
        std::string path = resolveInclude(name, angled, fileIndex, tried);
        if (path.empty()) {
            std::string where;
            for (std::size_t k = 0; k < tried.size(); k++)
                where += (k ? ", " : "") + tried[k];
            fail(fileIndex, lineNo, line, nameStart,
                 "cannot find " + (angled ? "<" + name + ">" : "\"" + name + "\"") +
                 " - looked in " + where);
        }

        files_.push_back(path);
        int index = static_cast<int>(files_.size()) - 1;
        depth_++;
        processFile(path, index);
        depth_--;
        return;
    }
    if (what == "error") {
        fail(fileIndex, lineNo, line, nameStart,
             rest.empty() ? "#error" : "#error " + rest);
    }

    if (what == "line") {
        std::vector<std::string> busy;
        std::string spec = trim(expandText(rest, busy, fileIndex, lineNo, false));
        std::size_t i2 = 0;
        while (i2 < spec.size() && std::isdigit(static_cast<unsigned char>(spec[i2]))) i2++;
        if (i2 == 0)
            fail(fileIndex, lineNo, line, nameStart,
                 spec.empty() ? "'#line' needs a line number after it"
                              : "'#line' needs a line number, and '" + spec +
                                "' is not one");

        long long want = std::strtoll(spec.substr(0, i2).c_str(), nullptr, 10);
        if (want <= 0)
            fail(fileIndex, lineNo, line, nameStart,
                 "'#line' needs a positive line number, not " + spec.substr(0, i2));
        lineDelta_ = static_cast<int>(want) - (physLine_ + 1);

        std::string tail = trim(spec.substr(i2));
        if (tail.empty()) return;
        if (tail.size() < 2 || tail[0] != '"' || tail[tail.size() - 1] != '"')
            fail(fileIndex, lineNo, line, nameStart,
                 "after the line number '#line' takes a file name in quotes, "
                 "and " + tail + " is not one");

        files_.push_back(tail.substr(1, tail.size() - 2));
        fileOverride_ = static_cast<int>(files_.size()) - 1;
        return;
    }

    if (what == "pragma") {
        // 1.4: `#pragma pack` is refused for the C6747, as cpp11 refuses it - its loads are aligned only, and a packed
        // structure laid out unpacked reads every field after the first from the wrong byte (the electrical
        // engineer's trial of cpp11 1.83: a UART frame overlaid by a struct, sizeof 6 where TI's cl6x gives 5).
        // TI's placement and alignment pragmas are ignored, as every other pragma is, but said.
        const std::string p = trim(stripComments(rest));
        std::size_t e = 0;
        while (e < p.size() && identCont(p[e])) e++;
        const std::string word = p.substr(0, e);
        if (word == "pack" && macros_.count("__TMS320C6X__") != 0)
            fail(fileIndex, lineNo, line, nameStart, "'#pragma pack' is not supported for the C6747: its loads are "
                 "aligned only, and c90 does not pack a structure - read the bytes one by one instead");
        if (word == "DATA_ALIGN")
            warn(fileIndex, lineNo, line, nameStart, "'#pragma DATA_ALIGN' is TI's, and c90 ignores it - C90 has no "
                 "way to align an object further; build that object with cpp11 and alignas(N)");
        // 1.29: CODE_SECTION is honoured on the C6747 (the user, 2026-12-22: selected functions placed at an address of
        // their own by the linker command file - `.text:fast > 0xC1000000`). The function's code goes into the section
        // named, as TI's cl6x puts it there, and its unwind entry into .c6xabi.exidx:<section>, which asm6x ties to it. The
        // form is TI's for C, (function, "section"); a function never defined in the file leaves the pragma without effect,
        // as in TI's. Elsewhere, and DATA_SECTION everywhere, it is ignored and said, as before.
        else if (word == "CODE_SECTION" && macros_.count("__TMS320C6X__") != 0) {
            const std::string arg = trim(p.substr(e));
            std::string fn, sec;
            if (arg.size() >= 2 && arg[0] == '(' && arg[arg.size() - 1] == ')') {
                const std::string in = arg.substr(1, arg.size() - 2);
                const std::size_t comma = in.find(',');
                if (comma != std::string::npos) {
                    fn = trim(in.substr(0, comma));
                    const std::string s = trim(in.substr(comma + 1));
                    if (s.size() >= 2 && s[0] == '"' && s[s.size() - 1] == '"') sec = s.substr(1, s.size() - 2);
                }
            }
            bool good = !fn.empty() && !(fn[0] >= '0' && fn[0] <= '9') && !sec.empty();
            for (char c : fn) if (!identCont(c)) good = false;
            for (char c : sec) if (c == '"' || c == '\\' || c == ' ' || c == '\t') good = false;
            if (!good)
                fail(fileIndex, lineNo, line, nameStart, "'#pragma CODE_SECTION' takes the function's name and the section's "
                     "in quotes: #pragma CODE_SECTION(isr, \".text:isr\")");
            codeSections_[fn] = sec;
        }
        else if (word == "DATA_SECTION" || word == "CODE_SECTION")
            warn(fileIndex, lineNo, line, nameStart, "'#pragma " + word + "' is TI's, and c90 ignores it - the " +
                 (word == "DATA_SECTION" ? std::string("object stays in the section c90 gives it (.bss, .data or .const)")
                                         : std::string("function stays in .text")) +
                 ", which the linker command file places like any other");
        // 1.9: TI's INTERRUPT makes the function an interrupt service routine - what it uses saved, the return
        // through IRP, NRP for NMI_INTERRUPT. Read and dropped, as it was, it left an ordinary function: B B3 at its
        // end and A3, A4 and A6 written over under the interrupted code, with nothing said (the trial of
        // declarations against CCS 7.4, 2026-12-04). The keyword `interrupt` is refused; so is this, where the
        // code is the C6747's. On another target no interrupt comes, and the function is what it reads as.
        // 1.10: and now it is one. The pragma becomes the prototype the keyword would have written -
        // `__interrupt void isr(void);` - which the parser reads as it reads `interrupt void isr(void);`: the function
        // of that name, defined anywhere in the file, is entered from the vector table and returns through IRP.
        else if (word == "INTERRUPT" || word == "NMI_INTERRUPT") {
            if (macros_.count("__TMS320C6X__") != 0) {
                const std::string arg = trim(p.substr(e));
                std::string name = arg.size() >= 2 && arg[0] == '(' && arg[arg.size() - 1] == ')' ? trim(arg.substr(1, arg.size() - 2)) : std::string();
                bool good = !name.empty() && !(name[0] >= '0' && name[0] <= '9');
                for (char c : name) if (!identCont(c)) good = false;
                if (!good)
                    fail(fileIndex, lineNo, line, nameStart, "'#pragma " + word + "' takes the function's name in "
                         "parentheses: #pragma " + word + "(isr)");
                emitLine((word == "INTERRUPT" ? "__interrupt void " : "__nmi_interrupt void ") + name + "(void);", fileIndex, lineNo);
                return;
            }
            warn(fileIndex, lineNo, line, nameStart, "'#pragma " + word + "' is TI's, and c90 ignores it - the "
                 "function is an ordinary one here, not an interrupt service routine");
        }
        return;
    }
    if (what.empty()) return;

    fail(fileIndex, lineNo, line, nameStart, "unknown directive '#" + what + "'");
}

void Preprocessor::processFile(const std::string &path, int fileIndex) {
    Source file = Source::fromFile(path);
    std::string text = file.text();
    int trigraphLine = 0;
    std::size_t trigraphColumn = 0;
    const int trigraphs = text.find("??") == std::string::npos ? 0 : replaceTrigraphs(text, &trigraphLine, &trigraphColumn);
    if (trigraphs != 0) {
        const std::vector<std::string> raw = splitLines(file.text());
        const std::string shown = trigraphLine - 1 < static_cast<int>(raw.size()) ? raw[trigraphLine - 1] : std::string();
        warn(fileIndex, trigraphLine, shown, trigraphColumn,
             std::to_string(trigraphs) + (trigraphs == 1 ? " trigraph" : " trigraphs") + " in this file, the first here, " +
             "replaced as C90 5.2.1.1 asks (?\?/ is '\\', ?\?( is '[', ...) - Microsoft's cl leaves them as they are " +
             "unless it is given /Zc:trigraphs");
    }
    std::vector<std::string> lines = splitLines(text);

    std::size_t condsAtEntry = conds_.size();

    int savedDelta = lineDelta_, savedFile = fileOverride_, savedPhys = physLine_;
    lineDelta_ = 0;
    fileOverride_ = -1;

    for (std::size_t n = 0; n < lines.size(); n++) {
        const std::string &line = lines[n];
        physLine_ = static_cast<int>(n) + 1;

        int lineNo = physLine_ + lineDelta_;
        int shownFile = (fileOverride_ >= 0) ? fileOverride_ : fileIndex;

        std::size_t first = 0;
        while (first < line.size() &&
               std::isspace(static_cast<unsigned char>(line[first]))) first++;
        if (!inBlockComment_ && first < line.size() && line[first] == '#') {
            directive(line, shownFile, lineNo);
            continue;
        }

        if (!emitting()) {
            expandLine(line, shownFile, lineNo);
            continue;
        }

        std::string logical = line;
        while (hasOpenCall(logical) && n + 1 < lines.size()) {
            n++;
            logical += " ";
            logical += lines[n];
        }
        emitLine(expandLine(logical, shownFile, lineNo), shownFile, lineNo);
    }

    if (conds_.size() != condsAtEntry)
        fail(fileOverride_ >= 0 ? fileOverride_ : fileIndex,
             static_cast<int>(lines.size()) + lineDelta_,
             lines.empty() ? std::string() : lines.back(), 0,
             "a conditional in this file was never closed by '#endif'");

    lineDelta_ = savedDelta;
    fileOverride_ = savedFile;
    physLine_ = savedPhys;
}

Source Preprocessor::run() {

    for (const std::pair<std::string, std::string> &p : predefined_) {
        Macro m;
        m.body = p.second;
        macros_[p.first] = m;
    }

    files_.push_back(path_);
    processFile(path_, 0);
    Source s(path_, out_, files_, lines_);
    s.codeSections = codeSections_;
    return s;
}

// a file found in one of the compiler's own header folders (Driver's standard ones), in any case and either slash
bool Preprocessor::inSystemDirectory(int file) const {
    if (file < 0 || static_cast<std::size_t>(file) >= files_.size()) return false;
    auto norm = [](std::string s) {
        for (char &c : s) { if (c == '\\') c = '/'; else c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
        return s;
    };
    const std::string f = norm(files_[static_cast<std::size_t>(file)]);
    for (const std::string &d : systemDirs_) {
        std::string dir = norm(d);
        if (!dir.empty() && dir.back() != '/') dir += '/';
        if (!dir.empty() && f.compare(0, dir.size(), dir) == 0) return true;
    }
    return false;
}

// **A macro defined again** (1.14; the review of 2026-12-14 - c90 said nothing, where cpp11 refused or warned): the
// same definition is no news (C90 6.8.3: the same parameters and the same replacement, its white space aside); a
// different one is said - as the library's against the program's, or as the program's own twice - and the later is
// taken, as cl6x and gcc take it. A warning, not an error: old TI and board sources define a macro twice, and C90
// asks a diagnostic, not a refusal.
void Preprocessor::defineMacro(const std::string &name, Macro m, int fileIndex, int lineNo, const std::string &line,
                               std::size_t column) {
    // White space between tokens counts as one; inside a string or character literal every character counts (1.17:
    // `"a  b"` and `"a b"` are two definitions).
    auto squeezed = [](const std::string &s) {
        std::string r;
        bool space = false;
        char quote = 0;
        for (std::size_t i = 0; i < s.size(); i++) {
            const char c = s[i];
            if (quote != 0) {
                r += c;
                if (c == '\\' && i + 1 < s.size()) r += s[++i];
                else if (c == quote) quote = 0;
                continue;
            }
            if (std::isspace(static_cast<unsigned char>(c))) { space = !r.empty(); continue; }
            if (c == '"' || c == '\'') quote = c;
            if (space) r += ' ';
            space = false;
            r += c;
        }
        return r;
    };
    auto it = macros_.find(name);
    // **Against a -D or the compiler's own** (1.17): `-DX=1` and then `#define X 2` in the program was taken without a
    // word (C90 6.8.3 asks a diagnostic; cl gives C4005). The library's headers are not told of it.
    if (it != macros_.end() && it->second.line == 0 && !inSystemDirectory(fileIndex)) {
        const Macro &o = it->second;
        if (!(o.functionLike == m.functionLike && o.variadic == m.variadic && o.params == m.params &&
              squeezed(o.body) == squeezed(m.body)))
            warn(fileIndex, lineNo, line, column, "'" + name + "' is a macro already, defined differently by the compiler "
                 "or the command line - C90 6.8.3 asks for one definition; this later one is taken");
    }
    if (it != macros_.end() && it->second.line != 0) {
        const Macro &o = it->second;
        const bool same = o.functionLike == m.functionLike && o.variadic == m.variadic && o.params == m.params &&
                          squeezed(o.body) == squeezed(m.body);
        if (!same) {
            const std::string there = files_[static_cast<std::size_t>(o.file)] + ":" + std::to_string(o.line);
            if (inSystemDirectory(o.file) && !inSystemDirectory(fileIndex))
                warn(fileIndex, lineNo, line, column, "'" + name + "' was defined differently at " + there +
                     ", a header of the library's - this program's definition is the one taken");
            else if (inSystemDirectory(fileIndex) && !inSystemDirectory(o.file))
                warn(fileIndex, lineNo, line, column, "'" + name + "' is defined again here, by a header of the " +
                     "library's, differently from the program's at " + there + " - the library's is the one taken from here on");
            else
                warn(fileIndex, lineNo, line, column, "'" + name + "' is a macro already, defined differently at " + there +
                     " - C90 6.8.3 asks for one definition; this later one is taken");
        }
    }
    macros_[name] = m;
}
