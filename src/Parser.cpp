#include "Parser.h"
#include "Source.h"
#include "../../C++Optimize/src/CLibraryHeader.h"

#include <climits>
#include <cmath>
#include <cstring>

static int alignTo(int n, int a) { return (n + a - 1) / a * a; }

// The slot a struct value is kept in when a member is read from it (1.21, C12).
static const char *const kRvalueStruct = "$member";
static bool isLvalue(const Expr &e);

const Token &Parser::peekAt(std::size_t n) const {
    std::size_t i = at_ + n;
    return i < tokens_.size() ? tokens_[i] : tokens_.back();
}

bool Parser::consume(const char *s) {
    if (!peek().is(s)) return false;
    at_++;
    return true;
}

// `__restrict` (and `__restrict__`, which the lexer spells so) is the qualifier wherever it stands after a '*'.
// `restrict` is a name to C90, which a program may use, so it is the qualifier only where a name could not end the
// declarator: before another name, a '*', a '(' or a qualifier - `short *restrict d`, `int *restrict *pp` - and,
// where the declarator may have no name (a parameter, a cast), before ')' or ',' as well - `f(short *restrict)`.
bool Parser::consumeRestrict(bool nameOptional) {
    if (consume("__restrict")) return true;
    if (!peek().is("restrict")) return false;
    const Token &next = peekAt(1);
    const bool qualifier = next.kind == TokenKind::Ident || next.is("*") || next.is("(") || next.is("const") ||
                           next.is("volatile") || (nameOptional && (next.is(")") || next.is(",")));
    if (qualifier) at_++;
    return qualifier;
}

void Parser::expect(const char *s) {
    if (!peek().is(s)) {
        // A missing ';' is said where it belongs - just after the token before it, when that token ends its line
        // (as cpp11 says it) - not at the start of the next statement, a line further down.
        std::size_t pos = peek().pos;
        if (std::strcmp(s, ";") == 0 && at_ > 0) {
            const Token &before = tokens_[at_ - 1];
            Source::Place a = src_.locate(before.pos), b = src_.locate(pos);
            if (a.file != b.file || a.line != b.line)
                pos = before.pos + (before.text.empty() ? 1 : before.text.size());
        }
        src_.fail(pos, std::string("expected '") + s + "'");
    }
    at_++;
}

std::string Parser::expectIdent(const char *what) {
    if (peek().kind != TokenKind::Ident)
        src_.fail(peek().pos, std::string("expected ") + what);
    std::string name = peek().text;
    at_++;
    return name;
}

long long Parser::expectNumber(const char *what) {
    if (peek().kind != TokenKind::Num)
        src_.fail(peek().pos, std::string("expected ") + what);
    long long v = peek().value;
    at_++;
    return v;
}

const Type *Parser::findTypedef(const std::string &name) const {
    auto it = typedefIndex_.find(name);
    return it == typedefIndex_.end() ? nullptr : typedefs_[it->second].type;
}

const Parser::EnumConst *Parser::findEnum(const std::string &name) const {
    auto it = enumIndex_.find(name);
    return it == enumIndex_.end() ? nullptr : &enums_[it->second];
}

bool Parser::atTypeName() const {
    static const char *const t[] = { "void", "char", "short", "int", "long",
                                     "signed", "unsigned", "float", "double",
                                     "struct", "union", "enum",
                                     "const", "volatile" };
    for (const char *k : t)
        if (peek().is(k)) return true;
    return peek().kind == TokenKind::Ident && findTypedef(peek().text) != nullptr;
}

bool Parser::atDeclarationStart() const {

    return atTypeName() || peek().is("static") || peek().is("extern")
        || peek().is("register") || peek().is("auto") || peek().is("typedef") || peek().is("inline");
}

Parser::Nesting::Nesting(Parser *pp, std::size_t pos, const char *what) : p(pp) {
    if (++p->nesting_ <= kMaxNesting) return;
    p->nesting_--;
    p->src_.fail(pos, std::string("this ") + what + " is nested more than " + std::to_string(kMaxNesting) +
                      " levels deep - parentheses, operators, blocks, statements, initialisers and declarators "
                      "counted together - and the compiler, which follows the program's nesting with its own, "
                      "stops here rather than run out of stack");
}

void Parser::link(std::size_t pos, int n) {
    chain_ += n;
    if (chain_ <= kMaxChain) return;
    src_.fail(pos, "this expression is a chain of more than " + std::to_string(kMaxChain) + " operators - binary "
                   "operators, commas, and subscripts, calls and member accesses counted twice - and the compiler, "
                   "which follows a chain down as deep as it is long, stops here rather than run out of stack: "
                   "split the expression over several statements");
}

// The type a tag names here (C90 6.1.2.1, 6.5.2.3). At file scope the TypeTable's, as always. In a block, the
// innermost block's tag of that name; a declaration (`{` or `;` after the tag) makes a new one in this block
// unless this block has the tag already. No block's tag in sight: the file's, if the file has one - and if it has
// none, the use itself declares the tag in this block (6.5.2.3), incomplete, for a later `struct t { ... }` here to
// complete: `struct t *p; struct t { int a; } v; p = &v;` is one type, and so are two structs of a block that
// point at each other. (As first written, 1.20 made the file a tag for the use and the block another for the
// definition - "the left of '=' is 'struct t *' and this is 'struct t *'" - which the review of WP2.1 found.)
Type *Parser::tagType(Kind kind, const std::string &tag, bool declaresHere) {
    if (tagStarts_.empty()) return types_.structType(kind, tag);
    const std::size_t from = tagStarts_.back();
    for (std::size_t i = blockTags_.size(); i-- > 0;)
        if (blockTags_[i].kind == kind && blockTags_[i].tag == tag) {
            if (!declaresHere || i >= from) return blockTags_[i].type;
            break;
        }
    if (!declaresHere)
        if (Type *file = types_.findStruct(kind, tag)) return file;
    Type *t = types_.freshStruct(kind, tag);
    blockTags_.push_back(BlockTag{ kind, tag, t });
    return t;
}

const Type *Parser::structOrUnionSpecifier(Kind kind) {
    const char *what = kind == Kind::Struct ? "struct" : "union";
    std::size_t pos = peek().pos;

    std::string tag;
    if (peek().kind == TokenKind::Ident) { tag = peek().text; at_++; }

    // `struct s { ... }` and `struct s;` declare the tag in this scope; any other use names the one in sight
    const bool declaresHere = peek().is("{") || peek().is(";");
    Type *type = tag.empty() ? types_.anonymousStruct(kind)
                             : tagType(kind, tag, declaresHere);

    if (!peek().is("{")) {
        if (tag.empty()) src_.fail(pos, std::string(what) + " needs a tag or a body");
        return type;
    }
    Nesting nest(this, peek().pos, (std::string(what) + " body").c_str());
    at_++;

    if (type->isComplete())
        src_.fail(pos, std::string(what) + " " + tag + " is defined twice");

    // C90 6.5.2.1: the members of one struct or union have names of their own (1.20, C15 C) - 1.19 took a second
    // member of a name without a word, and a use of it reached the first. cl6x: "has already been declared".
    auto memberAgain = [&](const std::vector<Member> &ms, const Declared &d) {
        if (d.name.empty()) return;
        for (const Member &m : ms)
            if (m.name == d.name)
                src_.fail(d.pos, "member '" + d.name + "' is declared twice in " + what +
                                 (tag.empty() ? std::string() : " " + tag));
    };

    std::vector<Member> members;
    int widest = 1;
    long long bitCursor = 0;
    long long widestBits = 0;
    // **The Microsoft ABI allocates bit-fields in units of the declared type**, a new unit when
    // the type changes or the open one is full, the whole unit charged; Itanium packs them end to
    // end. Found by TriLab against cl: {char; unsigned:6; unsigned:6; int} is 12 bytes there and was 8 here.
    const bool msBits = target_.microsoftLayout();
    long long msUnitStart = 0, msUnitBits = 0;
    // Opens a unit of this type for a field of w bits, unless the open one is
    // of the type and has the room; the open one is charged whole first.
    auto msOpenUnit = [&](long long unitBits, long w, int a) {
        if (msUnitBits == unitBits && bitCursor - msUnitStart + w <= msUnitBits)
            return;
        const long long full = msUnitBits != 0 ? msUnitStart + msUnitBits : bitCursor;
        const long long byteCursor = ((bitCursor > full ? bitCursor : full) + 7) / 8;
        msUnitStart = alignTo(byteCursor, a) * 8;
        msUnitBits = unitBits;
        bitCursor = msUnitStart;
    };

    while (!peek().is("}")) {
        if (peek().kind == TokenKind::End) src_.fail(pos, "unclosed '{'");
        StorageClass msc;
        const Type *base = specifiers(&msc);
        const int baseEnum = lastEnum_;
        if (msc != StorageNone)
            src_.fail(peek().pos, "a storage class on a member is not supported yet");
        for (;;) {
            if (peek().is(":")) {
                std::size_t cpos = peek().pos;
                at_++;
                long w = constantExpression("a bit-field width");
                if (!base->isInteger())
                    src_.fail(cpos, "a bit-field must have an integer type, not '" +
                                    base->describe() + "'");
                long long unitBits = base->size(target_) * 8;
                if (w < 0 || w > unitBits)
                    src_.fail(cpos, "a bit-field of " + std::to_string(w) +
                                    " bits does not fit in '" + base->describe() + "'");
                int a = base->align(target_);
                // A zero-width bit-field does not raise the struct's alignment,
                // on either ABI: {char a; int :0; char b;} is 2 bytes aligned 1 on Microsoft.
                if (a > widest && w != 0) widest = a;
                if (w == 0) {
                    // Itanium rounds to the next unit of this type; Microsoft
                    // closes the open unit whole, then aligns to the type.
                    if (msBits) {
                        if (msUnitBits != 0) {
                            bitCursor = alignTo(msUnitStart + msUnitBits,
                                                static_cast<long long>(a) * 8);
                            msUnitBits = 0;
                        } else {
                            bitCursor = alignTo(bitCursor, 8);
                        }
                    } else {
                        bitCursor = alignTo(bitCursor, unitBits);
                    }
                } else if (kind != Kind::Union) {
                    if (msBits) {
                        msOpenUnit(unitBits, w, a);
                        bitCursor += w;
                    } else {
                        if (bitCursor % unitBits + w > unitBits)
                            bitCursor = alignTo(bitCursor, unitBits);
                        bitCursor += w;
                    }
                }
                if (kind == Kind::Union && w > unitBits) w = unitBits;
                if (kind == Kind::Union && w > widestBits) widestBits = w;
                if (!consume(",")) break;
                continue;
            }

            Declared d = declarator(base);

            if (peek().is(":")) {
                std::size_t cpos = peek().pos;
                at_++;
                long w = constantExpression("a bit-field width");
                if (!d.type->isInteger())
                    src_.fail(d.pos, "a bit-field must have an integer type, not '" +
                                     d.type->describe() + "'");
                long long unitBits = d.type->size(target_) * 8;
                if (w < 0)
                    src_.fail(cpos, "'" + d.name + "' has a bit-field width of " +
                                    std::to_string(w) + ", which cannot be negative");
                if (w == 0)
                    src_.fail(cpos, "'" + d.name + "' has a bit-field width of 0; "
                                    "only an unnamed bit-field may be zero, and it "
                                    "means 'start the next storage unit'");
                if (w > unitBits)
                    src_.fail(cpos, "'" + d.name + "' is " + std::to_string(w) +
                                    " bits, which does not fit in '" +
                                    d.type->describe() + "'");

                int a = d.type->align(target_);
                if (a > widest) widest = a;

                long long at, bitOff;
                if (kind == Kind::Union) {
                    at = 0;
                    bitOff = 0;
                    if (w > widestBits) widestBits = w;
                } else if (msBits) {
                    msOpenUnit(unitBits, w, a);
                    at = msUnitStart / 8;
                    bitOff = bitCursor - msUnitStart;
                    bitCursor += w;
                } else {
                    if (bitCursor % unitBits + w > unitBits)
                        bitCursor = alignTo(bitCursor, unitBits);
                    at = (bitCursor / unitBits) * d.type->size(target_);
                    bitOff = bitCursor % unitBits;
                    bitCursor += w;
                }
                memberAgain(members, d);
                members.push_back(Member{ d.name, d.type, static_cast<int>(at),
                                          static_cast<int>(w),
                                          static_cast<int>(bitOff) });
                if (!consume(",")) break;
                continue;
            }

            if (!d.type->isComplete())
                src_.fail(d.pos, "'" + d.name + "' has an incomplete type");
            int a = d.type->align(target_);
            if (a > widest) widest = a;
            // A plain member goes after the open unit whole, and closes it.
            const long long openEnd = (msBits && msUnitBits != 0)
                ? msUnitStart + msUnitBits : bitCursor;
            long long byteCursor = ((bitCursor > openEnd ? bitCursor : openEnd) + 7) / 8;
            long long at = (kind == Kind::Union) ? 0 : alignTo(byteCursor, a);
            memberAgain(members, d);
            members.push_back(Member{ d.name, d.type, static_cast<int>(at) });
            members.back().enumType = enumOf(d.type, base, baseEnum);
            long long endBits = (at + d.type->size(target_)) * 8;
            if (kind == Kind::Union) { if (endBits > widestBits) widestBits = endBits; }
            else bitCursor = endBits;
            msUnitBits = 0;
            if (!consume(",")) break;
        }
        expect(";");
    }
    expect("}");

    // The open unit's full width counts toward the size, not just the bits used.
    const long long lastBits = (msBits && msUnitBits != 0 &&
                                msUnitStart + msUnitBits > bitCursor)
                             ? msUnitStart + msUnitBits : bitCursor;
    long long totalBits = (kind == Kind::Union) ? widestBits : lastBits;
    if (members.empty() && totalBits == 0)
        src_.fail(pos, std::string(what) + " has no members");

    int size = static_cast<int>(alignTo((totalBits + 7) / 8, widest));
    type->complete(members, size, widest);
    return type;
}

const Type *Parser::enumSpecifier() {
    std::size_t pos = peek().pos;
    std::string tag;
    if (peek().kind == TokenKind::Ident) { tag = peek().text; at_++; }

    if (!peek().is("{")) {
        auto known = enumTags_.find(tag);
        lastEnum_ = known == enumTags_.end() ? -1 : known->second;
        return types_.intType();
    }
    at_++;

    EnumType described{ tag, {} };
    long long next = 0;
    while (!peek().is("}")) {
        std::size_t npos = peek().pos;
        std::string name = expectIdent("an enumerator");
        if (findEnum(name)) src_.fail(npos, "'" + name + "' is declared twice");
        if (consume("="))
            next = narrowTo(constantExpression("a constant"), types_.intType());
        enumIndex_[name] = enums_.size();
        enums_.push_back(EnumConst{ name, next });
        described.values.push_back(std::make_pair(name, next));
        next = next + 1;
        if (!consume(",")) break;
    }
    expect("}");
    if (enums_.empty()) src_.fail(pos, "enum has no enumerators");
    lastEnum_ = static_cast<int>(enumTypes_.size());
    if (!tag.empty()) enumTags_[tag] = lastEnum_;
    enumTypes_.push_back(described);
    return types_.intType();
}

const Type *Parser::specifiers(StorageClass *storage, Qualifiers *quals) {
    std::size_t start = peek().pos;
    *storage = StorageNone;
    Qualifiers discard;
    if (quals == nullptr) quals = &discard;
    lastEnum_ = -1;
    lastImplicitInt_ = false;

    for (;;) {
        if (consume("static"))  { *storage = StorageStatic; continue; }
        if (consume("extern"))  { *storage = StorageExtern; continue; }
        if (consume("typedef")) { *storage = StorageTypedef; continue; }
        if (consume("const"))    { quals->isConst = true; continue; }
        if (consume("volatile")) { quals->isVolatile = true; continue; }
        if (consume("register")) { *storage = StorageRegister; continue; }
        if (consume("auto"))     { *storage = StorageAuto; continue; }
        // **inline** (1.15): a request, as C99 has it and cl6x takes it in C - the function is compiled as any other, and a
        // `static inline` one in a header is a static function of each file that includes it, as it already was. Only
        // where a declaration of a function may stand (1.17): `inline int x;`, a parameter, a member or a type name is
        // refused, as cl refuses them (C2433) and C99 6.7.4/2 asks.
        if (peek().is("inline")) {
            if (!inlineAllowed_)
                src_.fail(peek().pos, "'inline' is for a function, and this is no declaration of one");
            at_++;
            sawInline_ = true;
            continue;
        }
        if (cregisterAllowed_ && peek().kind == TokenKind::Ident && cregisterWord(peek().text) &&
            findTypedef(peek().text) == nullptr) {
            const Token &next = peekAt(1);
            static const char *const more[] = { "void", "char", "short", "int", "long", "signed", "unsigned", "float", "double",
                                                "struct", "union", "enum", "const", "volatile", "static", "extern", "inline" };
            bool follows = peek().text == "__cregister" || (next.kind == TokenKind::Ident && findTypedef(next.text) != nullptr);
            for (const char *k : more) if (next.is(k)) follows = true;
            if (follows) { cregisterSpec_ = true; at_++; continue; }
        }
        if (interruptAllowed_ && peek().kind == TokenKind::Ident && interruptWord(peek().text) != 0 &&
            findTypedef(peek().text) == nullptr) {
            // the specifier only where more of the declaration follows it: `int interrupt;` is a variable still
            const Token &next = peekAt(1);
            static const char *const more[] = { "void", "char", "short", "int", "long", "signed", "unsigned", "float", "double",
                                                "struct", "union", "enum", "const", "volatile", "static", "extern", "inline" };
            bool follows = next.kind == TokenKind::Ident && (findTypedef(next.text) != nullptr || interruptWord(next.text) != 0);
            for (const char *k : more) if (next.is(k)) follows = true;
            if (follows) { interruptSpec_ = interruptWord(peek().text); at_++; continue; }
        }
        break;
    }

    // The specifiers may stand in any order (C90 6.5), so a qualifier may follow the type: `Handler volatile h`,
    // `struct S const s`. Until 1.28 that was taken after int and its like only, and refused here ("expected a name").
    auto qualifiersAfter = [&](const Type *t) {
        for (;;) {
            if (consume("const"))    { quals->isConst = true; continue; }
            if (consume("volatile")) { quals->isVolatile = true; continue; }
            return t;
        }
    };
    if (peek().is("struct")) { at_++; return qualifiersAfter(structOrUnionSpecifier(Kind::Struct)); }
    if (peek().is("union"))  { at_++; return qualifiersAfter(structOrUnionSpecifier(Kind::Union)); }
    if (peek().is("enum"))   { at_++; return qualifiersAfter(enumSpecifier()); }
    if (peek().kind == TokenKind::Ident) {
        if (const Type *t = findTypedef(peek().text)) {
            auto named = typedefEnums_.find(peek().text);
            lastEnum_ = named == typedefEnums_.end() ? -1 : named->second;
            at_++;
            return qualifiersAfter(t);
        }
    }

    int isVoid = 0, isChar = 0, isShort = 0, isInt = 0, isLong = 0;
    int isSigned = 0, isUnsigned = 0, isFloat = 0, isDouble = 0;

    while (atTypeName()) {
        // atTypeName() is also true for an identifier naming a typedef, and nothing below consumes
        // one - so without this the loop spins forever on "typedef long T;" where T is already a
        // typedef. A typedef name used *as* the type was taken above; reaching one here means the specifiers are finished.
        if (peek().kind == TokenKind::Ident) break;
        if (consume("const"))         { quals->isConst = true; continue; }
        if (consume("volatile"))      { quals->isVolatile = true; continue; }
        if (consume("float"))         isFloat++;
        else if (consume("double"))   isDouble++;
        else if (consume("void"))     isVoid++;
        else if (consume("char"))     isChar++;
        else if (consume("short"))    isShort++;
        else if (consume("int"))      isInt++;
        else if (consume("long"))     isLong++;
        else if (consume("signed"))   isSigned++;
        else if (consume("unsigned")) isUnsigned++;
    }

    if (isSigned && isUnsigned)
        src_.fail(start, "'signed' and 'unsigned' together is not a type");
    if (isVoid && (isChar || isShort || isInt || isLong || isSigned || isUnsigned))
        src_.fail(start, "'void' cannot be combined with another specifier");
    if (isChar && (isShort || isInt || isLong))
        src_.fail(start, "'char' cannot be combined with that");
    if (isShort && isLong) src_.fail(start, "'short long' is not a type");
    if (isLong > 2)        src_.fail(start, "'long long' is not a type");
    if ((isFloat || isDouble) && (isChar || isShort || isInt || isSigned || isUnsigned))
        src_.fail(start, "a floating type cannot be combined with that");
    if (isFloat && isDouble)
        src_.fail(start, "'float double' is not a type");
    if (isDouble && isLong > 1)
        src_.fail(start, "'long long double' is not a type");

    if (isFloat)  return types_.get(Kind::Float);
    if (isDouble) return types_.get(isLong ? Kind::LongDouble : Kind::Double);
    if (isVoid)  return types_.get(Kind::Void);
    if (isChar)  return types_.get(isUnsigned ? Kind::UChar
                                  : isSigned ? Kind::SChar : Kind::Char);
    if (isShort) return types_.get(isUnsigned ? Kind::UShort : Kind::Short);
    if (isLong == 2) return types_.get(isUnsigned ? Kind::ULongLong : Kind::LongLong);
    if (isLong)  return types_.get(isUnsigned ? Kind::ULong : Kind::Long);
    if (isInt || isSigned || isUnsigned)
        return types_.get(isUnsigned ? Kind::UInt : Kind::Int);

    // 1.18: C90's implicit int, as TI's compilers take it (cl6x 8.2.2, 8.3.13, 8.5.0: "explicit type is missing
    // ("int" assumed)", a warning) - with a storage class or a qualifier anywhere, and at file scope with no
    // specifier at all before a declarator (f(a) { ... }, x;). 1.17 refused it.
    if (*storage != StorageNone || quals->isConst || quals->isVolatile ||
        (implicitIntAllowed_ && ((peek().kind == TokenKind::Ident && findTypedef(peek().text) == nullptr) ||
                                 peek().is("*") || peek().is("(")))) {
        src_.warn(start, "this declaration has no type - C90 reads it as 'int', as TI's compilers do; write the type");
        lastImplicitInt_ = true;
        return types_.get(Kind::Int);
    }
    src_.fail(start, "expected a type");
}

const Type *Parser::arraySuffix(const Type *base, std::size_t pos) {
    std::vector<long long> dims;
    while (consume("[")) {
        if (consume("]")) { dims.push_back(-1); continue; }
        std::size_t dpos = peek().pos;
        long n = constantExpression("an array length");
        if (n <= 0)
            src_.fail(dpos, "an array length must be positive, not " +
                            std::to_string(n));
        dims.push_back(n);
        expect("]");
    }
    for (std::size_t i = 1; i < dims.size(); i++)
        if (dims[i] < 0)
            src_.fail(pos, "only the first dimension may be left empty - the "
                           "others decide how far one step moves");

    for (std::size_t i = dims.size(); i-- > 0; )
        base = types_.arrayOf(base, dims[i]);
    return base;
}

Parser::Declared Parser::declarator(const Type *base, bool nameOptional,
                                    bool insideParens) {

    bool sawPointer = false, pointerConst = false;
    while (consume("*")) {
        base = types_.pointerTo(base);
        sawPointer = true;
        pointerConst = false;
        for (;;) {
            if (consume("const"))    { pointerConst = true; continue; }
            if (consume("volatile")) continue;
            if (consumeRestrict(nameOptional)) continue;
            break;
        }
    }

    if (peek().is("(")) {
        Nesting nest(this, peek().pos, "declarator");
        std::size_t open = at_;
        at_++;
        bool wrapsAPointer = peek().is("*");

        declarator(types_.intType(), true, true);
        expect(")");

        std::size_t posOuter = peek().pos;
        const Type *outer;
        if (peek().is("(") && wrapsAPointer) {
            std::vector<const Type *> params;
            bool variadic = false;
            parameterTypes(params, variadic);
            outer = types_.functionType(base, std::move(params), variadic, listWasEmpty_);
        } else {
            outer = arraySuffix(base, posOuter);
        }
        std::size_t after = at_;

        at_ = open + 1;
        Declared inner = declarator(outer, nameOptional, true);
        expect(")");
        at_ = after;
        if (!inner.sawPointer && sawPointer) {
            inner.sawPointer = true;
            inner.pointerConst = pointerConst;
        }
        return inner;
    }

    std::size_t pos = peek().pos;
    std::string name;
    if (nameOptional && peek().kind != TokenKind::Ident) name.clear();
    else name = expectIdent("a name");

    const Type *t = arraySuffix(base, pos);

    std::size_t paramsAt = 0;
    if (insideParens && peek().is("(")) {
        paramsAt = at_;
        std::vector<const Type *> ignored;
        bool ignoredVariadic = false;
        parameterTypes(ignored, ignoredVariadic);
    }

    return Declared{ name, t, pos, sawPointer, pointerConst, paramsAt };
}

const Type *Parser::unsignedVersion(const Type *t) const {
    switch (t->kind()) {
    case Kind::Int:      return types_.get(Kind::UInt);
    case Kind::Long:     return types_.get(Kind::ULong);
    case Kind::LongLong: return types_.get(Kind::ULongLong);
    default:             return t;
    }
}

const Type *Parser::promote(const Type *t) const {
    if (t->isInteger() && t->rank() < types_.intType()->rank())
        return types_.intType();
    return t;
}

const Type *Parser::usualArithmetic(const Type *a, const Type *b) const {
    if (a->kind() == Kind::LongDouble || b->kind() == Kind::LongDouble)
        return types_.get(Kind::LongDouble);
    if (a->kind() == Kind::Double || b->kind() == Kind::Double)
        return types_.doubleType();
    if (a->kind() == Kind::Float || b->kind() == Kind::Float)
        return types_.get(Kind::Float);

    a = promote(a);
    b = promote(b);
    if (a == b) return a;

    bool as = a->isSigned(target_), bs = b->isSigned(target_);
    const Type *hi = a->rank() >= b->rank() ? a : b;
    if (as == bs) return hi;

    const Type *uns = as ? b : a;
    const Type *sig = as ? a : b;
    if (uns->rank() >= sig->rank()) return uns;
    if (sig->size(target_) > uns->size(target_)) return sig;
    return unsignedVersion(sig);
}

ExprPtr Parser::convert(ExprPtr e, const Type *to) const {
    if (e->type() == to) return e;
    return ExprPtr(new Cast(to, std::move(e)));
}

ExprPtr Parser::decay(ExprPtr e) {
    if (!e->type()->isArray()) return e;
    const Type *to = types_.pointerTo(e->type()->pointee());
    return ExprPtr(new Cast(to, std::move(e)));
}

void Parser::requireScalar(const Expr &e, std::size_t pos, const char *what) {
    if (!e.type()->isScalar())
        src_.fail(pos, std::string(what) + " needs a number or a pointer, not '" +
                       e.type()->describe() + "'");
}

static bool isNullConstant(const Expr &e) {
    const Num *n = dynamic_cast<const Num *>(&e);
    return n != nullptr && n->type()->isInteger() && n->value() == 0;
}

// **Two function types, one of them with no parameter information, are compatible** (1.17, 6.5.4.3): the same return
// type, and the prototype neither variadic nor with a parameter the default promotions change (char, short, float).
// `int (*p)() = add;`, `qsort(..., cmp)` with `int cmp();`, `int (*g)(int) = inc;` with `int inc();` - 1.13 gave
// `()` no parameter information on a function's own declaration only, and every other such type was `(void)`.
bool Parser::functionTypesAgree(const Type *a, const Type *b) {
    if (!a->isFunction() || !b->isFunction() || a->returns() != b->returns()) return false;
    if (a->isUnprototyped() && b->isUnprototyped()) return true;
    const Type *proto = a->isUnprototyped() ? b : b->isUnprototyped() ? a : nullptr;
    if (proto == nullptr || proto->isVariadicFn()) return false;
    for (const Type *p : proto->params())
        if (p->kind() == Kind::Float || (p->isInteger() && p->kind() < Kind::Int)) return false;
    return true;
}

void Parser::checkAssignable(const Expr &from, const Type *to, std::size_t pos,
                             const std::string &what) const {
    const Type *ft = from.type();

    if (ft == to) return;

    if (ft->isArithmetic() && to->isArithmetic()) return;

    auto refuse = [&](const char *tail) {
        src_.fail(pos, what + " is '" + to->describe() + "' and this is '" +
                       ft->describe() + "'" + tail);
    };

    if (to->isPointer() && ft->isPointer()) {
        if (to->pointee()->isVoid() || ft->pointee()->isVoid()) return;
        if (functionTypesAgree(to->pointee(), ft->pointee())) return;
        refuse(" - a cast says you meant it");
    }
    if (to->isPointer() && ft->isInteger()) {
        if (isNullConstant(from)) return;
        refuse(" - only the constant 0 becomes a pointer on its own");
    }
    if (to->isArithmetic() && ft->isPointer())
        refuse(" - a pointer is not a number here, though a cast makes it one");

    refuse("");
}

// The index no typedef can have, meaning "this name was free when I took it".
static std::size_t noShadow() { return static_cast<std::size_t>(-1); }

void Parser::enterScope() {
    scopeStarts_.push_back(locals_.size());
    typedefStarts_.push_back(typedefs_.size());
}

// **A typedef is declared in the scope it is written in.** The duplicate check
// therefore asks whether the name is taken *here*, not anywhere - an outer T is
// something to hide, and only a second T in this same block is an error.
void Parser::defineTypedef(const Declared &td) {
    const std::size_t from = typedefStarts_.empty() ? 0 : typedefStarts_.back();
    auto it = typedefIndex_.find(td.name);
    if (it != typedefIndex_.end() && it->second >= from)
        src_.fail(td.pos, "'" + td.name + "' is typedefed twice");

    const std::size_t hidden = it == typedefIndex_.end() ? noShadow() : it->second;
    typedefIndex_[td.name] = typedefs_.size();
    typedefs_.push_back(TypedefName{ td.name, td.type, hidden });
}

int Parser::enterBlock() {
    blocks_.push_back(currentBlock());
    int id = static_cast<int>(blocks_.size()) - 1;
    blockStack_.push_back(id);
    return id;
}

void Parser::leaveBlock() { blockStack_.pop_back(); }

void Parser::leaveScope() {
    // Backwards, so that two typedefs of one name in nested blocks unwind in the
    // order they were made and the outermost mapping is the one left standing.
    if (!typedefStarts_.empty()) {
        const std::size_t from = typedefStarts_.back();
        for (std::size_t i = typedefs_.size(); i-- > from;) {
            if (typedefs_[i].shadowed == noShadow()) typedefIndex_.erase(typedefs_[i].name);
            else typedefIndex_[typedefs_[i].name] = typedefs_[i].shadowed;
        }
        typedefs_.resize(from);
        typedefStarts_.pop_back();
    }
    locals_.resize(scopeStarts_.back());
    scopeStarts_.pop_back();
}

int Parser::allocateFrameSlot(const Type *type) {
    frameSize_ += type->size(target_);
    frameSize_ = alignTo(frameSize_, objectAlign(type, target_));
    return frameSize_;
}

int Parser::declare(const std::string &name, const Type *type, std::size_t pos) {
    if (type->isVoid())
        src_.fail(pos, "'" + name + "' cannot have type void");
    std::size_t from = scopeStarts_.empty() ? 0 : scopeStarts_.back();
    for (std::size_t i = from; i < locals_.size(); i++)
        if (locals_[i].name == name)
            src_.fail(pos, "'" + name + "' is declared twice in this block");

    int offset = allocateFrameSlot(type);
    locals_.push_back(Local{ name, offset, type, false, std::string() });
    fnVars_.push_back(::Local{ name, type, offset, inParams_, std::string(),
                              currentBlock() });
    return offset;
}

void Parser::declareStaticLocal(const std::string &name, const Type *type,
                                std::size_t pos, const std::string &symbol) {
    if (type->isVoid())
        src_.fail(pos, "'" + name + "' cannot have type void");
    std::size_t from = scopeStarts_.empty() ? 0 : scopeStarts_.back();
    for (std::size_t i = from; i < locals_.size(); i++)
        if (locals_[i].name == name)
            src_.fail(pos, "'" + name + "' is declared twice in this block");
    locals_.push_back(Local{ name, 0, type, false, symbol });
    fnVars_.push_back(::Local{ name, type, 0, false, symbol, currentBlock() });
}

const Parser::Local *Parser::findLocal(const std::string &name) const {
    for (std::size_t i = locals_.size(); i-- > 0; )
        if (locals_[i].name == name) return &locals_[i];
    return nullptr;
}

const Parser::GlobalSym *Parser::findGlobal(const std::string &name) const {
    auto it = globalIndex_.find(name);
    return it == globalIndex_.end() ? nullptr : &globals_[it->second];
}

Parser::GlobalSym *Parser::findGlobalToUpdate(const std::string &name) {
    auto it = globalIndex_.find(name);
    return it == globalIndex_.end() ? nullptr : &globals_[it->second];
}

const Type *Parser::composite(const Type *a, const Type *b) {
    if (a == b) return a;
    if (!a->isArray() || !b->isArray()) return nullptr;

    const Type *elem = composite(a->pointee(), b->pointee());
    if (elem == nullptr) return nullptr;

    long long la = a->length(), lb = b->length();
    if (la >= 0 && lb >= 0 && la != lb) return nullptr;
    return types_.arrayOf(elem, la >= 0 ? la : lb);
}

ExprPtr Parser::defaultPromote(ExprPtr e) {
    if (e->type()->kind() == Kind::Float)
        return convert(std::move(e), types_.doubleType());
    if (e->type()->isInteger()) {
        const Type *to = promote(e->type());
        return convert(std::move(e), to);
    }
    return e;
}

// **The library's functions of variable arguments** (1.12, 1.13): called as their header declares them where a
// declaration gives no parameters - an implicit one, or `int printf();` - since the C6000's convention passes a
// variadic function's arguments where an unprototyped call does not put them.
static const struct { const char *name; int pointers; const char *proto; } stdVariadic[] = {
    { "printf", 1, "int printf(const char *, ...)" },  { "scanf", 1, "int scanf(const char *, ...)" },
    { "fprintf", 2, "int fprintf(FILE *, const char *, ...)" },
    { "fscanf", 2, "int fscanf(FILE *, const char *, ...)" },
    { "sprintf", 2, "int sprintf(char *, const char *, ...)" },
    { "sscanf", 2, "int sscanf(const char *, const char *, ...)" } };
static int stdVariadicIndex(const std::string &name) {
    for (int k = 0; k < 6; ++k) if (name == stdVariadic[k].name) return k;
    return -1;
}

void Parser::declareFunction(const std::string &name, const Type *returns,
                             const std::vector<const Type *> &params,
                             bool variadic, bool defining, std::size_t pos, bool prototype) {
    auto known = functionIndex_.find(name);
    // **No parameter information** (1.13, 6.5.4.3, 6.1.2.6): `int f();` beside a prototype says nothing of the
    // parameters, so only the return type is compared and the prototype stays the name's; and a prototype - or a
    // definition - after `int f();` is the name's from there on. 1.12 read `()` as `(void)` and refused
    // `int f(); int f(int x) { ... }` - "declared with 0 parameter(s), and this says 1".
    if (known != functionIndex_.end() && !functions_[known->second].implicit) {
        Signature &f = functions_[known->second];
        if (!prototype && !defining) {
            if (f.returns != returns)
                src_.fail(pos, "'" + name + "' was declared to return '" + f.returns->describe() + "' and this says '" +
                               returns->describe() + "'");
            return;
        }
        if (f.unprototyped && !f.defined) {
            if (f.returns != returns)
                src_.fail(pos, "'" + name + "' was declared to return '" + f.returns->describe() + "' and this says '" +
                               returns->describe() + "'");
            f.params = params;
            f.variadic = variadic;
            f.defined = defining;
            f.unprototyped = !prototype;
            return;
        }
    }
    if (known != functionIndex_.end() && functions_[known->second].implicit) {
        // declared after a call declared it implicitly (1.12): this declaration is the name's from here on. A return
        // type other than int is said - the calls before took an int.
        if (returns != types_.intType())
            src_.warn(pos, "'" + name + "' was called before this declaration, which C90 took for a function returning "
                           "'int', and this says it returns '" + returns->describe() + "'");
        functions_[known->second] = Signature{ name, returns, params, variadic, defining, pos };
        functions_[known->second].unprototyped = !prototype;
        return;
    }
    if (known != functionIndex_.end()) {
        Signature &f = functions_[known->second];
        if (f.params.size() != params.size())
            src_.fail(pos, "'" + name + "' was declared with " +
                           std::to_string(f.params.size()) + " parameter(s), and this says " +
                           std::to_string(params.size()));
        for (std::size_t i = 0; i < params.size(); i++)
            if (f.params[i] != params[i])
                src_.fail(pos, "'" + name + "' parameter " + std::to_string(i + 1) +
                               " was declared '" + f.params[i]->describe() +
                               "' and this says '" + params[i]->describe() + "'");
        if (f.returns != returns)
            src_.fail(pos, "'" + name + "' was declared to return '" +
                           f.returns->describe() + "' and this says '" +
                           returns->describe() + "'");
        if (defining) {
            if (f.defined) src_.fail(pos, "'" + name + "' is defined twice");
            f.defined = true;
        }
        return;
    }
    functionIndex_[name] = functions_.size();
    functions_.push_back(Signature{ name, returns, params, variadic, defining, pos });
    functions_.back().unprototyped = !prototype;
    const int library = !prototype && !defining ? stdVariadicIndex(name) : -1;
    if (library >= 0) {
        Signature &s = functions_.back();
        src_.warn(pos, "'" + name + "' is declared with no parameters, which would pass its arguments where " + name +
                       " does not look for them: it is called as <stdio.h> declares it, " + stdVariadic[library].proto +
                       " - include <stdio.h>");
        s.params.clear();
        for (int p = 0; p < stdVariadic[library].pointers; ++p)
            s.params.push_back(types_.pointerTo(p == 0 && name[0] == 'f' ? types_.voidType() : types_.charType()));
        s.variadic = true;
        s.unprototyped = false;
    }
}

const Parser::Signature *Parser::findFunction(const std::string &name) const {
    auto it = functionIndex_.find(name);
    return it != functionIndex_.end() ? &functions_[it->second] : nullptr;
}

const Parser::Signature &Parser::lookupFunction(const std::string &name,
                                                std::size_t pos) const {
    if (const Signature *s = findFunction(name)) return *s;
    {
        const char *h = cLibraryHeader(name);
        src_.fail(pos, "'" + name + "' was not declared - a prototype must come first" +
                       (h != nullptr ? "; it is the C library's: include " + std::string(h) : std::string()));
    }
}

void Parser::blockFunctionDeclaration(const Declared &d) {
    std::vector<const Type *> params;
    bool variadic = false;
    parameterTypes(params, variadic);
    declareFunction(d.name, d.type, params, variadic, false, d.pos, !listWasEmpty_);
}

// The declarations of an old-style definition's parameters, up to its body, and the parameters made of them in the
// list's order (1.13, 6.7.1): a name not declared is an int; an array is a pointer, a function a pointer to it; and
// each is what it arrives as, its type default-promoted (6.3.2.2: no prototype, so the caller promotes) - a char
// or short an int, a float a double, which is said where it differs from the declaration.
void Parser::oldStyleParameters(const std::vector<std::pair<std::string, std::size_t> > &names,
                                std::vector<const Type *> &params, std::vector<Param> &slots) {
    struct Said { const Type *type; bool isConst; bool isRegister; std::size_t pos; };
    std::map<std::string, Said> said;
    while (!peek().is("{")) {
        if (!atDeclarationStart())
            src_.fail(peek().pos, "expected the declaration of a parameter, or the function's body");
        const std::size_t pscPos = peek().pos;
        StorageClass psc;
        Qualifiers pquals;
        const Type *pt = specifiers(&psc, &pquals);
        if (psc != StorageNone && psc != StorageRegister)
            src_.fail(pscPos, "'register' is the only storage class a parameter may have");
        for (;;) {
            Declared pd = declarator(pt, false);
            functionParameter(pd);
            bool listed = false;
            for (std::size_t i = 0; i < names.size(); i++) if (names[i].first == pd.name) listed = true;
            if (!listed) src_.fail(pd.pos, "'" + pd.name + "' is not in this function's list of parameters");
            if (said.count(pd.name)) src_.fail(pd.pos, "'" + pd.name + "' is declared twice");
            said[pd.name] = Said{ pd.type, pd.objectIsConst(pquals.isConst), psc == StorageRegister, pd.pos };
            if (consume(";")) break;
            expect(",");
        }
    }
    for (std::size_t i = 0; i < names.size(); i++) {
        for (std::size_t j = 0; j < i; j++)
            if (names[j].first == names[i].first) src_.fail(names[i].second, "'" + names[i].first + "' is listed twice");
        std::map<std::string, Said>::const_iterator s = said.find(names[i].first);
        const Type *declared = s != said.end() ? s->second.type : types_.intType();
        if (declared->isArray()) declared = types_.pointerTo(declared->pointee());
        else if (declared->isFunction()) declared = types_.pointerTo(declared);
        if (declared->isVoid()) src_.fail(names[i].second, "'" + names[i].first + "' cannot have type void");
        const Type *arrives = declared->kind() == Kind::Float ? types_.doubleType()
                            : declared->isInteger() ? promote(declared) : declared;
        // **The value arrives promoted and is converted to the declared type on entry** (1.17, 6.7.1: "On entry
        // to the function the value of each argument expression shall be converted to the type of its
        // corresponding parameter, as if by assignment to the parameter"). 1.13 took the parameter as the
        // promoted type itself, so `char c` held 257 and sizeof c was 4 (Fable 5.2's review of 2026-12-15). The
        // slot the caller fills is a hidden one of the promoted type; the name is a local of the declared type,
        // assigned from it before the body's first statement.
        inParams_ = true;
        const int off = declare(arrives != declared ? "$arg_" + names[i].first : names[i].first, arrives,
                                names[i].second);
        inParams_ = false;
        if (arrives != declared) {
            const int own = declare(names[i].first, declared, names[i].second);
            ExprPtr from(Var::local("$arg_" + names[i].first, off));
            from->setType(arrives);
            ExprPtr to(Var::local(names[i].first, own));
            to->setType(declared);
            ExprPtr a(new Assign(std::move(to), convert(std::move(from), declared)));
            a->setType(declared);
            bodyPrologue_.push_back(StmtPtr(new ExprStmt(std::move(a))));
        }
        if (s != said.end()) { locals_.back().isConst = s->second.isConst; locals_.back().isRegister = s->second.isRegister; }
        params.push_back(arrives);
        slots.push_back(Param{ arrives, off });
    }
}

void Parser::parameterTypes(std::vector<const Type *> &params, bool &variadic) {
    expect("(");
    variadic = false;
    listWasEmpty_ = false;
    if (consume(")")) { listWasEmpty_ = true; return; }
    if (peek().is("void") && peekAt(1).is(")")) { at_ += 2; return; }

    for (;;) {
        if (consume("...")) { variadic = true; expect(")"); break; }
        StorageClass psc;
        Qualifiers pquals;
        const Type *pt = specifiers(&psc, &pquals);
        Declared pd = declarator(pt, true);
        functionParameter(pd);
        if (pd.type->isArray()) pd.type = types_.pointerTo(pd.type->pointee());
        if (pd.type->isVoid())
            src_.fail(pd.pos, "'void' is only a parameter list on its own");
        params.push_back(pd.type);
        if (consume(")")) break;
        expect(",");
    }
    listWasEmpty_ = false;
}

// **A parameter declared as a function is a pointer to one** (1.17, 6.7.1): `int apply(int f(int), int v)` - the
// declarator stopped at the name, and the list after it was refused as "expected ','" (Fable 5.2's review of 2026-12-15).
// `inline` read in a declaration's specifiers: the declaration must be of a function - looked ahead at, and nothing read.
void Parser::inlineOnFunctionOnly(const Type *base, StorageClass sc) {
    const std::size_t save = at_;
    const std::size_t pos = peek().pos;
    bool fn = false;
    if (sc != StorageTypedef && !peek().is(";")) {
        Declared d = declarator(base);
        fn = d.type->isFunction() || d.paramsAt != 0 || peek().is("(");
    }
    at_ = save;
    if (!fn) src_.fail(pos, "'inline' is for a function, and this declares no function");
}

void Parser::functionParameter(Declared &pd) {
    if (!peek().is("(")) return;
    std::vector<const Type *> ps;
    bool variadic = false;
    parameterTypes(ps, variadic);
    pd.type = types_.pointerTo(types_.functionType(pd.type, std::move(ps), variadic, listWasEmpty_));
    listWasEmpty_ = false;
}

ExprPtr Parser::pointerAdd(ExprPtr p, ExprPtr n) {
    const Type *pt = p->type();
    long long stride = pt->pointee()->size(target_);

    ExprPtr size(new Num(stride));
    size->setType(types_.get(Kind::Long));
    ExprPtr scaled(new Binary(BinOp::Mul,
                              convert(std::move(n), types_.get(Kind::Long)),
                              std::move(size)));
    scaled->setType(types_.get(Kind::Long));

    ExprPtr sum(new Binary(BinOp::Add, std::move(p), std::move(scaled)));
    sum->setType(pt);
    return sum;
}

ExprPtr Parser::pointerSub(ExprPtr l, ExprPtr r, std::size_t pos) {
    if (l->type()->pointee() != r->type()->pointee())
        src_.fail(pos, "'" + l->type()->describe() + "' minus '" +
                       r->type()->describe() + "' needs the same pointee type");
    long long stride = l->type()->pointee()->size(target_);

    ExprPtr diff(new Binary(BinOp::Sub, std::move(l), std::move(r)));
    diff->setType(types_.get(Kind::Long));
    ExprPtr size(new Num(stride));
    size->setType(types_.get(Kind::Long));
    ExprPtr n(new Binary(BinOp::Div, std::move(diff), std::move(size)));
    n->setType(types_.get(Kind::Long));
    return n;
}

ExprPtr Parser::arithmetic(BinOp op, ExprPtr lhs, ExprPtr rhs, std::size_t pos) {
    lhs = decay(std::move(lhs));
    rhs = decay(std::move(rhs));

    if (op == BinOp::Add) {
        if (lhs->type()->isPointer() && rhs->type()->isInteger())
            return pointerAdd(std::move(lhs), std::move(rhs));
        if (lhs->type()->isInteger() && rhs->type()->isPointer())
            return pointerAdd(std::move(rhs), std::move(lhs));
    }
    if (op == BinOp::Sub && lhs->type()->isPointer()) {
        if (rhs->type()->isInteger()) {
            const Type *lt = promote(rhs->type());
            ExprPtr neg(new Unary('-', convert(std::move(rhs), lt)));
            neg->setType(lt);
            return pointerAdd(std::move(lhs), std::move(neg));
        }
        if (rhs->type()->isPointer())
            return pointerSub(std::move(lhs), std::move(rhs), pos);
    }

    if (!lhs->type()->isArithmetic() || !rhs->type()->isArithmetic())
        src_.fail(pos, "'" + lhs->type()->describe() + "' and '" +
                       rhs->type()->describe() + "' cannot be combined like that");
    if (op == BinOp::Mod && (lhs->type()->isFloating() || rhs->type()->isFloating()))
        src_.fail(pos, "'%' needs integers, not floating point");

    const Type *common = usualArithmetic(lhs->type(), rhs->type());
    ExprPtr n(new Binary(op, convert(std::move(lhs), common),
                             convert(std::move(rhs), common)));
    n->setType(common);
    return n;
}

ExprPtr Parser::comparison(BinOp op, ExprPtr lhs, ExprPtr rhs) {
    lhs = decay(std::move(lhs));
    rhs = decay(std::move(rhs));
    ExprPtr n;
    if (lhs->type()->isPointer() || rhs->type()->isPointer()) {
        n = ExprPtr(new Binary(op, std::move(lhs), std::move(rhs)));
    } else {
        const Type *common = usualArithmetic(lhs->type(), rhs->type());
        n = ExprPtr(new Binary(op, convert(std::move(lhs), common),
                                   convert(std::move(rhs), common)));
    }
    n->setType(types_.intType());
    return n;
}

ExprPtr Parser::primary(Program *program) {
    if (peek().is("__builtin_va_start")) {
        std::size_t pos = peek().pos;
        at_++;

        if (!variadicBody_)
            src_.fail(pos, "va_start is only allowed in a function declared "
                           "with '...'");
        expect("(");

        ExprPtr list = decay(assign());
        expect(")");
        if (!list->type()->isPointer())
            src_.fail(pos, "va_start needs a va_list");
        ExprPtr n(new VaStart(std::move(list)));
        n->setType(types_.voidType());
        return n;
    }

    if (peek().is("__builtin_va_arg")) {
        std::size_t pos = peek().pos;
        at_++;
        if (!variadicBody_)
            src_.fail(pos, "va_arg is only allowed in a function declared "
                           "with '...'");
        expect("(");
        ExprPtr list = decay(assign());
        if (!list->type()->isPointer())
            src_.fail(pos, "va_arg needs a va_list");
        expect(",");
        StorageClass sc;
        const Type *want = specifiers(&sc);
        want = declarator(want, true).type;
        expect(")");

        if (!want->isComplete())
            src_.fail(pos, "va_arg needs a complete type");

        const char *promotes = nullptr;
        switch (want->kind()) {
        case Kind::Char: case Kind::SChar: case Kind::UChar:
        case Kind::Short: case Kind::UShort: promotes = "int"; break;
        case Kind::Float:                    promotes = "double"; break;
        default: break;
        }
        if (promotes != nullptr)
            src_.fail(pos, "'" + want->describe() + "' is promoted before it "
                           "reaches a variadic function, so va_arg cannot ask "
                           "for it - ask for '" + promotes + "'");

        // C90 7.8.1.2 takes any object type whose pointer is `type *`: a structure or union too. The C6747 reads it
        // through the pointer its caller passed and Windows x64 from its slot, or through the pointer there when
        // it is not 1, 2, 4 or 8 bytes (1.4: refused everywhere until then; the electrical engineer's trial of
        // cpp11 1.83 met it in a C program for the C6747). The System V and Darwin argument areas are not done.
        if (want->isArray())
            src_.fail(pos, "va_arg of an array is not one: '" + want->describe() + " *' is not the type of a pointer "
                           "to it, as C90 7.8.1.2 asks - the array arrived as a pointer, so ask for that");
        const std::string arch = target_.name();
        if (want->isStructOrUnion() && arch != "tms6747" && arch != "x86_64-windows")
            src_.fail(pos, "va_arg of a structure or union is not supported yet for " + arch);

        ExprPtr n(new VaArg(std::move(list)));
        n->setType(want);
        return n;
    }

    if (consume("(")) {
        ExprPtr e = expr();
        expect(")");
        return e;
    }

    if (peek().kind == TokenKind::Str) {
        std::string label = ".L.str." + std::to_string(strings_++);
        std::string text = peek().text;
        at_++;

        bool wide = tokens_[at_ - 1].wide;
        while (peek().kind == TokenKind::Str) {
            text += peek().text;

            wide = wide || peek().wide;
            at_++;
        }

        const Type *elem = wide ? types_.get(target_.wcharType())
                                : types_.charType();
        int width = elem->size(target_);

        std::string bytes;
        for (unsigned char ch : text) {
            bytes.push_back(static_cast<char>(ch));
            for (int k = 1; k < width; k++) bytes.push_back('\0');
        }
        for (int k = 0; k < width; k++) bytes.push_back('\0');

        program->strings.push_back(StringLit{ label, bytes, width });
        ExprPtr n(new StrLit(label, text));
        n->setType(types_.arrayOf(elem, static_cast<long long>(text.size()) + 1));
        return n;
    }

    if (peek().kind == TokenKind::Num && peek().isFloat) {
        const Token &t = peek();
        ExprPtr n(new Num(t.dvalue));
        n->setType(types_.get(t.suffixF ? Kind::Float
                            : t.suffixL ? Kind::LongDouble : Kind::Double));
        at_++;
        return n;
    }

    if (peek().kind == TokenKind::Num) {
        const Token &t = peek();
        const Type *ty;
        unsigned long long u = static_cast<unsigned long long>(t.value);

        auto fits = [&](Kind k) {
            const Type *c = types_.get(k);
            int bits = c->size(target_) * 8;
            unsigned long long limit =
                c->isSigned(target_) ? (1ULL << (bits - 1)) - 1
                                     : (bits >= 64 ? ~0ULL : (1ULL << bits) - 1);
            return u <= limit;
        };

        if (t.suffixU && t.suffixLL)     ty = types_.get(Kind::ULongLong);
        else if (t.suffixLL)             ty = fits(Kind::LongLong)
                                            ? types_.get(Kind::LongLong)
                                            : types_.get(Kind::ULongLong);
        else if (t.suffixU && t.suffixL) ty = fits(Kind::ULong)
                                            ? types_.get(Kind::ULong)
                                            : types_.get(Kind::ULongLong);
        else if (t.suffixU)              ty = fits(Kind::UInt)  ? types_.get(Kind::UInt)
                                            : fits(Kind::ULong) ? types_.get(Kind::ULong)
                                            : types_.get(Kind::ULongLong);
        else if (t.suffixL)              ty = fits(Kind::Long)  ? types_.get(Kind::Long)
                                            : fits(Kind::ULong) ? types_.get(Kind::ULong)
                                            : types_.get(Kind::LongLong);

        else if (t.wide)                 ty = types_.get(target_.wcharType());
        // A character constant is an int (C90 6.1.3.4), and '\x80' is -128: read as an unsigned
        // number that fits nothing short of unsigned long long, which is what it was typed as
        // until the C6000 target put such a constant on the stack as eight bytes.
        else if (t.isChar)               ty = types_.intType();
        else if (fits(Kind::Int))        ty = types_.intType();
        else if (fits(Kind::Long))       ty = types_.get(Kind::Long);

        else if (fits(Kind::ULong))      ty = types_.get(Kind::ULong);
        else if (fits(Kind::LongLong))   ty = types_.get(Kind::LongLong);
        else                             ty = types_.get(Kind::ULongLong);
        ExprPtr n(new Num(t.value));
        n->setType(ty);
        at_++;
        return n;
    }

    if (peek().kind == TokenKind::Ident) {
        std::string name = peek().text;
        std::size_t pos = peek().pos;

        const Local *l = findLocal(name);
        const GlobalSym *g = l != nullptr ? nullptr : findGlobal(name);
        const Type *held = l != nullptr ? l->type : (g != nullptr ? g->type : nullptr);
        bool callsThroughObject = held != nullptr && held->isFunctionPointer();

        if (peekAt(1).is("(") && !callsThroughObject) {
            at_ += 2;
            // **C90's implicit declaration** (1.12, 6.3.2.2): a name never declared, called, is `extern int name();`
            // from here on - said, since its arguments go unchecked. Spectrum Digital's BSL calls so.
            if (findFunction(name) == nullptr && held == nullptr && findEnum(name) == nullptr) {
                // **The library's functions of variable arguments are called as their header declares them**, as
                // GCC calls its built-ins. The C6000's convention puts a variadic function's last named argument
                // and the rest on the stack, where `int printf();` puts them in A4, B4, ... - the BSL's sdram test
                // calls printf so, and the runtime read its format from the stack and faulted at address 0. TI's
                // cl6x 8.2.2 compiles the same call into registers.
                const int known = stdVariadicIndex(name);
                functionIndex_[name] = functions_.size();
                Signature implicit{ name, types_.intType(), std::vector<const Type *>(), false, false, pos };
                implicit.implicit = true;
                if (known >= 0) {
                    const std::string header = "<stdio.h>";
                    src_.warn(pos, "'" + name + "' is called with no declaration of it before - C90 declares it 'extern int " +
                                   name + "();', which would pass its arguments where " + name + " does not look for them: "
                                   "it is called as " + header + " declares it, " + stdVariadic[known].proto +
                                   " - include " + header);
                    for (int p = 0; p < stdVariadic[known].pointers; ++p)
                        implicit.params.push_back(types_.pointerTo(p == 0 && name[0] == 'f' ? types_.voidType() : types_.charType()));
                    implicit.variadic = true;
                } else {
                    // A C library function's header is named: memcpy's is <string.h>
                    const char *h = cLibraryHeader(name);
                    src_.warn(pos, "'" + name + "' is called with no declaration of it before - C90 declares it 'extern "
                                   "int " + name + "();', and its arguments are not checked: " +
                                   (h != nullptr ? "it is the C library's, include " + std::string(h)
                                                 : std::string("declare it, or include its header")));
                }
                functions_.push_back(implicit);
            }
            // a copy: an implicit declaration among the arguments may move functions_
            const Signature sig = lookupFunction(name, pos);
            refuseInterruptCall(name, pos);
            namedCalls_.push_back(std::make_pair(name, pos));
            return finishCall(name, nullptr, sig.returns, sig.params,
                              sig.variadic, pos, (sig.implicit || sig.unprototyped) && !sig.variadic);
        }

        at_++;
        if (const EnumConst *e = findEnum(name)) {
            ExprPtr n(new Num(e->value));
            n->setType(types_.intType());
            return n;
        }
        if (ExprPtr v = objectRef(name)) return v;

        if (const Signature *sig = findFunction(name)) {
            Var *v = Var::global(name);
            ExprPtr target(v);
            const Type *fn = types_.functionType(sig->returns, sig->params, sig->variadic,
                                                 (sig->implicit || sig->unprototyped) && !sig->variadic);
            target->setType(fn);
            ExprPtr n(new Unary('&', std::move(target)));
            n->setType(types_.pointerTo(fn));
            return n;
        }
        src_.fail(pos, "'" + name + "' was not declared");
    }

    src_.fail(peek().pos, "expected an expression");
}

Parser::Init Parser::parseInitialiser() {
    Init in;
    in.pos = peek().pos;
    if (peek().is("{")) {
        Nesting nest(this, in.pos, "initialiser");
        at_++;
        in.isList = true;
        if (peek().is("}"))
            src_.fail(in.pos, "an initialiser list needs at least one value");
        for (;;) {
            in.items.push_back(parseInitialiser());
            if (consume("}")) break;
            expect(",");
            if (consume("}")) break;
        }
        return in;
    }
    FreshChain fresh(this);
    in.value = assign();
    return in;
}

const StrLit *Parser::stringInitialiser(const Init &in, const Type *type) {
    if (in.isList || !type->isArray()) return nullptr;
    const StrLit *s = dynamic_cast<const StrLit *>(in.value.get());
    if (s == nullptr) return nullptr;

    Kind want = type->pointee()->kind();
    Kind have = s->type()->pointee()->kind();
    bool wantNarrow = (want == Kind::Char || want == Kind::SChar || want == Kind::UChar);
    bool haveNarrow = (have == Kind::Char || have == Kind::SChar || have == Kind::UChar);
    if (wantNarrow != haveNarrow) return nullptr;
    if (!wantNarrow && want != have) return nullptr;
    return s;
}

void Parser::skipInit(const Type *type, InitCursor &c) {
    if (c.done()) return;
    Init &item = c.cur();

    if (item.isList)                        { c.at++; return; }
    if (stringInitialiser(item, type))      { c.at++; return; }

    if (type->isArray()) {
        const Type *elem = type->pointee();
        for (long long i = 0; i < type->length() && !c.done(); i++) skipInit(elem, c);
        return;
    }
    if (type->isStructOrUnion()) {
        const std::vector<Member> &members = type->members();
        std::size_t count = type->kind() == Kind::Union
                          ? (members.empty() ? std::size_t(0) : std::size_t(1))
                          : members.size();
        for (std::size_t i = 0; i < count && !c.done(); i++) {
            if (members[i].name.empty()) continue;
            skipInit(members[i].type, c);
        }
        return;
    }
    c.at++;
}

long long Parser::inferredLength(const Init &in, const Type *element, std::size_t pos) {
    if (const StrLit *s = stringInitialiser(in, types_.arrayOf(element, 1)))
        return static_cast<long long>(s->text().size()) + 1;
    if (!in.isList)
        src_.fail(pos, "an array with no length needs a braced initialiser to "
                       "count, or a string to measure");

    if (element->isArray() || element->isStructOrUnion()) {
        InitCursor c{ const_cast<std::vector<Init> *>(&in.items), 0 };
        long long rows = 0;
        while (!c.done()) {
            std::size_t before = c.at;
            skipInit(element, c);
            if (c.at == before) break;
            rows++;
        }
        return rows;
    }
    return static_cast<long long>(in.items.size());
}

ExprPtr Parser::targetFor(const std::string &name,
                          const std::vector<InitStep> &path) {
    ExprPtr e = objectRef(name);
    for (const InitStep &s : path) {
        if (s.member != nullptr) {
            const Member *m = s.member;
            ExprPtr acc(new MemberAccess(std::move(e), m->name, m->offset,
                                         m->width, m->bitOffset));
            acc->setType(m->type);
            e = std::move(acc);
        } else {
            const Type *elem = e->type()->pointee();
            ExprPtr index(new Num(s.index));
            index->setType(types_.intType());
            ExprPtr sum = pointerAdd(decay(std::move(e)), std::move(index));
            ExprPtr deref(new Unary('*', std::move(sum)));
            deref->setType(elem);
            e = std::move(deref);
        }
    }
    return e;
}

void Parser::initStore(const std::string &name, std::vector<InitStep> &path,
                       ExprPtr value, std::size_t pos,
                       std::vector<StmtPtr> &out) {
    ExprPtr target = targetFor(name, path);
    const Type *to = target->type();
    checkAssignable(*value, to, pos, "'" + name + "'");
    warnInitialiserRange(*value, to, pos);
    ExprPtr a(new Assign(std::move(target), convert(std::move(value), to)));
    a->setType(to);
    out.push_back(StmtPtr(new ExprStmt(std::move(a))));
}

void Parser::initZero(const std::string &name, std::vector<InitStep> &path,
                      const Type *type, std::size_t pos,
                      std::vector<StmtPtr> &out) {
    if (type->isArray()) {
        const Type *elem = type->pointee();
        for (long long i = 0; i < type->length(); i++) {
            path.push_back(InitStep{ nullptr, i });
            initZero(name, path, elem, pos, out);
            path.pop_back();
        }
        return;
    }
    if (type->isStructOrUnion()) {
        const std::vector<Member> &members = type->members();
        std::size_t count = type->kind() == Kind::Union
                          ? (members.empty() ? std::size_t(0) : std::size_t(1))
                          : members.size();
        for (std::size_t i = 0; i < count; i++) {
            if (members[i].name.empty()) continue;
            path.push_back(InitStep{ &members[i], 0 });
            initZero(name, path, members[i].type, pos, out);
            path.pop_back();
        }
        return;
    }
    ExprPtr z;
    if (type->isFloating()) { z.reset(new Num(0.0L)); z->setType(types_.doubleType()); }
    else                    { z.reset(new Num(0LL));  z->setType(types_.intType()); }
    initStore(name, path, std::move(z), pos, out);
}

void Parser::emitString(const std::string &name, std::vector<InitStep> &path,
                        const Type *type, const StrLit *s, std::size_t pos,
                        std::vector<StmtPtr> &out) {
    long long len = type->length();
    const std::string &text = s->text();
    if (static_cast<long long>(text.size()) > len)
        src_.fail(pos, "'" + name + "' holds " + std::to_string(len) +
                       " characters and the string has " +
                       std::to_string(text.size()));
    for (long long i = 0; i < len; i++) {
        path.push_back(InitStep{ nullptr, i });
        long long ch = i < static_cast<long long>(text.size())
                ? static_cast<long long>(static_cast<unsigned char>(
                      text[static_cast<std::size_t>(i)]))
                : 0L;
        ExprPtr c(new Num(ch));
        c->setType(types_.intType());
        initStore(name, path, std::move(c), pos, out);
        path.pop_back();
    }
}

void Parser::emitFill(const std::string &name, std::vector<InitStep> &path,
                      const Type *type, InitCursor &c,
                      std::vector<StmtPtr> &out) {
    if (c.done()) return;
    Init &item = c.cur();

    if (item.isList) {
        c.at++;
        emitInit(name, path, type, item, out);
        return;
    }
    if (const StrLit *s = stringInitialiser(item, type)) {
        c.at++;
        emitString(name, path, type, s, item.pos, out);
        return;
    }
    if (type->isArray() || type->isStructOrUnion()) {
        emitAggregate(name, path, type, c, item.pos, out);
        return;
    }

    c.at++;
    initStore(name, path, decay(std::move(item.value)), item.pos, out);
}

void Parser::emitAggregate(const std::string &name, std::vector<InitStep> &path,
                           const Type *type, InitCursor &c, std::size_t pos,
                           std::vector<StmtPtr> &out) {
    if (type->isArray()) {
        const Type *elem = type->pointee();
        for (long long i = 0; i < type->length(); i++) {
            path.push_back(InitStep{ nullptr, i });
            if (c.done()) initZero(name, path, elem, pos, out);
            else          emitFill(name, path, elem, c, out);
            path.pop_back();
        }
        return;
    }
    const std::vector<Member> &members = type->members();
    std::size_t count = type->kind() == Kind::Union
                      ? (members.empty() ? std::size_t(0) : std::size_t(1))
                      : members.size();
    for (std::size_t i = 0; i < count; i++) {
        if (members[i].name.empty()) continue;
        path.push_back(InitStep{ &members[i], 0 });
        if (c.done()) initZero(name, path, members[i].type, pos, out);
        else          emitFill(name, path, members[i].type, c, out);
        path.pop_back();
    }
}

void Parser::emitInit(const std::string &name, std::vector<InitStep> &path,
                      const Type *type, Init &in, std::vector<StmtPtr> &out) {
    if (const StrLit *s = stringInitialiser(in, type)) {
        emitString(name, path, type, s, in.pos, out);
        return;
    }

    if (type->isArray()) {
        if (!in.isList)
            src_.fail(in.pos, "'" + name + "' is an array and needs a braced "
                              "initialiser");
    } else if (type->isStructOrUnion()) {

        if (!in.isList) {
            initStore(name, path, decay(std::move(in.value)), in.pos, out);
            return;
        }
    } else {
        if (!in.isList) {
            initStore(name, path, decay(std::move(in.value)), in.pos, out);
            return;
        }
        if (in.items.size() != 1)
            src_.fail(in.pos, "'" + name + "' is not an aggregate and takes one "
                              "value");
        emitInit(name, path, type, in.items[0], out);
        return;
    }

    InitCursor c{ &in.items, 0 };
    emitAggregate(name, path, type, c, in.pos, out);
    if (!c.done())
        src_.fail(c.cur().pos, "'" + name + "' is full, and there are " +
                               std::to_string(in.items.size() - c.at) +
                               " more initialiser(s) after this one");
}

static long double inType(const Type *t, const Target &target, long double v) {
    if (t->kind() == Kind::Float) return static_cast<float>(v);
    if (t->kind() == Kind::Double ||
        (t->kind() == Kind::LongDouble && !t->isX87(target)))
        return static_cast<double>(v);
    return v;
}

static bool foldDouble(const Expr &e, const Target &target, long double *out) {
    if (const Num *n = dynamic_cast<const Num *>(&e)) {
        *out = n->type()->isFloating()
                   ? inType(n->type(), target, n->dvalue())
                   : static_cast<long double>(n->value());
        return true;
    }
    if (const Cast *c = dynamic_cast<const Cast *>(&e)) {
        if (!foldDouble(c->value(), target, out)) return false;

        const Type *ct = c->type();
        if (ct->kind() == Kind::Float)       *out = static_cast<float>(*out);
        else if (ct->kind() == Kind::Double) *out = static_cast<double>(*out);
        else if (ct->kind() == Kind::LongDouble && !ct->isX87(target))
                                             *out = static_cast<double>(*out);
        else if (!ct->isFloating()) {
            if (ct->isSigned(target))
                *out = static_cast<long double>(
                           static_cast<long long>(*out));
            else
                *out = static_cast<long double>(
                           static_cast<unsigned long long>(*out));
        }
        return true;
    }
    if (const Unary *u = dynamic_cast<const Unary *>(&e)) {
        if (u->op() == '-' && foldDouble(u->operand(), target, out)) { *out = -*out; return true; }
    }

    if (const Binary *b = dynamic_cast<const Binary *>(&e)) {
        long double l, r;
        if (!foldDouble(b->lhs(), target, &l) ||
            !foldDouble(b->rhs(), target, &r)) return false;

        Kind bk = b->type()->kind();
        bool asDouble = bk == Kind::Double ||
                        (bk == Kind::LongDouble && !b->type()->isX87(target));
        if (bk == Kind::Float) {
            float fl = static_cast<float>(l), fr = static_cast<float>(r);
            switch (b->op()) {
            case BinOp::Add: *out = fl + fr; return true;
            case BinOp::Sub: *out = fl - fr; return true;
            case BinOp::Mul: *out = fl * fr; return true;
            case BinOp::Div: if (fr == 0) return false;
                             *out = fl / fr; return true;
            default: return false;
            }
        }
        if (asDouble) {
            double dl = static_cast<double>(l), dr = static_cast<double>(r);
            switch (b->op()) {
            case BinOp::Add: *out = dl + dr; return true;
            case BinOp::Sub: *out = dl - dr; return true;
            case BinOp::Mul: *out = dl * dr; return true;
            case BinOp::Div: if (dr == 0) return false;
                             *out = dl / dr; return true;
            default: return false;
            }
        }
        switch (b->op()) {
        case BinOp::Add: *out = l + r; return true;
        case BinOp::Sub: *out = l - r; return true;
        case BinOp::Mul: *out = l * r; return true;
        case BinOp::Div: if (r == 0) return false; *out = l / r; return true;
        default: return false;
        }
    }
    return false;
}

void Parser::flattenFill(const Type *type, InitCursor &c, int base,
                         std::vector<GlobalPiece> &out) {
    if (c.done()) return;
    Init &item = c.cur();

    if (item.isList) {
        c.at++;
        flattenInit(type, item, base, out);
        return;
    }
    if (const StrLit *s = stringInitialiser(item, type)) {
        c.at++;
        const std::string &text = s->text();
        if (static_cast<long long>(text.size()) > type->length())
            src_.fail(item.pos, "the string has " + std::to_string(text.size()) +
                                " characters and the array holds " +
                                std::to_string(type->length()));

        int w = type->pointee()->size(target_);
        for (std::size_t i = 0; i < text.size(); i++)
            out.push_back(GlobalPiece{ base + static_cast<int>(i) * w, w,
                                       static_cast<long long>(
                                           static_cast<unsigned char>(text[i])), std::string() });
        return;
    }
    if (type->isArray() || type->isStructOrUnion()) {
        flattenAggregate(type, c, base, out);
        return;
    }

    flattenScalar(type, item, base, out);
    c.at++;
}

void Parser::flattenAggregate(const Type *type, InitCursor &c, int base,
                              std::vector<GlobalPiece> &out) {
    if (type->isArray()) {
        const Type *elem = type->pointee();
        int step = elem->size(target_);
        for (long long i = 0; i < type->length() && !c.done(); i++)
            flattenFill(elem, c, base + static_cast<int>(i) * step, out);
        return;
    }
    const std::vector<Member> &members = type->members();
    std::size_t count = type->kind() == Kind::Union
                      ? (members.empty() ? std::size_t(0) : std::size_t(1))
                      : members.size();
    for (std::size_t i = 0; i < count && !c.done(); i++) {
        const Member &m = members[i];
        if (m.name.empty()) continue;
        if (m.isBitField())
            src_.fail(c.cur().pos,
                      "a bit-field cannot be initialised at file scope yet - "
                      "assign to it in a function");
        flattenFill(m.type, c, base + m.offset, out);
    }
}

void Parser::flattenInit(const Type *type, Init &in, int base,
                         std::vector<GlobalPiece> &out) {
    if (const StrLit *s = stringInitialiser(in, type)) {
        const std::string &text = s->text();
        if (static_cast<long long>(text.size()) > type->length())
            src_.fail(in.pos, "the string has " + std::to_string(text.size()) +
                              " characters and the array holds " +
                              std::to_string(type->length()));
        int w = type->pointee()->size(target_);
        for (std::size_t i = 0; i < text.size(); i++)
            out.push_back(GlobalPiece{ base + static_cast<int>(i) * w, w,
                                       static_cast<long long>(
                                           static_cast<unsigned char>(text[i])), std::string() });
        return;
    }

    if (type->isArray() || type->isStructOrUnion()) {
        if (!in.isList)
            src_.fail(in.pos, type->isArray()
                              ? "an array at file scope needs a braced initialiser"
                              : "a struct or union at file scope needs a braced "
                                "initialiser");
        InitCursor c{ &in.items, 0 };
        flattenAggregate(type, c, base, out);
        if (!c.done())
            src_.fail(c.cur().pos, "this is full, and there are " +
                                   std::to_string(in.items.size() - c.at) +
                                   " more initialiser(s) after it");
        return;
    }

    if (in.isList) {
        if (in.items.size() != 1)
            src_.fail(in.pos, "this is not an aggregate and takes one value");
        flattenInit(type, in.items[0], base, out);
        return;
    }
    flattenScalar(type, in, base, out);
}

void Parser::flattenScalar(const Type *type, Init &in, int base,
                           std::vector<GlobalPiece> &out) {
    ExprPtr value = decay(std::move(in.value));

    if (type->isFloating()) {
        long double d;
        if (!foldDouble(*value, target_, &d))
            src_.fail(in.pos, "expected a constant initialiser, and this is not "
                              "a constant");
        long long bits = 0;
        if (type->isX87(target_)) {

            unsigned long long sig = 0;
            unsigned int hi = 0;
            x87Parts(d, &sig, &hi);
            out.push_back(GlobalPiece{ base, 8, static_cast<long long>(sig),
                                       std::string() });
            out.push_back(GlobalPiece{ base + 8, 2, static_cast<long long>(hi),
                                       std::string() });
            return;
        }
        if (type->kind() == Kind::Float) {
            float f = static_cast<float>(d);
            unsigned int u;
            std::memcpy(&u, &f, sizeof u);
            bits = static_cast<long long>(u);
        } else {
            double dd = static_cast<double>(d);
            unsigned long long u;
            std::memcpy(&u, &dd, sizeof u);
            bits = static_cast<long long>(u);
        }
        out.push_back(GlobalPiece{ base, type->size(target_), bits, std::string() });
        return;
    }

    if (type->isPointer()) {
        std::string sym;
        long long off = 0;
        if (foldAddress(*value, &sym, &off)) {
            out.push_back(GlobalPiece{ base, type->size(target_), off, sym });
            return;
        }
        // **An integer constant cast to a pointer** (1.12): `(UART_REGS *)0x01C42000`, a device's registers by their
        // address - C99's address constant (6.6/9), and the other constant expression C90 lets an implementation
        // take (6.4), which every compiler for a device does. The casts between pointers it went through are kept.
        long long a;
        if (foldIntegerAddress(*value, &a, in.pos)) {
            const int width = type->size(target_);
            if (width < 8) a = static_cast<long long>(static_cast<unsigned long long>(a) &
                                                      ((1ULL << (8 * width)) - 1));
            out.push_back(GlobalPiece{ base, width, a, std::string() });
            return;
        }
    }

    long long v;
    // `(unsigned long)(char *)0x3000`: such an address made a number again (1.17)
    if (type->isInteger()) if (const Cast *c = dynamic_cast<const Cast *>(value.get()))
        if (c->value().type()->isPointer() && foldIntegerAddress(c->value(), &v, in.pos)) {
            v = narrowTo(v, type);
            out.push_back(GlobalPiece{ base, type->size(target_), v, std::string() });
            return;
        }
    if (!fold(*value, &v, in.pos))
        src_.fail(in.pos, "expected a constant initialiser, and this is not an "
                          "integer constant expression");
    warnInitialiserRange(*value, type, in.pos);
    if (type->isInteger()) v = narrowTo(v, type);
    out.push_back(GlobalPiece{ base, type->size(target_), v, std::string() });
}

// **An address made of an integer constant** (1.12, 1.17): `(T *)0x01C42000` through any casts between pointers, and
// (1.17) such an address plus or minus an integer constant - `(int *)0x1000 + 4`, `(char *)0x1000 - 1`: C99's address
// constant (6.6/9), which cl and cpp11 take; 1.12 took the cast alone (Fable 5.2's review of 2026-12-15).
bool Parser::foldIntegerAddress(const Expr &e, long long *out, std::size_t pos) const {
    if (!e.type()->isPointer()) return false;
    if (const Cast *c = dynamic_cast<const Cast *>(&e)) {
        if (c->value().type()->isPointer()) return foldIntegerAddress(c->value(), out, pos);
        return c->value().type()->isInteger() && fold(c->value(), out, pos);
    }
    if (const Binary *b = dynamic_cast<const Binary *>(&e)) {
        long long a, n;
        if ((b->op() == BinOp::Add || b->op() == BinOp::Sub) && b->rhs().type()->isInteger() &&
            foldIntegerAddress(b->lhs(), &a, pos) && fold(b->rhs(), &n, pos)) {
            *out = b->op() == BinOp::Add ? a + n : a - n;
            return true;
        }
    }
    return false;
}

void Parser::typedefFunctionSuffix(Declared &td) {
    if (!peek().is("(")) return;
    std::vector<const Type *> params;
    bool variadic = false;
    parameterTypes(params, variadic);
    td.type = types_.functionType(td.type, std::move(params), variadic, listWasEmpty_);
}

bool Parser::foldAddress(const Expr &e, std::string *sym, long long *off) const {
    if (const Cast *c = dynamic_cast<const Cast *>(&e))
        return e.type()->isPointer() && foldAddress(c->value(), sym, off);

    if (const StrLit *s = dynamic_cast<const StrLit *>(&e)) {
        *sym = s->label();
        *off = 0;
        return true;
    }

    if (e.type()->isArray() || e.type()->isFunction())
        return addressOfObject(e, sym, off);

    if (const Unary *u = dynamic_cast<const Unary *>(&e)) {
        if (u->op() == '&') return addressOfObject(u->operand(), sym, off);

        if (u->op() == '*') return foldAddress(u->operand(), sym, off);
        return false;
    }

    if (const Binary *b = dynamic_cast<const Binary *>(&e)) {
        if (b->op() != BinOp::Add && b->op() != BinOp::Sub) return false;
        long long n = 0;

        if (foldAddress(b->lhs(), sym, off) && fold(b->rhs(), &n, 0)) {
            *off += (b->op() == BinOp::Add) ? n : -n;
            return true;
        }

        if (b->op() == BinOp::Add && fold(b->lhs(), &n, 0) &&
            foldAddress(b->rhs(), sym, off)) {
            *off += n;
            return true;
        }
        return false;
    }
    return false;
}

bool Parser::addressOfObject(const Expr &e, std::string *sym, long long *off) const {
    if (const Var *v = dynamic_cast<const Var *>(&e)) {

        if (v->isLocal()) return false;
        *sym = v->name();
        *off = 0;
        return true;
    }
    if (const MemberAccess *m = dynamic_cast<const MemberAccess *>(&e)) {
        if (m->isBitField()) return false;
        if (!addressOfObject(m->object(), sym, off)) return false;
        *off += m->offset();
        return true;
    }
    if (const Unary *u = dynamic_cast<const Unary *>(&e))
        if (u->op() == '*') return foldAddress(u->operand(), sym, off);
    return false;
}

static const char *const kControlRegisters[] = { "AMR", "CSR", "IER", "IFR", "ISR", "ICR", "ISTP", "IRP", "NRP", "TSCL", "TSCH", "ILC",
    "RILC", "REP", "DNUM", "SSR", "GPLYA", "GPLYB", "GFPGFR", "TSR", "ITSR", "NTSR", "ECR", "EFR", "IERR", "PCE1", "FADCR", "FAUCR", "FMCR" };
bool Parser::cregisterName(const std::string &n) {
    for (const char *k : kControlRegisters) if (n == k) return true;
    return false;
}

// A read of a control register: the value __cregister_get_<NAME>() returns. Where the name stands just before an
// `=` it is only being written, and a register that cannot be read - ISR, ICR and ECR set and clear flags - is let
// stand for assign() to turn into the write; read anywhere else, such a register is refused here.
ExprPtr Parser::cregisterRead(const std::string &name) {
    const bool target = peek().is("=");
    if (!target) {
        if (name == "ISR" || name == "ICR" || name == "ECR")
            src_.fail(tokens_[at_ > 0 ? at_ - 1 : 0].pos, "'" + name + "' is written only - it sets or clears flags, and " +
                      (name == "ECR" ? "EFR" : "IFR") + " is where they are read");
        cregisterGets_.insert(name);
    }
    ExprPtr n(new Call("__cregister_get_" + name, nullptr, std::vector<ExprPtr>(), false));
    n->setType(types_.get(Kind::UInt));
    return n;
}
bool Parser::isCregisterRead(const Expr &e, std::string &name) {
    const Call *c = dynamic_cast<const Call *>(&e);
    if (c == nullptr || c->callee() != nullptr || !c->args().empty() || c->name().compare(0, 16, "__cregister_get_") != 0) return false;
    name = c->name().substr(16);
    return true;
}
// A write: __cregister_set_<NAME>(value), whose value is the value written.
ExprPtr Parser::cregisterWrite(const std::string &name, ExprPtr value, std::size_t pos) {
    if (name == "IFR" || name == "TSCH" || name == "PCE1" || name == "DNUM" || name == "EFR")
        src_.fail(pos, "'" + name + "' is read only" + (name == "IFR" ? ": write ISR to set an interrupt's flag and ICR to clear one"
                       : name == "EFR" ? ": write ECR to clear an exception's flag" : std::string()));
    const Type *to = types_.get(Kind::UInt);
    checkAssignable(*value, to, pos, "the control register");
    std::vector<ExprPtr> args;
    args.push_back(convert(std::move(value), to));
    cregisterSets_.insert(name);
    ExprPtr n(new Call("__cregister_set_" + name, nullptr, std::move(args), false));
    n->setType(to);
    return n;
}

ExprPtr Parser::objectRef(const std::string &name) {
    if (const Local *l = findLocal(name)) {
        Var *v = l->staticName.empty() ? Var::local(name, l->offset)
                                       : Var::global(l->staticName);
        v->setReadOnly(l->isConst);
        v->setNoAddress(l->isRegister);
        ExprPtr n(v);
        n->setType(l->type);
        return n;
    }
    if (cregisters_.count(name) != 0) return cregisterRead(name);
    if (const GlobalSym *g = findGlobal(name)) {
        Var *v = Var::global(name);
        v->setReadOnly(g->isConst);
        ExprPtr n(v);
        n->setType(g->type);
        return n;
    }
    return nullptr;
}

ExprPtr Parser::finishCall(const std::string &name, ExprPtr callee,
                           const Type *returns,
                           const std::vector<const Type *> &params,
                           bool variadic, std::size_t pos, bool unprototyped) {
    std::vector<ExprPtr> args;
    if (!consume(")")) {
        for (;;) {
            args.push_back(decay(assign()));
            if (consume(")")) break;
            expect(",");
        }
    }

    // A function with no prototype - an implicit declaration (1.12): every argument default-promoted and none
    // checked, and all of them named - passed as a prototype of their promoted types passes them, which is how the
    // definition takes them where it agrees with the call, as C90 asks of it.
    if (unprototyped) {
        for (std::size_t i = 0; i < args.size(); i++) args[i] = defaultPromote(std::move(args[i]));
        int slot = returns->isStructOrUnion() ? allocateFrameSlot(returns) : 0;
        std::vector<int> argSlots(args.size(), 0);
        for (std::size_t i = 0; i < args.size(); i++)
            if (args[i]->type()->isStructOrUnion())
                argSlots[i] = allocateFrameSlot(args[i]->type());
        const int named = static_cast<int>(args.size());
        ExprPtr n(new Call(name, std::move(callee), std::move(args), false, slot, named, std::move(argSlots)));
        n->setType(returns);
        return n;
    }

    if (variadic ? args.size() < params.size() : args.size() != params.size())
        src_.fail(pos, "'" + name + "' takes " + (variadic ? "at least " : "") +
                       std::to_string(params.size()) + " argument(s), given " +
                       std::to_string(args.size()));

    for (std::size_t i = 0; i < args.size(); i++) {
        if (i >= params.size()) {
            args[i] = defaultPromote(std::move(args[i]));
            continue;
        }
        checkAssignable(*args[i], params[i], pos,
                        "argument " + std::to_string(i + 1) + " of '" + name + "'");
        args[i] = convert(std::move(args[i]), params[i]);
    }

    int slot = returns->isStructOrUnion() ? allocateFrameSlot(returns) : 0;
    int named = static_cast<int>(params.size());

    std::vector<int> argSlots(args.size(), 0);
    for (std::size_t i = 0; i < args.size(); i++)
        if (args[i]->type()->isStructOrUnion())
            argSlots[i] = allocateFrameSlot(args[i]->type());

    // **`_alloca` and `alloca` are the compiler's own**, as cl's are: <malloc.h> declares `void *_alloca(size_t)` and
    // spells alloca as it, and each backend lowers the call where it stands (docs\Runtime_Design.md 9.4).
    const bool stackBlock = callee == nullptr && args.size() == 1 && returns->isPointer() &&
                            (name == "_alloca" || name == "alloca");
    Call *call = new Call(name, std::move(callee), std::move(args), variadic, slot, named, std::move(argSlots));
    if (stackBlock) { call->setAlloca(); bodyCallsAlloca_ = true; }
    ExprPtr n(call);
    n->setType(returns);
    return n;
}

// The function an expression names where it is called: `(f)`, `(*f)`, `(&f)`, `(**f)` are f (1.21, C23). Empty for
// anything else - a pointer held in an object is not known here.
static std::string calledFunction(const Expr &e) {
    const Expr *at = &e;
    for (;;) {
        const Unary *u = dynamic_cast<const Unary *>(at);
        if (u == nullptr || (u->op() != '*' && u->op() != '&')) break;
        at = &u->operand();
    }
    if (const Var *v = dynamic_cast<const Var *>(at))
        if (!v->isLocal() && v->type() != nullptr && v->type()->isFunction()) return v->name();
    return std::string();
}

ExprPtr Parser::postfix() {
    const std::size_t start = peek().pos;
    ExprPtr n = primary(current_);
    for (bool first = true;; first = false) {
        std::size_t pos = peek().pos;
        if (!first) link(pos, 2);  // the postfix operator just read

        if (peek().is("(") && n->type()->isFunctionPointer()) {
            at_++;
            // `(tick)();`, `(*tick)();`, `(&tick)();` call tick as `tick();` does (1.21, C23, after the review)
            const std::string direct = calledFunction(*n);
            if (!direct.empty()) {
                refuseInterruptCall(direct, start);
                namedCalls_.push_back(std::make_pair(direct, start));
            }
            const Type *fn = n->type()->pointee();
            std::string called = n->type()->describe();
            n = finishCall(called, std::move(n), fn->returns(), fn->params(),
                           fn->isVariadicFn(), pos, fn->isUnprototyped());
            continue;
        }

        if (peek().is("[")) {
            at_++;
            ExprPtr index = expr();
            expect("]");
            ExprPtr sum = arithmetic(BinOp::Add, std::move(n), std::move(index), pos);
            if (!sum->type()->isPointer())
                src_.fail(pos, "subscript needs an array or a pointer");
            const Type *elem = sum->type()->pointee();
            ExprPtr deref(new Unary('*', std::move(sum)));
            deref->setType(elem);
            n = std::move(deref);
            continue;
        }

        if (peek().is("->")) {
            at_++;
            n = decay(std::move(n));    // an array is a pointer to its first element here too (1.21, C7)
            if (!n->type()->isPointer() || !n->type()->pointee()->isStructOrUnion())
                src_.fail(pos, "'->' needs a pointer to a struct or union, not '" +
                               n->type()->describe() + "'");
            const Type *obj = n->type()->pointee();
            ExprPtr deref(new Unary('*', std::move(n)));
            deref->setType(obj);
            n = std::move(deref);
            std::string name = expectIdent("a member name");
            const Member *m = obj->findMember(name);
            if (!m) src_.fail(pos, "'" + obj->describe() + "' has no member '" + name + "'");
            ExprPtr acc(new MemberAccess(std::move(n), name, m->offset,
                                         m->width, m->bitOffset));
            acc->setType(m->type);
            n = std::move(acc);
            continue;
        }

        if (peek().is("++") || peek().is("--")) {
            bool up = peek().is("++");
            at_++;
            n = incDec(std::move(n), up, false, pos);
            continue;
        }

        if (peek().is(".")) {
            at_++;
            if (!n->type()->isStructOrUnion())
                src_.fail(pos, "'.' needs a struct or union, not '" +
                               n->type()->describe() + "'");
            const Type *obj = n->type();
            // **A struct that an assignment, a comma or a '?:' gives is a value with no address** (1.21, C12:
            // `(t = mk(3)).x` was "codegen: this has no address", with no line): it is kept in a slot of the
            // frame, and the member read from there - `*($member = (t = mk(3)), &$member)` - as a call's result
            // is read from its own slot. What is read is a value still: isLvalue says so.
            if (dynamic_cast<const Assign *>(n.get()) != nullptr || dynamic_cast<const Comma *>(n.get()) != nullptr ||
                dynamic_cast<const Conditional *>(n.get()) != nullptr) {
                const int slot = allocateFrameSlot(obj);
                ExprPtr keep(Var::local(kRvalueStruct, slot));
                keep->setType(obj);
                ExprPtr save(new Assign(std::move(keep), std::move(n)));
                save->setType(obj);
                ExprPtr again(Var::local(kRvalueStruct, slot));
                again->setType(obj);
                ExprPtr at(new Unary('&', std::move(again)));
                at->setType(types_.pointerTo(obj));
                ExprPtr both(new Comma(std::move(save), std::move(at)));
                both->setType(types_.pointerTo(obj));
                ExprPtr held(new Unary('*', std::move(both)));
                held->setType(obj);
                n = std::move(held);
            }
            std::string name = expectIdent("a member name");
            const Member *m = obj->findMember(name);
            if (!m) src_.fail(pos, "'" + obj->describe() + "' has no member '" + name + "'");
            ExprPtr acc(new MemberAccess(std::move(n), name, m->offset,
                                         m->width, m->bitOffset));
            acc->setType(m->type);
            n = std::move(acc);
            continue;
        }

        return n;
    }
}

// A prefix operator is one level of nesting (1.20): `- - - ... a` recurses here, once per operator.
ExprPtr Parser::unary() {
    const Token &t = peek();
    static const char *const kPrefix[] = { "+", "-", "++", "--", "~", "!", "&", "*", "sizeof" };
    for (const char *op : kPrefix)
        if (t.is(op)) {
            Nesting nest(this, t.pos, "operator");
            return unaryOperator();
        }
    return postfix();
}

ExprPtr Parser::unaryOperator() {
    std::size_t pos = peek().pos;

    if (consume("+")) return decay(castExpr());

    if (peek().is("++") || peek().is("--")) {
        bool inc = peek().is("++");
        at_++;
        return incDec(unary(), inc, true, pos);
    }
    if (consume("~")) {
        ExprPtr v = decay(castExpr());
        if (!v->type()->isInteger())
            src_.fail(pos, "'~' needs an integer, not '" + v->type()->describe() + "'");
        const Type *t = promote(v->type());
        ExprPtr ones(new Num(-1LL));
        ones->setType(t);
        ExprPtr n(new Binary(BinOp::BitXor, convert(std::move(v), t), std::move(ones)));
        n->setType(t);
        return n;
    }
    if (consume("!")) {
        ExprPtr v = decay(castExpr());
        requireScalar(*v, pos, "'!'");
        ExprPtr node(new Unary('!', std::move(v)));
        node->setType(types_.intType());
        return node;
    }
    if (consume("-")) {
        ExprPtr v = decay(castExpr());
        if (!v->type()->isArithmetic())
            src_.fail(pos, "unary '-' needs a number, not '" + v->type()->describe() + "'");
        const Type *t = promote(v->type());
        ExprPtr n(new Unary('-', convert(std::move(v), t)));
        n->setType(t);
        return n;
    }
    if (consume("&")) {
        const bool ofStar = peek().is("*"), ofAmp = peek().is("&");
        ExprPtr v = castExpr();
        if (const MemberAccess *m = dynamic_cast<const MemberAccess *>(v.get()))
            if (m->isBitField())
                src_.fail(pos, "'" + m->name() + "' is a bit-field, and a "
                               "bit-field has no address");
        if (const Var *rv = dynamic_cast<const Var *>(v.get()))
            if (rv->noAddress())
                src_.fail(pos, "'" + rv->name() + "' is register, and a register "
                               "object has no address - drop the register");
        if (dynamic_cast<const Conditional *>(v.get()) != nullptr)
            src_.fail(pos, "'?:' is not an lvalue, and its address cannot be "
                           "taken - assign it to something first");
        {
            std::string creg;
            if (isCregisterRead(*v, creg))
                src_.fail(pos, "'" + creg + "' is a control register: it is in the CPU, not in memory, and has no address");
        }
        if (dynamic_cast<const Call *>(v.get()) != nullptr)
            src_.fail(pos, "a call is not an lvalue, and its address cannot be "
                           "taken - assign it to something first");
        // an assignment, a comma and a struct value's member are values too (C90 6.3.16, 6.3.17; 1.21, C12)
        if (dynamic_cast<const Assign *>(v.get()) != nullptr || dynamic_cast<const Comma *>(v.get()) != nullptr)
            src_.fail(pos, "an assignment or a comma is not an lvalue in C, and its address cannot be taken - "
                           "take the address of what it assigns or names");
        if (const MemberAccess *m = dynamic_cast<const MemberAccess *>(v.get()))
            if (!isLvalue(*m))
                src_.fail(pos, "'" + m->name() + "' is a member of a struct value - a call's result, an "
                               "assignment's or a comma's - which has no address; keep the struct in a variable first");
        // &f, f a function: a function's name already stands for its address here (primary() gives &f), and C
        // makes &f that same pointer - 1.15 took the address again, 'void (*)(void) *', and refused example(&f).
        // `&*pf` (1.17): `*pf` is a function designator, and & of it is pf's value again - 1.16 did it for a name only,
        // and `&*pf` was the address of the variable pf (Fable 5.2's review of 2026-12-15). `& &f` is refused: &f is
        // no lvalue (6.3.3.2).
        // `*pf` stands as pf's value itself, no `*` node (the `*` of a pointer to a function pointer is one).
        if (ofStar && v->type()->isFunctionPointer() && !(dynamic_cast<const Unary *>(v.get()) != nullptr &&
                                                       static_cast<const Unary *>(v.get())->op() == '*'))
            return v;
        if (const Unary *u = dynamic_cast<const Unary *>(v.get()))
            if (u->op() == '&' && u->operand().type()->isFunction()) {
                if (ofAmp)
                    src_.fail(pos, "'&' of a function's address - the address is a value, not an lvalue, and has no "
                                   "address of its own");
                return v;
            }
        const Type *of = v->type();
        ExprPtr n(new Unary('&', std::move(v)));
        n->setType(types_.pointerTo(of));
        return n;
    }
    if (consume("*")) {
        ExprPtr v = decay(castExpr());
        if (!v->type()->isPointer())
            src_.fail(pos, "'*' needs a pointer, not '" + v->type()->describe() + "'");

        if (v->type()->pointee()->isFunction()) return v;
        const Type *elem = v->type()->pointee();
        if (elem->isVoid()) src_.fail(pos, "'void *' cannot be dereferenced");
        ExprPtr n(new Unary('*', std::move(v)));
        n->setType(elem);
        return n;
    }
    if (peek().is("sizeof")) {
        at_++;
        const Type *measured = nullptr;
        if (peek().is("(") && [this] {
                std::size_t save = at_; at_++; bool t = atTypeName(); at_ = save; return t;
            }()) {
            at_++;
            StorageClass sc;
            measured = specifiers(&sc);
            measured = declarator(measured, true).type;
            expect(")");
        } else {
            ExprPtr operand = unary();
            if (const MemberAccess *m = dynamic_cast<const MemberAccess *>(operand.get()))
                if (m->isBitField())
                    src_.fail(pos, "sizeof cannot be applied to '" + m->name() +
                                   "', which is a bit-field");
            measured = operand->type();
        }
        if (!measured->isComplete())
            src_.fail(pos, "sizeof needs a complete type");
        ExprPtr n(new Num(static_cast<long long>(measured->size(target_))));
        n->setType(types_.get(target_.sizeType()));
        return n;
    }
    return postfix();
}

ExprPtr Parser::castExpr() {
    if (peek().is("(")) {
        std::size_t save = at_;
        at_++;
        if (atTypeName()) {
            Nesting nest(this, tokens_[save].pos, "cast");
            StorageClass sc;
            const Type *to = specifiers(&sc);
            to = declarator(to, true).type;
            expect(")");
            ExprPtr v = decay(castExpr());
            if (to->isVoid()) return ExprPtr(new Cast(to, std::move(v)));
            return convert(std::move(v), to);
        }
        at_ = save;
    }
    return unary();
}

ExprPtr Parser::mul() {
    ExprPtr n = castExpr();
    for (;;) {
        std::size_t pos = peek().pos;
        if (peek().is("*") || peek().is("/") || peek().is("%")) link(pos);
        if (consume("*"))      n = arithmetic(BinOp::Mul, std::move(n), castExpr(), pos);
        else if (consume("/")) n = arithmetic(BinOp::Div, std::move(n), castExpr(), pos);
        else if (consume("%")) n = arithmetic(BinOp::Mod, std::move(n), castExpr(), pos);
        else return n;
    }
}

ExprPtr Parser::add() {
    ExprPtr n = mul();
    for (;;) {
        std::size_t pos = peek().pos;
        if (peek().is("+") || peek().is("-")) link(pos);
        if (consume("+"))      n = arithmetic(BinOp::Add, std::move(n), mul(), pos);
        else if (consume("-")) n = arithmetic(BinOp::Sub, std::move(n), mul(), pos);
        else return n;
    }
}

ExprPtr Parser::shift() {
    ExprPtr n = add();
    for (;;) {
        BinOp op;
        if (consume("<<"))      op = BinOp::Shl;
        else if (consume(">>")) op = BinOp::Shr;
        else return n;

        link(peek().pos);
        n = shiftOf(op, std::move(n), add());
    }
}

ExprPtr Parser::relational() {
    ExprPtr n = shift();
    for (;;) {
        if (peek().is("<") || peek().is("<=") || peek().is(">") || peek().is(">=")) link(peek().pos);
        if (consume("<"))       n = comparison(BinOp::Lt, std::move(n), shift());
        else if (consume("<=")) n = comparison(BinOp::Le, std::move(n), shift());
        else if (consume(">"))  n = comparison(BinOp::Gt, std::move(n), shift());
        else if (consume(">=")) n = comparison(BinOp::Ge, std::move(n), shift());
        else return n;
    }
}

ExprPtr Parser::equality() {
    ExprPtr n = relational();
    for (;;) {
        if (peek().is("==") || peek().is("!=")) link(peek().pos);
        if (consume("=="))      n = comparison(BinOp::Eq, std::move(n), relational());
        else if (consume("!=")) n = comparison(BinOp::Ne, std::move(n), relational());
        else return n;
    }
}

ExprPtr Parser::bitAnd() {
    ExprPtr n = equality();
    while (peek().is("&")) {
        std::size_t pos = peek().pos; at_++;
        link(pos);
        n = arithmetic(BinOp::BitAnd, std::move(n), equality(), pos);
    }
    return n;
}

ExprPtr Parser::bitXor() {
    ExprPtr n = bitAnd();
    while (peek().is("^")) {
        std::size_t pos = peek().pos; at_++;
        link(pos);
        n = arithmetic(BinOp::BitXor, std::move(n), bitAnd(), pos);
    }
    return n;
}

ExprPtr Parser::bitOr() {
    ExprPtr n = bitXor();
    while (peek().is("|")) {
        std::size_t pos = peek().pos; at_++;
        link(pos);
        n = arithmetic(BinOp::BitOr, std::move(n), bitXor(), pos);
    }
    return n;
}

ExprPtr Parser::logicalAnd() {
    ExprPtr n = bitOr();
    while (peek().is("&&")) {
        std::size_t pos = peek().pos;
        at_++;
        link(pos);
        ExprPtr r = decay(bitOr());
        n = decay(std::move(n));
        requireScalar(*n, pos, "'&&'");
        requireScalar(*r, pos, "'&&'");
        ExprPtr node(new Binary(BinOp::LAnd, std::move(n), std::move(r)));
        node->setType(types_.intType());
        n = std::move(node);
    }
    return n;
}

ExprPtr Parser::logicalOr() {
    ExprPtr n = logicalAnd();
    while (peek().is("||")) {
        std::size_t pos = peek().pos;
        at_++;
        link(pos);
        ExprPtr r = decay(logicalAnd());
        n = decay(std::move(n));
        requireScalar(*n, pos, "'||'");
        requireScalar(*r, pos, "'||'");
        ExprPtr node(new Binary(BinOp::LOr, std::move(n), std::move(r)));
        node->setType(types_.intType());
        n = std::move(node);
    }
    return n;
}

// A struct that is a value - a call's result, or one kept in a slot by postfix() (1.21, C12) - and its members.
static bool isValueStruct(const Expr &e) {
    if (dynamic_cast<const Call *>(&e)) return true;
    if (const MemberAccess *m = dynamic_cast<const MemberAccess *>(&e)) return isValueStruct(m->object());
    if (const Unary *u = dynamic_cast<const Unary *>(&e))
        if (u->op() == '*')
            if (const Comma *c = dynamic_cast<const Comma *>(&u->operand()))
                if (const Unary *a = dynamic_cast<const Unary *>(&c->right()))
                    if (const Var *v = dynamic_cast<const Var *>(&a->operand())) return v->name() == kRvalueStruct;
    return false;
}

static bool isLvalue(const Expr &e) {
    if (dynamic_cast<const Var *>(&e)) return true;
    if (const MemberAccess *m = dynamic_cast<const MemberAccess *>(&e)) return !isValueStruct(m->object());
    if (const Unary *u = dynamic_cast<const Unary *>(&e)) return u->op() == '*';
    return false;
}

ExprPtr Parser::clonePure(const Expr &e) {
    if (const Num *n = dynamic_cast<const Num *>(&e)) {

        ExprPtr c(n->type() && n->type()->isFloating() ? new Num(n->dvalue())
                                                      : new Num(n->value()));
        c->setType(n->type());
        return c;
    }
    if (const Var *v = dynamic_cast<const Var *>(&e)) {
        Var *raw = v->isLocal() ? Var::local(v->name(), v->offset())
                                : Var::global(v->name());
        raw->setReadOnly(v->readOnly());
        raw->setNoAddress(v->noAddress());
        ExprPtr c(raw);
        c->setType(v->type());
        return c;
    }
    if (const StrLit *s = dynamic_cast<const StrLit *>(&e)) {
        ExprPtr c(new StrLit(s->label(), s->text()));
        c->setType(s->type());
        return c;
    }
    if (const Cast *k = dynamic_cast<const Cast *>(&e)) {

        ExprPtr inner = clonePure(k->value());
        if (!inner) return nullptr;
        return ExprPtr(new Cast(k->type(), std::move(inner)));
    }
    if (const Unary *u = dynamic_cast<const Unary *>(&e)) {
        ExprPtr inner = clonePure(u->operand());
        if (!inner) return nullptr;
        ExprPtr c(new Unary(u->op(), std::move(inner)));
        c->setType(u->type());
        return c;
    }
    if (const Binary *b = dynamic_cast<const Binary *>(&e)) {
        ExprPtr l = clonePure(b->lhs());
        if (!l) return nullptr;
        ExprPtr r = clonePure(b->rhs());
        if (!r) return nullptr;
        ExprPtr c(new Binary(b->op(), std::move(l), std::move(r)));
        c->setType(b->type());
        return c;
    }
    if (const MemberAccess *m = dynamic_cast<const MemberAccess *>(&e)) {
        ExprPtr obj = clonePure(m->object());
        if (!obj) return nullptr;
        ExprPtr c(new MemberAccess(std::move(obj), m->name(), m->offset(),
                                   m->width(), m->bitOffset()));
        c->setType(m->type());
        return c;
    }
    return nullptr;
}

ExprPtr Parser::cloneLvalue(const Expr &e, std::size_t pos) {
    if (ExprPtr copy = clonePure(e)) return copy;
    src_.fail(pos, "the left of a compound assignment is read and then written, "
                   "so it is evaluated twice, and this one has an effect that "
                   "cannot happen twice - give the subscript or the call a name "
                   "first, or write it out as 'x = x op e'");
}

ExprPtr Parser::shiftOf(BinOp op, ExprPtr lhs, ExprPtr rhs) {
    const Type *lt = promote(lhs->type());
    const Type *rt = promote(rhs->type());
    ExprPtr n(new Binary(op, convert(std::move(lhs), lt),
                             convert(std::move(rhs), rt)));
    n->setType(lt);
    return n;
}

void Parser::requireAssignable(const Expr &e, std::size_t pos, const char *what) {
    {
        std::string creg;
        if (isCregisterRead(e, creg))
            src_.fail(pos, "'" + creg + "' is a control register: write it with = or with an operator and =, as in " + creg + " |= 1 - ++ and -- are not for it");
    }
    if (!isLvalue(e))
        src_.fail(pos, std::string(what) + " is not something that can be assigned to");
    if (e.type()->isArray())
        src_.fail(pos, "an array cannot be assigned to");
    if (const Var *v = dynamic_cast<const Var *>(&e))
        if (v->readOnly())
            src_.fail(pos, "'" + v->name() + "' is const and cannot be assigned to");
}

ExprPtr Parser::compound(BinOp op, ExprPtr target, ExprPtr value, std::size_t pos) {
    requireAssignable(*target, pos, "the left of a compound assignment");
    const Type *to = target->type();

    if (ExprPtr readBack = clonePure(*target)) {
        ExprPtr combined = (op == BinOp::Shl || op == BinOp::Shr)
            ? shiftOf(op, std::move(readBack), std::move(value))
            : arithmetic(op, std::move(readBack), std::move(value), pos);
        ExprPtr node(new Assign(std::move(target), convert(std::move(combined), to)));
        node->setType(to);
        return node;
    }

    if (const MemberAccess *m = dynamic_cast<const MemberAccess *>(target.get()))
        if (m->isBitField())
            src_.fail(pos, "'" + m->name() + "' is a bit-field, so it has no "
                           "address to take - and the object it is reached "
                           "through has an effect that cannot happen twice; "
                           "give that object a name first");

    const Type *ptr = types_.pointerTo(to);
    int slot = allocateFrameSlot(ptr);

    const std::string hidden = "$compound";

    ExprPtr addr(new Unary('&', std::move(target)));
    addr->setType(ptr);
    ExprPtr slotVar(Var::local(hidden, slot));
    slotVar->setType(ptr);
    ExprPtr save(new Assign(std::move(slotVar), std::move(addr)));
    save->setType(ptr);

    ExprPtr through[2];
    for (int k = 0; k < 2; k++) {
        ExprPtr v(Var::local(hidden, slot));
        v->setType(ptr);
        ExprPtr d(new Unary('*', std::move(v)));
        d->setType(to);
        through[k] = std::move(d);
    }

    ExprPtr combined = (op == BinOp::Shl || op == BinOp::Shr)
        ? shiftOf(op, std::move(through[0]), std::move(value))
        : arithmetic(op, std::move(through[0]), std::move(value), pos);
    ExprPtr store(new Assign(std::move(through[1]), convert(std::move(combined), to)));
    store->setType(to);

    ExprPtr node(new Comma(std::move(save), std::move(store)));
    node->setType(to);
    return node;
}

ExprPtr Parser::incDec(ExprPtr target, bool increment, bool prefix, std::size_t pos) {
    if (prefix) {
        ExprPtr one(new Num(1LL));
        one->setType(types_.intType());
        return compound(increment ? BinOp::Add : BinOp::Sub, std::move(target),
                        std::move(one), pos);
    }

    const char *what = increment ? "the operand of postfix '++'"
                                 : "the operand of postfix '--'";
    requireAssignable(*target, pos, what);
    const Type *t = target->type();
    if (!t->isScalar())
        src_.fail(pos, std::string(what) + " needs a number or a pointer, not '" +
                       t->describe() + "'");
    // **Postfix on a bit-field** (1.21, C9): it has no address for Postfix to step, so the field is read into a slot
    // of the frame, written back one more or less, and the slot is the value - `($postfix = f.a, f.a = $postfix + 1,
    // $postfix)`. The field is named twice, so it has to be reached without an effect, as a compound assignment's.
    if (const MemberAccess *m = dynamic_cast<const MemberAccess *>(target.get()))
        if (m->isBitField()) {
            ExprPtr read = clonePure(*target);
            if (!read)
                src_.fail(pos, "'" + m->name() + "' is a bit-field, so it has no address to take - and the "
                               "object it is reached through has an effect that cannot happen twice; give that "
                               "object a name first");
            const int slot = allocateFrameSlot(t);
            const std::string hidden = "$postfix";
            ExprPtr keep(Var::local(hidden, slot));
            keep->setType(t);
            ExprPtr save(new Assign(std::move(keep), std::move(read)));
            save->setType(t);
            ExprPtr old(Var::local(hidden, slot));
            old->setType(t);
            ExprPtr one(new Num(1LL));
            one->setType(types_.intType());
            ExprPtr next = arithmetic(increment ? BinOp::Add : BinOp::Sub, std::move(old), std::move(one), pos);
            ExprPtr store(new Assign(std::move(target), convert(std::move(next), t)));
            store->setType(t);
            ExprPtr value(Var::local(hidden, slot));
            value->setType(t);
            ExprPtr tail(new Comma(std::move(store), std::move(value)));
            tail->setType(t);
            ExprPtr n(new Comma(std::move(save), std::move(tail)));
            n->setType(t);
            return n;
        }
    if (t->isPointer() && !t->pointee()->isComplete())
        src_.fail(pos, std::string(what) + " is '" + t->describe() +
                       "', and there is no size to step by");

    long long step = t->isPointer() ? t->pointee()->size(target_) : 1;
    ExprPtr n(new Postfix(std::move(target), increment, step));
    n->setType(t);
    return n;
}

ExprPtr Parser::conditional() {
    ExprPtr cond = logicalOr();
    if (!peek().is("?")) return cond;

    std::size_t pos = peek().pos;
    Nesting nest(this, pos, "'?:'");
    at_++;
    cond = decay(std::move(cond));
    requireScalar(*cond, pos, "the condition of '?:'");

    ExprPtr a = decay(expr());
    expect(":");
    ExprPtr b = decay(conditional());

    const Type *ta = a->type();
    const Type *tb = b->type();
    const Type *result = nullptr;

    if (ta->isArithmetic() && tb->isArithmetic()) {
        result = usualArithmetic(ta, tb);
        a = convert(std::move(a), result);
        b = convert(std::move(b), result);
    } else if (ta == tb) {
        result = ta;
    } else if (ta->isPointer() && isNullConstant(*b)) {
        result = ta;
        b = convert(std::move(b), result);
    } else if (tb->isPointer() && isNullConstant(*a)) {
        result = tb;
        a = convert(std::move(a), result);
    } else {
        src_.fail(pos, "the arms of '?:' have incompatible types '" +
                       ta->describe() + "' and '" + tb->describe() + "'");
    }

    ExprPtr n(new Conditional(std::move(cond), std::move(a), std::move(b)));
    n->setType(result);
    return n;
}

// Every expression inside another - in parentheses, an argument, a subscript, the right of '=' - comes through
// here, so one level of nesting is counted here for each (1.20).
ExprPtr Parser::assign() {
    Nesting nest(this, peek().pos, "expression");
    ExprPtr n = conditional();

    static const struct { const char *tok; BinOp op; } kCompound[] = {
        { "+=", BinOp::Add }, { "-=", BinOp::Sub }, { "*=", BinOp::Mul },
        { "/=", BinOp::Div }, { "%=", BinOp::Mod }, { "&=", BinOp::BitAnd },
        { "|=", BinOp::BitOr }, { "^=", BinOp::BitXor },
        { "<<=", BinOp::Shl }, { ">>=", BinOp::Shr },
    };
    // a control register on the left: CSR |= 1 is the read, the operation and the write; IER = 0x12 the write alone
    std::string creg;
    if (isCregisterRead(*n, creg)) {
        for (const auto &c : kCompound) {
            if (!peek().is(c.tok)) continue;
            std::size_t pos = peek().pos; at_++;
            ExprPtr value = decay(assign());
            ExprPtr combined = (c.op == BinOp::Shl || c.op == BinOp::Shr) ? shiftOf(c.op, std::move(n), std::move(value))
                                                                          : arithmetic(c.op, std::move(n), std::move(value), pos);
            return cregisterWrite(creg, std::move(combined), pos);
        }
        if (peek().is("=")) {
            std::size_t pos = peek().pos; at_++;
            return cregisterWrite(creg, decay(assign()), pos);
        }
    }
    for (const auto &c : kCompound) {
        if (peek().is(c.tok)) {
            std::size_t pos = peek().pos; at_++;
            return compound(c.op, std::move(n), decay(assign()), pos);
        }
    }

    if (!peek().is("=")) return n;
    std::size_t pos = peek().pos;
    at_++;

    requireAssignable(*n, pos, "the left of '='");

    const Type *to = n->type();
    ExprPtr value = decay(assign());
    checkAssignable(*value, to, pos, "the left of '='");
    ExprPtr node(new Assign(std::move(n), convert(std::move(value), to)));
    node->setType(to);
    return node;
}

ExprPtr Parser::expr() {
    ExprPtr n = assign();
    while (consume(",")) {
        link(peek().pos);
        ExprPtr right = decay(assign());
        const Type *t = right->type();
        ExprPtr c(new Comma(std::move(n), std::move(right)));
        c->setType(t);
        n = std::move(c);
    }
    return n;
}

StmtPtr Parser::declaration() {
    std::size_t pos = peek().pos;
    StmtPtr s = declarationBody();
    if (s) s->setPos(pos);
    return s;
}

StmtPtr Parser::declarationBody() {
    StorageClass sc;
    Qualifiers quals;
    const std::size_t specPos = peek().pos;
    cregisterSpec_ = false;
    cregisterAllowed_ = true;
    sawInline_ = false;
    inlineAllowed_ = true;
    const Type *base = specifiers(&sc, &quals);
    inlineAllowed_ = false;
    if (sawInline_) inlineOnFunctionOnly(base, sc);
    cregisterAllowed_ = false;
    const int baseEnum = lastEnum_;

    if (peek().is(";")) { at_++; return StmtPtr(new Block({})); }
    if (cregisterSpec_) {
        // `extern __cregister volatile unsigned int CSR;` inside a function: cl6x takes it there too, and the name
        // is the register for the rest of the file, as it is to cl6x
        if (std::strcmp(target_.name(), "tms6747") != 0)
            src_.fail(specPos, "'__cregister' names a control register of the TMS320C6000, and this code is for another machine");
        if (sc != StorageExtern)
            src_.fail(specPos, "a control register is declared 'extern __cregister volatile unsigned int NAME;' and no other way");
        do {
            Declared d = declarator(base);
            if (!cregisterName(d.name)) src_.fail(d.pos, "'" + d.name + "' is no control register of the C6747");
            if (!(d.type->isPointer() || (d.type->isInteger() && d.type->size(target_) == 4)))
                src_.fail(d.pos, "a control register is 32 bits: declare '" + d.name + "' unsigned int");
            cregisters_.insert(d.name);
        } while (consume(","));
        expect(";");
        return StmtPtr(new Block({}));
    }

    if (sc == StorageTypedef) {
        do {
            Declared td = declarator(base);
            typedefFunctionSuffix(td);
            defineTypedef(td);
            typedefEnums_[td.name] = enumOf(td.type, base, baseEnum);
        } while (consume(","));
        expect(";");
        return StmtPtr(new Block({}));
    }

    if (sc == StorageExtern) {
        do {
            Declared d = declarator(base);
            if (peek().is("(")) { blockFunctionDeclaration(d); continue; }
            if (peek().is("="))
                src_.fail(d.pos, "'" + d.name + "' is extern, and an extern "
                                 "declaration cannot have an initialiser - the "
                                 "definition it names belongs at file scope");
            if (const GlobalSym *g = findGlobal(d.name))
                if (g->type != d.type)
                    src_.fail(d.pos, "'" + d.name + "' is declared '" +
                                     d.type->describe() + "' here and '" +
                                     g->type->describe() + "' at file scope");
            declareStaticLocal(d.name, d.type, d.pos, d.name);
        } while (consume(","));
        expect(";");
        return StmtPtr(new Block({}));
    }

    std::vector<StmtPtr> inits;
    do {
        Declared d = declarator(base);
        if (peek().is("(")) {
            if (sc == StorageStatic)
                src_.fail(d.pos, "'" + d.name + "' is a function declared inside a "
                                 "block, and such a declaration is always extern - "
                                 "drop the 'static' or move it to file scope");
            blockFunctionDeclaration(d);
            continue;
        }
        bool sizedByInitialiser = d.type->isArray() && d.type->length() < 0 &&
                                  peek().is("=");
        if (!d.type->isComplete() && !sizedByInitialiser)
            src_.fail(d.pos, "'" + d.name + "' has an incomplete type");

        if (sc == StorageStatic) {
            std::string symbol = functionName_ + "." + d.name;
            for (int n = 1; ; n++) {
                bool taken = false;
                for (const std::string &used : staticSymbols_)
                    if (used == symbol) { taken = true; break; }
                if (!taken) break;
                symbol = functionName_ + "." + d.name + "." + std::to_string(n);
            }
            staticSymbols_.push_back(symbol);
            std::vector<GlobalPiece> pieces;
            bool hasInit = false;
            // **In scope in its own initialiser, as an automatic one is** (1.17, 6.1.2.1): `static struct node n = { &n };`
            // - 1.13 did it for automatic objects only (Fable 5.2's review of 2026-12-15). An array the initialiser
            // sizes is declared after it, when its type is known.
            const bool staticSized = !(d.type->isArray() && d.type->length() < 0);
            if (staticSized) declareStaticLocal(d.name, d.type, d.pos, symbol);
            if (consume("=")) {
                Init in = parseInitialiser();
                if (d.type->isArray() && d.type->length() < 0)
                    d.type = types_.arrayOf(d.type->pointee(),
                                            inferredLength(in, d.type->pointee(), d.pos));
                flattenInit(d.type, in, 0, pieces);
                hasInit = true;
            } else if (d.type->isArray() && d.type->length() < 0) {
                src_.fail(d.pos, "'" + d.name + "' has no length and no initialiser "
                                 "to take one from");
            }
            if (!staticSized) declareStaticLocal(d.name, d.type, d.pos, symbol);
            fnVars_.back().enumType = enumOf(d.type, base, baseEnum);
            locals_.back().isConst = d.objectIsConst(quals.isConst);
            current_->globals.push_back(Global{ symbol, d.type, std::move(pieces),
                                                hasInit, true,
                                                locals_.back().isConst });
            continue;
        }

        bool hasInit = peek().is("=");
        // **The name is in scope in its own initialiser** (1.13, 6.1.2.1: a declarator's scope begins just after it):
        // `int *p = malloc(4 * sizeof *p);` - 1.12 declared p after its initialiser and said "'p' was not declared".
        // An array whose length its initialiser gives is declared after it, when its type is known.
        const bool sized = !(d.type->isArray() && d.type->length() < 0);
        if (sized) {
            declare(d.name, d.type, d.pos);
            fnVars_.back().enumType = enumOf(d.type, base, baseEnum);
            locals_.back().isConst = d.objectIsConst(quals.isConst);
            locals_.back().isRegister = (sc == StorageRegister);
        }
        Init in;
        if (hasInit) {
            at_++;
            in = parseInitialiser();
            if (d.type->isArray() && d.type->length() < 0)
                d.type = types_.arrayOf(d.type->pointee(),
                                        inferredLength(in, d.type->pointee(), d.pos));
        } else if (d.type->isArray() && d.type->length() < 0) {
            src_.fail(d.pos, "'" + d.name + "' has no length and no initialiser "
                             "to take one from");
        }

        if (!sized) {
            declare(d.name, d.type, d.pos);
            fnVars_.back().enumType = enumOf(d.type, base, baseEnum);
            locals_.back().isConst = d.objectIsConst(quals.isConst);
            locals_.back().isRegister = (sc == StorageRegister);
        }

        if (hasInit) {
            std::vector<InitStep> path;
            emitInit(d.name, path, d.type, in, inits);
        }
    } while (consume(","));

    expect(";");
    return StmtPtr(new Block(std::move(inits)));
}

StmtPtr Parser::forStatement() {
    expect("for");
    expect("(");
    enterScope();
    int scope = enterBlock();

    StmtPtr init;
    if (!consume(";")) {
        if (atDeclarationStart()) init = declaration();
        else { ExprPtr e = expr(); expect(";"); init = StmtPtr(new ExprStmt(std::move(e))); }
    }

    ExprPtr cond;
    if (!peek().is(";")) {
        const std::size_t from = at_;
        cond = decay(expr());
        warnAssignmentAsCondition(*cond, from, at_);
    }
    expect(";");

    ExprPtr step;
    if (!peek().is(")")) step = decay(expr());
    expect(")");

    loopDepth_++;
    StmtPtr body = statement();
    loopDepth_--;

    leaveBlock();
    leaveScope();
    For *f = new For(std::move(init), std::move(cond),
                     std::move(step), std::move(body));
    f->setScope(scope);
    return StmtPtr(f);
}

long long Parser::constantExpression(const char *what) {
    std::size_t pos = peek().pos;
    FreshChain fresh(this);
    ExprPtr e = decay(conditional());
    long long v;
    if (!fold(*e, &v, pos))
        src_.fail(pos, std::string("expected ") + what +
                       ", and this is not an integer constant expression");
    return v;
}

bool Parser::fold(const Expr &e, long long *out, std::size_t pos) const {
    if (const Num *n = dynamic_cast<const Num *>(&e)) {
        if (n->type()->isFloating()) return false;
        *out = n->value();
        return true;
    }

    if (const Cast *c = dynamic_cast<const Cast *>(&e)) {
        long long v;
        // **A floating constant cast to an integer type** (1.20, C11; C90 6.4): `(int)3.9` is 3 in an array length,
        // an enumerator, a case label or a static initialiser, as cl and cpp11 take it. Truncated toward zero; a
        // value the type cannot hold is no constant (6.2.1.3 leaves it undefined).
        if (e.type()->isInteger() && c->value().type()->isFloating()) {
            long double d;
            if (!foldDouble(c->value(), target_, &d)) return false;
            d = d < 0 ? -std::floor(-d) : std::floor(d);
            if (!e.type()->isSigned(target_) && d >= 0) {
                if (!(d < 18446744073709551616.0L)) return false;
                v = static_cast<long long>(static_cast<unsigned long long>(d));
            } else {
                if (!(d >= -9223372036854775808.0L && d < 9223372036854775808.0L)) return false;
                v = static_cast<long long>(d);
            }
            *out = narrowTo(v, e.type());
            return true;
        }
        if (!fold(c->value(), &v, pos)) return false;
        if (!e.type()->isInteger()) return false;
        *out = narrowTo(v, e.type());
        return true;
    }

    if (const Unary *u = dynamic_cast<const Unary *>(&e)) {
        long long v;
        if (!fold(u->operand(), &v, pos)) return false;
        switch (u->op()) {
        case '-': *out = static_cast<long long>(0ULL - static_cast<unsigned long long>(v)); return true;
        case '+': *out = v; return true;
        case '!': *out = !v; return true;
        case '~': *out = ~v; return true;
        default: return false;
        }
    }

    if (const Conditional *c = dynamic_cast<const Conditional *>(&e)) {
        long long t;
        if (!fold(c->cond(), &t, pos)) return false;
        return fold(t ? c->thenArm() : c->elseArm(), out, pos);
    }

    if (const Binary *b = dynamic_cast<const Binary *>(&e)) {
        long long l, r;
        if (!fold(b->lhs(), &l, pos) || !fold(b->rhs(), &r, pos)) return false;

        const Type *t = b->lhs().type();
        bool uns = t->isInteger() && !t->isSigned(target_);
        unsigned long long ul = static_cast<unsigned long long>(l);
        unsigned long long ur = static_cast<unsigned long long>(r);

        switch (b->op()) {
        case BinOp::Add: *out = static_cast<long long>(ul + ur); return true;
        case BinOp::Sub: *out = static_cast<long long>(ul - ur); return true;
        case BinOp::Mul: *out = static_cast<long long>(ul * ur); return true;
        case BinOp::Div:
        case BinOp::Mod:
            if (r == 0) {
                if (foldQuiet_) return false;
                src_.fail(pos, "division by zero in a constant expression");
            }
            if (!uns && ul == (1ULL << 63) && r == -1) {
                *out = (b->op() == BinOp::Div) ? l : 0;
                return true;
            }
            if (b->op() == BinOp::Div)
                *out = uns ? static_cast<long long>(ul / ur) : l / r;
            else
                *out = uns ? static_cast<long long>(ul % ur) : l % r;
            return true;
        case BinOp::Shl:
        case BinOp::Shr:
            if (r < 0 || r >= 64) {
                if (foldQuiet_) return false;
                src_.fail(pos, "shift count out of range in a constant expression");
            }
            if (b->op() == BinOp::Shl) *out = static_cast<long long>(ul << r);
            else *out = uns ? static_cast<long long>(ul >> r) : (l >> r);
            return true;
        case BinOp::BitAnd: *out = l & r; return true;
        case BinOp::BitOr:  *out = l | r; return true;
        case BinOp::BitXor: *out = l ^ r; return true;
        case BinOp::Eq: *out = (l == r); return true;
        case BinOp::Ne: *out = (l != r); return true;
        case BinOp::Lt: *out = uns ? (ul <  ur) : (l <  r); return true;
        case BinOp::Le: *out = uns ? (ul <= ur) : (l <= r); return true;
        case BinOp::Gt: *out = uns ? (ul >  ur) : (l >  r); return true;
        case BinOp::Ge: *out = uns ? (ul >= ur) : (l >= r); return true;
        case BinOp::LAnd: *out = (l && r); return true;
        case BinOp::LOr:  *out = (l || r); return true;
        }
        return false;
    }

    return false;
}

long long Parser::narrowTo(long long v, const Type *t) const {
    int bits = t->size(target_) * 8;
    if (bits >= 64) return v;
    unsigned long long mask = (1ULL << bits) - 1;
    unsigned long long kept = static_cast<unsigned long long>(v) & mask;
    if (t->isSigned(target_) && (kept & (1ULL << (bits - 1)))) kept |= ~mask;
    return static_cast<long long>(kept);
}

bool Parser::foldQuietly(const Expr &e, long long *out) const {
    const bool was = foldQuiet_;
    foldQuiet_ = true;
    const bool ok = fold(e, out, 0);
    foldQuiet_ = was;
    return ok;
}

// **The three warnings of 1.25** (the full-scale audit's C21, the mending plan's WP2.12). Each is said as the other
// warnings are, `file:line:col: warning: ...` with the line and a caret; the build goes on and the code is the same.

// A call that does not come back: the C library's and Windows's that end the program or jump away. A function of the
// program's own that never returns is not known here, and a call of it ends no path.
static bool neverReturns(const Expr &e) {
    if (const Cast *c = dynamic_cast<const Cast *>(&e)) return neverReturns(c->value());
    if (const Comma *c = dynamic_cast<const Comma *>(&e)) return neverReturns(c->left()) || neverReturns(c->right());
    const Call *call = dynamic_cast<const Call *>(&e);
    if (call == nullptr || call->callee() != nullptr) return false;
    static const char *const kNoReturn[] = { "exit", "_exit", "_Exit", "abort", "quick_exit", "longjmp", "_longjmp",
                                             "siglongjmp", "ExitProcess", "ExitThread", "FatalExit", "FatalAppExitA",
                                             "FatalAppExitW" };
    for (const char *n : kNoReturn)
        if (call->name() == n) return true;
    return false;
}

// Whether control can come out of the end of s, entered when `in` says it can be. A label a goto names and a case of
// a switch that is entered can be reached whatever came before them; a loop's condition that is a constant decides
// whether it ends. It says "can" when it does not know - an unknown condition goes both ways.
bool Parser::reachesEnd(const Stmt &s, bool in, FlowState &st) const {
    if (dynamic_cast<const Return *>(&s) || dynamic_cast<const Goto *>(&s)) return false;
    if (const Block *b = dynamic_cast<const Block *>(&s)) {
        bool at = in;
        for (const StmtPtr &x : b->body()) at = reachesEnd(*x, at, st);
        return at;
    }
    if (const ExprStmt *e = dynamic_cast<const ExprStmt *>(&s)) return in && !neverReturns(e->expr());
    if (const Label *l = dynamic_cast<const Label *>(&s))
        return reachesEnd(l->body(), in || st.gotoTargets.count(l->name()) != 0, st);
    if (const Case *c = dynamic_cast<const Case *>(&s)) {
        bool entered = in;
        for (std::size_t k = st.frames.size(); k-- > 0;)
            if (!st.frames[k].isLoop) { entered = entered || st.frames[k].entered; break; }
        return reachesEnd(c->body(), entered, st);
    }
    if (dynamic_cast<const Break *>(&s)) {
        if (in && !st.frames.empty()) st.frames.back().broke = true;
        return false;
    }
    if (dynamic_cast<const Continue *>(&s)) {
        if (in)
            for (std::size_t k = st.frames.size(); k-- > 0;)
                if (st.frames[k].isLoop) { st.frames[k].continued = true; break; }
        return false;
    }
    // what a condition may be: true, false, or either when it is not a constant
    auto mayBe = [this](const Expr *cond, bool *maybeTrue, bool *maybeFalse) {
        long long v;
        if (cond == nullptr) { *maybeTrue = true; *maybeFalse = false; return; }    // for (;;)
        if (foldQuietly(*cond, &v)) { *maybeTrue = v != 0; *maybeFalse = v == 0; return; }
        *maybeTrue = *maybeFalse = true;
    };
    bool t, f;
    if (const If *i = dynamic_cast<const If *>(&s)) {
        mayBe(&i->cond(), &t, &f);
        const bool thenEnd = reachesEnd(i->thenArm(), in && t, st);
        const bool elseEnd = i->elseArm() ? reachesEnd(*i->elseArm(), in && f, st) : (in && f);
        return thenEnd || elseEnd;
    }
    if (const While *w = dynamic_cast<const While *>(&s)) {
        mayBe(&w->cond(), &t, &f);
        st.frames.push_back(FlowFrame{ true, in, false, false });
        const bool bodyEnd = reachesEnd(w->body(), in && t, st);
        const FlowFrame fr = st.frames.back();
        st.frames.pop_back();
        return ((in || bodyEnd || fr.continued) && f) || fr.broke;
    }
    if (const For *o = dynamic_cast<const For *>(&s)) {
        const bool start = o->init() ? reachesEnd(*o->init(), in, st) : in;
        mayBe(o->cond(), &t, &f);
        st.frames.push_back(FlowFrame{ true, start, false, false });
        const bool bodyEnd = reachesEnd(o->body(), start && t, st);
        const FlowFrame fr = st.frames.back();
        st.frames.pop_back();
        return ((start || bodyEnd || fr.continued) && f) || fr.broke;
    }
    if (const DoWhile *d = dynamic_cast<const DoWhile *>(&s)) {
        mayBe(&d->cond(), &t, &f);
        st.frames.push_back(FlowFrame{ true, in, false, false });
        const bool bodyEnd = reachesEnd(d->body(), in, st);
        const FlowFrame fr = st.frames.back();
        st.frames.pop_back();
        return ((bodyEnd || fr.continued) && f) || fr.broke;
    }
    if (const Switch *w = dynamic_cast<const Switch *>(&s)) {
        st.frames.push_back(FlowFrame{ false, in, false, false });
        const bool bodyEnd = reachesEnd(w->body(), false, st);     // the body is entered at its cases alone
        const FlowFrame fr = st.frames.back();
        st.frames.pop_back();
        return bodyEnd || fr.broke || (in && w->defaultCase() == nullptr);
    }
    return in;      // an asm statement
}

void Parser::warnFallingOffEnd(const Stmt &body, const std::string &name, const Type *returns) {
    if (returns->isVoid()) return;
    const Block *b = dynamic_cast<const Block *>(&body);
    if (b == nullptr) return;
    FlowState st;
    for (const LabelDef &g : gotos_) st.gotoTargets.insert(g.name);
    if (!reachesEnd(*b, true, st)) return;
    src_.warn(b->endPos(), "control can reach the end of '" + name + "', which returns '" + returns->describe() +
                           "', with no 'return' - its caller then gets a value C90 leaves undefined (c90's code "
                           "returns 0)");
}

void Parser::warnAssignmentAsCondition(const Expr &cond, std::size_t from, std::size_t to) {
    if (dynamic_cast<const Assign *>(&cond) == nullptr) return;     // `a += b` is an Assign too, told apart below
    // the condition's own operator is the first assignment operator outside parentheses and brackets: assignment
    // groups to the right, so `a = b = 2` is a = (b = 2). The whole condition in a second pair of parentheses -
    // `if ((a = b))` - has none there, which says the assignment is meant.
    static const char *const kAssignOps[] = { "=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=" };
    int depth = 0;
    for (std::size_t k = from; k < to && k < tokens_.size(); k++) {
        const Token &t = tokens_[k];
        if (t.kind != TokenKind::Punct) continue;
        if (t.is("(") || t.is("[")) { depth++; continue; }
        if (t.is(")") || t.is("]")) { depth--; continue; }
        if (depth != 0) continue;
        bool isAssign = false;
        for (const char *op : kAssignOps) if (t.is(op)) { isAssign = true; break; }
        if (!isAssign) continue;
        if (t.is("="))
            src_.warn(t.pos, "'=' assigns, and the condition tests the value assigned - if a comparison was meant, "
                             "write '=='; if the assignment is meant, put it in parentheses of its own: if ((a = b))");
        return;
    }
}

void Parser::warnInitialiserRange(const Expr &value, const Type *to, std::size_t pos) {
    const Type *from = value.type();
    if (from == nullptr || !to->isInteger() || !from->isInteger()) return;
    const int bits = to->size(target_) * 8;
    if (bits >= 64) return;
    long long v;
    if (!foldQuietly(value, &v)) return;
    v = narrowTo(v, from);                  // the constant as its own type holds it: ~0u is 4294967295
    const bool unsigned64 = !from->isSigned(target_) && from->size(target_) * 8 >= 64;
    const unsigned long long top = (1ULL << bits) - 1;
    // out of range for both signednesses of the width: `char c = 255;` and `unsigned char u = -1;` keep their bits
    const bool out = unsigned64 ? static_cast<unsigned long long>(v) > top
                                : (v < -static_cast<long long>(1ULL << (bits - 1)) || v > static_cast<long long>(top));
    if (!out) return;
    const std::string written = unsigned64 ? std::to_string(static_cast<unsigned long long>(v)) : std::to_string(v);
    const std::string range = to->isSigned(target_)
        ? std::to_string(-static_cast<long long>(1ULL << (bits - 1))) + " to " + std::to_string((1LL << (bits - 1)) - 1)
        : "0 to " + std::to_string(top);
    src_.warn(pos, "the constant " + written + " does not fit in '" + to->describe() + "', which holds " + range +
                   " - it is stored as " + std::to_string(narrowTo(v, to)));
}

StmtPtr Parser::switchStatement() {
    std::size_t pos = peek().pos;
    expect("switch");
    expect("(");
    ExprPtr cond = decay(expr());
    if (!cond->type()->isInteger())
        src_.fail(pos, "a switch needs an integer, not '" +
                       cond->type()->describe() + "'");
    const Type *governing = promote(cond->type());
    cond = convert(std::move(cond), governing);
    expect(")");

    switches_.push_back(SwitchCtx{ {}, nullptr, governing });
    switchDepth_++;
    StmtPtr body = statement();
    switchDepth_--;

    SwitchCtx ctx = std::move(switches_.back());
    switches_.pop_back();
    return StmtPtr(new Switch(std::move(cond), std::move(body),
                              std::move(ctx.cases), ctx.deflt));
}

Parser::PendingLabel Parser::caseLabel(const std::vector<PendingLabel> &run) {
    std::size_t pos = peek().pos;
    bool isDefault = consume("default");
    if (!isDefault) expect("case");

    if (switches_.empty())
        src_.fail(pos, isDefault ? "'default' is not inside a switch"
                                 : "'case' is not inside a switch");

    long long value = 0;
    if (isDefault) {
        if (switches_.back().deflt)
            src_.fail(pos, "a switch has only one 'default'");
        for (const PendingLabel &l : run)
            if (l.isCase && l.isDefault)
                src_.fail(pos, "a switch has only one 'default'");
    } else {
        value = narrowTo(constantExpression("a case value"),
                         switches_.back().governing);
        for (const Case *c : switches_.back().cases)
            if (c->value() == value)
                src_.fail(pos, "duplicate case value " + std::to_string(value));
        for (const PendingLabel &l : run)
            if (l.isCase && !l.isDefault && l.value == value)
                src_.fail(pos, "duplicate case value " + std::to_string(value));
    }
    expect(":");

    if (atDeclarationStart())
        src_.fail(peek().pos, "a label cannot be followed by a declaration - "
                              "put it in a block");
    if (peek().is("}"))
        src_.fail(peek().pos, "a label must be followed by a statement");

    PendingLabel l;
    l.isCase = true;
    l.isDefault = isDefault;
    l.value = value;
    l.pos = pos;
    return l;
}

Parser::PendingLabel Parser::gotoLabel() {
    std::size_t pos = peek().pos;
    std::string name = expectIdent("a label");
    expect(":");

    for (const LabelDef &l : labels_)
        if (l.name == name)
            src_.fail(pos, "label '" + name + "' is defined twice in this function");
    labels_.push_back(LabelDef{ name, pos });

    if (atDeclarationStart())
        src_.fail(peek().pos, "a label cannot be followed by a declaration - "
                              "put it in a block");
    if (peek().is("}"))
        src_.fail(peek().pos, "a label must be followed by a statement");

    PendingLabel l;
    l.name = std::move(name);
    l.pos = pos;
    return l;
}

void Parser::resolveGotos() {
    for (const LabelDef &g : gotos_) {
        bool found = false;
        for (const LabelDef &l : labels_)
            if (l.name == g.name) { found = true; break; }
        if (!found)
            src_.fail(g.pos, "no label '" + g.name + "' in this function");
    }
    labels_.clear();
    gotos_.clear();
}

StmtPtr Parser::block() {
    std::size_t pos = peek().pos;
    Nesting nest(this, pos, "block");
    expect("{");
    enterScope();
    tagStarts_.push_back(blockTags_.size());
    bool isBody = atFunctionBody_;
    atFunctionBody_ = false;
    int scope = isBody ? 0 : enterBlock();
    std::vector<StmtPtr> body;
    if (isBody) { body.swap(bodyPrologue_); bodyPrologue_.clear(); }   // an old-style definition's conversions
    while (!peek().is("}")) {
        if (peek().kind == TokenKind::End)
            src_.fail(peek().pos, "unclosed '{'");
        body.push_back(atDeclarationStart() ? declaration() : statement());
    }
    const std::size_t endPos = peek().pos;
    expect("}");
    if (!isBody) leaveBlock();
    blockTags_.resize(tagStarts_.back());
    tagStarts_.pop_back();
    leaveScope();
    Block *b = new Block(std::move(body));
    b->setScope(scope);
    b->setEndPos(endPos);

    b->setPos(pos);
    return StmtPtr(b);
}

StmtPtr Parser::statement() {
    std::size_t pos = peek().pos;
    Nesting nest(this, pos, "statement");
    FreshChain fresh(this);

    // the labels before the statement, read in a loop (see PendingLabel)
    std::vector<PendingLabel> run;
    for (;;) {
        if (peek().is("case") || peek().is("default")) run.push_back(caseLabel(run));
        else if (peek().kind == TokenKind::Ident && peekAt(1).is(":")) run.push_back(gotoLabel());
        else break;
        if (run.size() > static_cast<std::size_t>(kMaxChain))
            src_.fail(run.back().pos, "this statement has more than " + std::to_string(kMaxChain) + " labels before "
                                      "it, and the compiler, which follows them down one inside another, stops here "
                                      "rather than run out of stack");
    }

    const std::size_t bodyPos = peek().pos;
    StmtPtr s = statementBody();
    if (s) s->setPos(bodyPos);
    for (std::size_t i = run.size(); i-- > 0;) {
        PendingLabel &l = run[i];
        if (l.isCase) {
            Case *node = new Case(l.value, l.isDefault, caseIds_++, std::move(s));
            s.reset(node);
            SwitchCtx &sw = switches_.back();
            if (l.isDefault) sw.deflt = node;
            else sw.cases.push_back(node);
        } else {
            s.reset(new Label(std::move(l.name), std::move(s)));
        }
        s->setPos(l.pos);
    }
    return s;
}

// **TI's asm statement** (1.12): `asm("text");` - and `__asm`, `__asm__` - whose string, adjacent strings joined, is a
// line of the assembly where it stands, as cl6x writes it. Only `asm` followed by `(` and a string is one, and not
// where the program has a function or an object of that name of its own: `asm` is no keyword of C90's.
bool Parser::asmHere() const {
    const Token &t = peek();
    if (t.kind != TokenKind::Ident || (t.text != "asm" && t.text != "__asm" && t.text != "__asm__")) return false;
    if (!peekAt(1).is("(") || peekAt(2).kind != TokenKind::Str) return false;
    return t.text != "asm" || (findFunction(t.text) == nullptr && findLocal(t.text) == nullptr &&
                               findGlobal(t.text) == nullptr);
}

std::string Parser::asmStatement() {
    const std::size_t pos = peek().pos;
    const std::string word = peek().text;
    if (!ti_)
        src_.fail(pos, "'" + word + "(\"...\")' is the asm statement of TI's C6000 compiler, and GRIDE's compilers "
                       "take it for the C6747 (-arch tms6747) alone - write this in an assembly file of the project");
    at_ += 2;
    std::string text;
    while (peek().kind == TokenKind::Str) {
        if (peek().wide) src_.fail(peek().pos, "the text of an asm statement is a narrow string, not a wide one");
        text += peek().text;
        at_++;
    }
    expect(")");
    expect(";");
    if (text.find('\0') != std::string::npos) src_.fail(pos, "the text of an asm statement holds a character 0");
    return text;
}

StmtPtr Parser::statementBody() {
    if (asmHere()) {
        bodyHasAsm_ = true;
        return StmtPtr(new AsmStmt(asmStatement()));
    }
    if (consume("return")) {
        std::size_t pos = peek().pos;
        if (consume(";")) {
            if (!returnType_->isVoid())
                src_.fail(pos, "this function returns '" + returnType_->describe() +
                               "', so 'return' needs a value - a bare 'return' is "
                               "only for a function returning 'void'");
            return StmtPtr(new Return(nullptr));
        }
        ExprPtr value = decay(expr());
        checkAssignable(*value, returnType_, pos, "this function's return type");
        value = convert(std::move(value), returnType_);
        expect(";");
        return StmtPtr(new Return(std::move(value)));
    }
    if (consume("if")) {
        expect("(");
        const std::size_t from = at_;
        ExprPtr cond = decay(expr());
        warnAssignmentAsCondition(*cond, from, at_);
        expect(")");
        StmtPtr thenArm = statement();
        StmtPtr elseArm;
        if (consume("else")) elseArm = statement();
        return StmtPtr(new If(std::move(cond), std::move(thenArm), std::move(elseArm)));
    }
    if (consume("while")) {
        expect("(");
        const std::size_t from = at_;
        ExprPtr cond = decay(expr());
        warnAssignmentAsCondition(*cond, from, at_);
        expect(")");
        loopDepth_++;
        StmtPtr body = statement();
        loopDepth_--;
        return StmtPtr(new While(std::move(cond), std::move(body)));
    }

    if (peek().is("for")) return forStatement();

    if (consume("do")) {
        loopDepth_++;
        StmtPtr body = statement();
        loopDepth_--;
        expect("while");
        expect("(");
        const std::size_t from = at_;
        ExprPtr cond = decay(expr());
        warnAssignmentAsCondition(*cond, from, at_);
        expect(")");
        expect(";");
        return StmtPtr(new DoWhile(std::move(body), std::move(cond)));
    }

    if (peek().is("switch")) return switchStatement();
    if (consume("goto")) {
        std::size_t pos = peek().pos;
        std::string name = expectIdent("a label to jump to");
        expect(";");
        gotos_.push_back(LabelDef{ name, pos });
        return StmtPtr(new Goto(std::move(name)));
    }

    if (consume("break")) {
        if (loopDepth_ == 0 && switchDepth_ == 0)
            src_.fail(peek().pos, "'break' is not inside a loop or a switch");
        expect(";");
        return StmtPtr(new Break());
    }

    if (consume("continue")) {
        if (loopDepth_ == 0)
            src_.fail(peek().pos, "'continue' is not inside a loop");
        expect(";");
        return StmtPtr(new Continue());
    }
    if (peek().is("{")) return block();
    if (consume(";")) return StmtPtr(new Block({}));

    ExprPtr e = expr();
    expect(";");
    return StmtPtr(new ExprStmt(std::move(e)));
}

// The scope a file-scope declaration starts in - no locals, one block, a frame of nothing - where a
// function declarator's parameters are declared.
void Parser::freshFileScope() {
    locals_.clear();
    fnVars_.clear();
    scopeStarts_.clear();
    blocks_.clear();
    blockStack_.clear();
    blocks_.push_back(0);
    blockStack_.push_back(0);
    blockTags_.clear();
    tagStarts_.clear();
    enterScope();
    frameSize_ = 0;
}

// A function declarator met in a file-scope declaration list - `int x, f(int), *g(void);`, or a name
// whose type is a function typedef - declared, never defined, from its parameter types alone, as a
// block's are (blockFunctionDeclaration). False, with nothing read, for an object's declarator.
bool Parser::listedFunction(const Declared &d) {
    if (d.type->isFunction() && d.paramsAt == 0 && !peek().is("(")) {
        std::vector<const Type *> ps(d.type->params());
        declareFunction(d.name, d.type->returns(), ps, d.type->isVariadicFn(), false, d.pos, !d.type->isUnprototyped());
        return true;
    }
    if (!peek().is("(") && d.paramsAt == 0) return false;
    std::size_t resumeAt = 0;
    if (d.paramsAt != 0) {
        resumeAt = at_;
        at_ = d.paramsAt;
    }
    std::vector<const Type *> params;
    bool variadic = false;
    parameterTypes(params, variadic);
    if (resumeAt != 0) at_ = resumeAt;
    externalFns_.insert(d.name);
    declareFunction(d.name, d.type, params, variadic, false, d.pos, !listWasEmpty_);
    return true;
}

// A file-scope declaration list from d to its ';': objects, and function declarators among them.
void Parser::fileScopeList(Program &program, Declared d, const Type *base, StorageClass sc,
                           const Qualifiers &quals, int baseEnum) {
    for (;;) {
        if (listedFunction(d)) {
            if (peek().is("{"))
                src_.fail(peek().pos, "'" + d.name + "' has a body inside a declaration list - a "
                                      "function definition stands on its own");
            if (!consume(",")) break;
            d = declarator(base);
            continue;
        }
        if (d.type->isVoid()) src_.fail(d.pos, "'" + d.name + "' cannot have type void");

        std::vector<GlobalPiece> pieces;
        bool hasInit = false;
        // **In scope in its own initialiser** (1.17, 6.1.2.1): `struct node head = { &head, 1 };` - a name met for the
        // first time is known, not yet emitted, before its initialiser is read; the declaration then completes it as
        // it would an earlier `extern`.
        if (peek().is("=") && findGlobal(d.name) == nullptr && !(d.type->isArray() && d.type->length() < 0)) {
            globalIndex_[d.name] = globals_.size();
            globals_.push_back(GlobalSym{ d.name, d.type, d.objectIsConst(quals.isConst), false, false });
        }
        if (consume("=")) {
            Init in = parseInitialiser();
            if (d.type->isArray() && d.type->length() < 0)
                d.type = types_.arrayOf(d.type->pointee(),
                                        inferredLength(in, d.type->pointee(), d.pos));
            flattenInit(d.type, in, 0, pieces);
            hasInit = true;
        } else if (d.type->isArray() && d.type->length() < 0 &&
                   sc != StorageExtern) {
            src_.fail(d.pos, "'" + d.name + "' has no length and no initialiser "
                             "to take one from");
        }

        if (GlobalSym *prev = findGlobalToUpdate(d.name)) {
            const Type *both = composite(prev->type, d.type);
            if (both == nullptr)
                src_.fail(d.pos, "'" + d.name + "' was already declared as '" +
                                 prev->type->describe() + "', not '" +
                                 d.type->describe() + "'");

            prev->type = both;
            d.type = both;
            if (hasInit && prev->hasInit)
                src_.fail(d.pos, "'" + d.name + "' is given an initialiser twice");
            if (hasInit) prev->hasInit = true;

            if (sc != StorageExtern) {
                if (!prev->emitted) {
                    prev->emitted = true;
                    program.globals.push_back(Global{ d.name, d.type, pieces,
                                                      hasInit, sc == StorageStatic,
                                                      prev->isConst });
                    program.globals.back().enumType = enumOf(d.type, base, baseEnum);
                } else {
                    for (Global &g : program.globals)
                        if (g.name == d.name) {
                            g.type = both;
                            if (hasInit) { g.init = pieces; g.hasInit = true; }
                            break;
                        }
                }
            }
            if (!consume(",")) break;
            d = declarator(base);
            continue;
        }

        globalIndex_[d.name] = globals_.size();
        bool objectIsConst = d.objectIsConst(quals.isConst);
        globals_.push_back(GlobalSym{ d.name, d.type, objectIsConst,
                                      sc != StorageExtern, hasInit });
        if (sc != StorageExtern)
            program.globals.push_back(Global{ d.name, d.type, std::move(pieces),
                                              hasInit, sc == StorageStatic,
                                              objectIsConst });
        if (sc != StorageExtern) program.globals.back().enumType = enumOf(d.type, base, baseEnum);
        if (!consume(",")) break;
        d = declarator(base);
    }
    expect(";");
}

void Parser::topLevel(Program &program) {
    // File scope, so a typedef here is judged against the whole file. The stack is cleared HERE
    // rather than beside scopeStarts_.clear() below, because the typedef branch returns before
    // reaching it - and a mark left by the previous function would then let a file-scope duplicate through silently.
    typedefStarts_.clear();
    // A ';' on its own at file scope (1.26) - what an empty macro leaves of `INIT(T, v, { 0.0 });` - is passed over,
    // as TI's cl6x (8.2.2, 8.3.13, 8.5.0), Microsoft's cl and gcc pass it over; it was "expected a type"
    if (consume(";")) return;
    if (asmHere()) {                        // TI's asm statement at file scope (1.12)
        program.fileAsm.push_back(asmStatement());
        return;
    }
    StorageClass sc;
    Qualifiers quals;
    std::size_t scPos = peek().pos;
    interruptSpec_ = 0;
    interruptAllowed_ = true;
    cregisterSpec_ = false;
    cregisterAllowed_ = true;
    sawInline_ = false;
    inlineAllowed_ = true;
    implicitIntAllowed_ = true;
    const Type *base = specifiers(&sc, &quals);
    const bool implicitInt = lastImplicitInt_;
    implicitIntAllowed_ = false;
    inlineAllowed_ = false;
    const bool isInline = sawInline_;
    if (isInline) inlineOnFunctionOnly(base, sc);
    interruptAllowed_ = false;
    cregisterAllowed_ = false;
    const bool creg = cregisterSpec_;
    const int baseEnum = lastEnum_;
    // `void interrupt isr(void)`: TI takes the word between the type and the name as well
    if (peek().kind == TokenKind::Ident && interruptWord(peek().text) != 0 && peekAt(1).kind == TokenKind::Ident) {
        interruptSpec_ = interruptWord(peek().text);
        at_++;
    }
    const int isr = interruptSpec_;
    static const char *const kIsrOnly = "'interrupt' is for a function at file scope that returns void and takes "
                                        "nothing - an interrupt service routine - and this is not one";

    if (peek().is(";")) { at_++; return; }

    if (sc == StorageRegister)
        src_.fail(scPos, "'register' is a storage class for a local or a "
                         "parameter, and this is file scope");
    if (isr != 0 && sc == StorageTypedef) src_.fail(scPos, kIsrOnly);
    if (sc == StorageAuto)
        src_.fail(scPos, "'auto' is a storage class for a local, and this is "
                         "file scope - every object here has static duration");

    if (sc == StorageTypedef) {
        do {
            Declared td = declarator(base);
            typedefFunctionSuffix(td);
            defineTypedef(td);
            typedefEnums_[td.name] = enumOf(td.type, base, baseEnum);
        } while (consume(","));
        expect(";");
        return;
    }

    freshFileScope();
    Declared d = declarator(base);

    if (creg) {
        // extern __cregister volatile unsigned int CSR, IER; - each name a control register, and no object made
        if (std::strcmp(target_.name(), "tms6747") != 0)
            src_.fail(scPos, "'__cregister' names a control register of the TMS320C6000, and this code is for another machine");
        if (sc == StorageTypedef || sc == StorageStatic || isr != 0)
            src_.fail(scPos, "a control register is declared 'extern __cregister volatile unsigned int NAME;' and no other way");
        for (;;) {
            if (d.type->isFunction() || d.paramsAt != 0 || peek().is("("))
                src_.fail(d.pos, "'__cregister' is for a control register, and '" + d.name + "' is a function");
            if (!cregisterName(d.name))
                src_.fail(d.pos, "'" + d.name + "' is no control register of the C6747 - they are AMR, CSR, IER, IFR, ISR, ICR, ISTP, IRP, "
                                 "NRP, TSCL, TSCH, ILC, RILC, REP, DNUM, SSR, GPLYA, GPLYB, GFPGFR, TSR, ITSR, NTSR, ECR, EFR, IERR, PCE1, "
                                 "FADCR, FAUCR and FMCR");
            if (!(d.type->isPointer() || (d.type->isInteger() && d.type->size(target_) == 4)))
                src_.fail(d.pos, "a control register is 32 bits: declare '" + d.name + "' unsigned int");
            if (peek().is("=")) src_.fail(peek().pos, "a control register is not given a value where it is declared - assign to it in a function");
            cregisters_.insert(d.name);
            if (!consume(",")) break;
            d = declarator(base);
        }
        expect(";");
        return;
    }
    if (isr != 0 && ((d.type->isFunction() && d.paramsAt == 0 && !peek().is("(")) || (!peek().is("(") && d.paramsAt == 0)))
        src_.fail(d.pos, kIsrOnly);
    if (d.type->isFunction() && d.paramsAt == 0 && !peek().is("(")) {
        std::vector<const Type *> ps(d.type->params());
        externalFns_.insert(d.name);
        declareFunction(d.name, d.type->returns(), ps,
                        d.type->isVariadicFn(), false, d.pos, !d.type->isUnprototyped());
        if (peek().is("{"))
            src_.fail(d.pos, "'" + d.name + "' cannot be *defined* through a "
                             "typedef - the body has no names for the "
                             "parameters; write the parameter list out");
        if (consume(",")) {
            fileScopeList(program, declarator(base), base, sc, quals, baseEnum);
            return;
        }
        expect(";");
        return;
    }

    if (!peek().is("(") && d.paramsAt == 0) {
        fileScopeList(program, d, base, sc, quals, baseEnum);
        return;
    }

    std::size_t resumeAt = 0;
    if (d.paramsAt != 0) {
        resumeAt = at_;
        at_ = d.paramsAt;
    }

    expect("(");
    std::vector<const Type *> params;
    std::vector<Param> paramSlots;
    bool variadic = false;
    std::size_t unnamedParam = 0;
    bool sawUnnamed = false;
    bool emptyList = false;
    // **An old-style definition** (1.13, 6.7.1): `int add(a, b) int a; int b; { ... }` - a list of names, their
    // types declared after it (int where not), as TI's and the board makers' older sources are written.
    std::vector<std::pair<std::string, std::size_t> > oldNames;

    if (consume(")")) {
        emptyList = true;
    } else if (peek().kind == TokenKind::Ident && !atTypeName() && (peekAt(1).is(",") || peekAt(1).is(")"))) {
        for (;;) {
            oldNames.push_back(std::make_pair(peek().text, peek().pos));
            at_++;
            if (consume(")")) break;
            expect(",");
        }
    } else {
        if (peek().is("void") && peekAt(1).is(")")) {
            at_ += 2;
        } else {
            for (;;) {
                if (consume("...")) { variadic = true; expect(")"); break; }
                std::size_t pscPos = peek().pos;
                StorageClass psc;
                Qualifiers pquals;
                const Type *pt = specifiers(&psc, &pquals);
                const int paramEnum = lastEnum_;
                if (psc != StorageNone && psc != StorageRegister)
                    src_.fail(pscPos, "'register' is the only storage class a "
                                      "parameter may have");
                Declared pd = declarator(pt, true);
                functionParameter(pd);
                if (pd.type->isArray())
                    pd.type = types_.pointerTo(pd.type->pointee());
                int off;
                if (pd.name.empty()) {
                    if (pd.type->isVoid())
                        src_.fail(pd.pos, "'void' is only a parameter list on its own");
                    unnamedParam = pd.pos;
                    sawUnnamed = true;
                    off = 0;
                } else {
                    inParams_ = true;
                    off = declare(pd.name, pd.type, pd.pos);
                    inParams_ = false;
                    fnVars_.back().enumType = enumOf(pd.type, pt, paramEnum);
                    locals_.back().isConst = pd.objectIsConst(pquals.isConst);
                    locals_.back().isRegister = (psc == StorageRegister);
                }
                params.push_back(pd.type);
                paramSlots.push_back(Param{ pd.type, off });
                if (consume(")")) break;
                expect(",");
            }
        }
    }
    if (resumeAt != 0) at_ = resumeAt;
    if (!oldNames.empty()) {
        if (peek().is(";") || peek().is(","))
            src_.fail(oldNames[0].second, "a list of parameter names is a definition's - a declaration gives their "
                                          "types, or leaves the list empty: '" + d.name + "()'");
        oldStyleParameters(oldNames, params, paramSlots);
    }

    if (peek().is("(") || peek().is("[")) {
        bool fn = peek().is("(");
        src_.fail(peek().pos,
                  std::string("a function cannot return ") +
                  (fn ? "a function" : "an array") +
                  " - it may return a pointer to one, written '" +
                  (fn ? "int (*f(void))(void)" : "int (*f(void))[3]") + "'");
    }

    if (isr != 0) {
        if (!d.type->isVoid())
            src_.fail(d.pos, "an interrupt service routine returns nothing: '" + d.name + "' must be void");
        if (!params.empty() || variadic)
            src_.fail(d.pos, "an interrupt service routine takes no arguments: write '" + d.name + "(void)'");
        std::map<std::string, int>::const_iterator was = interruptFns_.find(d.name);
        if (was != interruptFns_.end() && was->second != isr)
            src_.fail(d.pos, "'" + d.name + "' is declared both an interrupt service routine and the NMI's");
        interruptFns_[d.name] = isr;
    }
    if (!isInline || sc == StorageExtern) externalFns_.insert(d.name);
    if (consume(";")) {
        declareFunction(d.name, d.type, params, variadic, false, d.pos, !emptyList);
        return;
    }
    // **A prototype a declaration list goes on from**: `double cbrt(double), hypot(double, double);`.
    // C90 6.5 lets one declaration carry any number of declarators, functions among them; only a
    // definition stands alone. The names this one gave its parameters leave with its scope.
    if (consume(",")) {
        declareFunction(d.name, d.type, params, variadic, false, d.pos, !emptyList);
        freshFileScope();
        fileScopeList(program, declarator(base), base, sc, quals, baseEnum);
        return;
    }
    if (sawUnnamed)
        src_.fail(unnamedParam, "a parameter of a definition needs a name - "
                                "a prototype may leave it out, a body cannot");

    declareFunction(d.name, d.type, params, variadic, true, d.pos, oldNames.empty());
    returnType_ = d.type;
    functionName_ = d.name;
    staticSymbols_.clear();

    int sretSlot = 0;
    if (d.type->isStructOrUnion() && returnsIndirectly(d.type)) {
        frameSize_ += 8;
        frameSize_ = alignTo(frameSize_, 8);
        sretSlot = frameSize_;
    }

    int regSaveSlot = 0;
    if (variadic) {
        frameSize_ = alignTo(frameSize_, 16);
        frameSize_ += 176;
        regSaveSlot = frameSize_;
    }
    variadicBody_ = variadic;

    atFunctionBody_ = true;
    bodyCallsAlloca_ = false;
    bodyHasAsm_ = false;
    const std::size_t bodyFrom = at_;
    StmtPtr body = block();
    const bool touches = touchesVolatile(bodyFrom, at_);
    // 1.25 (C21): control reaching the end of a function that returns a value. Not main, whose end returns 0 (C99,
    // and what c90 writes for every function), nor a function of C90's implicit int, which old code writes for one
    // that returns nothing - TI's cl6x and gcc say nothing of either.
    if (!implicitInt && d.name != "main") warnFallingOffEnd(*body, d.name, d.type);
    resolveGotos();
    variadicBody_ = false;

    int frame = alignTo(frameSize_, 16);
    // **An inline definition is this file's own** (1.17, C99 6.7.4/7): `inline int twice(int x) {...}` in a header,
    // every declaration of it in the file inline and none extern, provides no external definition - 1.15 made it an
    // ordinary external function, and two files including the header failed to link ("already defined"; Fable 5.2's
    // review of 2026-12-15). Each file's calls take its own copy, as cl's COMDAT and cpp11's give one function in all.
    const bool fileOwn = sc == StorageStatic || (isInline && externalFns_.count(d.name) == 0);
    program.functions.push_back(Function(d.name, d.type, std::move(paramSlots),
                                         std::move(body), frame,
                                         fileOwn, sretSlot,
                                         variadic, regSaveSlot, d.pos,
                                         std::move(fnVars_)));
    program.functions.back().setBlocks(std::move(blocks_));
    program.functions.back().setTouchesVolatile(touches);
    program.functions.back().setCallsAlloca(bodyCallsAlloca_);
    program.functions.back().setHasAsm(bodyHasAsm_);
    {
        // declared so here, on a prototype before, or by #pragma INTERRUPT
        std::map<std::string, int>::const_iterator k = interruptFns_.find(d.name);
        if (k != interruptFns_.end()) {
            if (!d.type->isVoid() || !program.functions.back().params().empty() || variadic)
                src_.fail(d.pos, "'" + d.name + "' was declared an interrupt service routine, which returns nothing and "
                                 "takes no arguments");
            program.functions.back().setInterrupt(k->second);
        }
    }
}

// **What may be volatile, by the tokens**, since the types do not say: a declaration - the tokens between two of
// `;`, `{` and `}` - that writes `volatile` gives all its names, and so does every declaration inside the braces it
// opens and the one that follows their close (`typedef volatile struct { int ctl; } Regs;` gives ctl and Regs). It
// says too much, never too little: a name it gives that is also used for something plain costs that function its
// scheduling, not its correctness.
void Parser::collectVolatileNames() {
    std::vector<bool> region(1, false);
    std::vector<std::size_t> names;
    bool marked = false, afterClose = false;
    // 1.30: what an initialiser names is read, not declared - `volatile Kernel run = kernels[i].run;` gave `kernels`
    // and `i`, and every function with a loop on `i` lost its scheduling (and now its registers) to it. From an `=`
    // outside brackets to the `,` that ends the initialiser the names are passed over.
    bool initialiser = false;
    int depth = 0;
    for (std::size_t k = 0; k < tokens_.size() && tokens_[k].kind != TokenKind::End; k++) {
        const Token &t = tokens_[k];
        if (t.kind == TokenKind::Keyword && t.text == "volatile") { marked = true; continue; }
        if (t.kind == TokenKind::Ident) { if (!initialiser) names.push_back(k); continue; }
        if (t.kind != TokenKind::Punct) continue;
        if (t.is("(") || t.is("[")) { depth++; continue; }
        if (t.is(")") || t.is("]")) { if (depth > 0) depth--; continue; }
        if (t.is("=") && depth == 0) { initialiser = true; continue; }
        if (t.is(",") && depth == 0) { initialiser = false; continue; }
        if (!(t.is(";") || t.is("{") || t.is("}"))) continue;
        initialiser = false;
        depth = 0;
        const bool take = marked || region.back() || afterClose;
        if (take) for (std::size_t n : names) volatileNames_.insert(tokens_[n].text);
        names.clear();
        afterClose = false;
        if (t.is("{")) region.push_back(take);
        else if (t.is("}")) { afterClose = region.back(); if (region.size() > 1) region.pop_back(); }
        marked = false;
    }
}

// Whether tokens [from, to) - a function's body - write `volatile` or name what may be volatile.
bool Parser::touchesVolatile(std::size_t from, std::size_t to) const {
    for (std::size_t k = from; k < to && k < tokens_.size(); k++) {
        const Token &t = tokens_[k];
        if (t.kind == TokenKind::Keyword && t.text == "volatile") return true;
        if (t.kind == TokenKind::Ident && volatileNames_.count(t.text) != 0) return true;
    }
    return false;
}

// **An interrupt function is entered by the hardware, not called** (1.21, C23): its entry saves every register and
// returns through IRP, so a call of it returns to wherever IRP last pointed - the audit's p13.c built and died at
// address 0. TI's cl6x take such a call silently. **On the C6747 only**: for Windows the word makes an ordinary
// function, as the pragma does, and a program that calls one runs (p13.c printed "ticks 2" with 1.19).
void Parser::refuseInterruptCall(const std::string &name, std::size_t pos) const {
    if (std::strcmp(target_.name(), "tms6747") != 0) return;
    if (interruptFns_.count(name) != 0)
        src_.fail(pos, "'" + name + "' is an interrupt function, and an interrupt function is entered by the hardware, "
                       "not called - put what both need in an ordinary function and call that from it");
}

Program Parser::parse() {
    Program program;
    current_ = &program;
    collectVolatileNames();
    // A file of tables alone is a file (1.20, C15 B): `const int table[3] = {1, 2, 3};` compiles to its data, as
    // cl, cl6x and cpp11 compile it - 1.19 said "the file defines no functions". An empty file is a warning only.
    if (peek().kind == TokenKind::End)
        src_.warn(0, "this file declares nothing - C90 6.7 asks for at least one declaration; it compiles "
                              "to an object with nothing in it");
    while (peek().kind != TokenKind::End)
        topLevel(program);
    for (std::size_t k = 0; k < namedCalls_.size(); k++) refuseInterruptCall(namedCalls_[k].first, namedCalls_[k].second);
    program.enums = enumTypes_;
    program.cregisterGets = cregisterGets_;
    program.cregisterSets = cregisterSets_;
    return program;
}
