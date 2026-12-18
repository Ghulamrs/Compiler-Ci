#pragma once

#include "Ast.h"
#include "Lexer.h"
#include "Type.h"

#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

class Source;

class Parser {
public:
    Parser(const Source &src, std::vector<Token> tokens,
           TypeTable &types, const Target &target, int structReturnLimit,
           bool aggregatesByReference = false,
           bool homogeneousFloatAggregates = false)
        : src_(src), tokens_(std::move(tokens)), types_(types), target_(target),
          structReturnLimit_(structReturnLimit),
          aggregatesByReference_(aggregatesByReference),
          homogeneousFloatAggregates_(homogeneousFloatAggregates) {}

    Program parse();
    // Whether the file is compiled for the C6747 (-arch tms6747): TI's asm statement is taken for it alone (1.12).
    void setTi(bool ti) { ti_ = ti; }

private:
    struct Local {
        std::string name;
        int offset;
        const Type *type;
        bool isConst = false;
        std::string staticName;
        bool isRegister = false;
    };

    struct GlobalSym {
        std::string name;
        const Type *type;
        bool isConst = false;
        bool emitted = false;
        bool hasInit = false;
    };

    struct Signature {
        std::string name;
        const Type *returns;
        std::vector<const Type *> params;
        bool variadic;
        bool defined;
        std::size_t pos;
        // C90's implicit declaration (1.12, ISO 9899:1990 6.3.2.2): a call of a name never declared declares it
        // `extern int name();` - no prototype, so any arguments, each default-promoted and none checked
        bool implicit = false;
        // A declaration that gives no parameter information (1.13, 6.5.4.3): `int f();`, or an old-style definition,
        // `int f(a, b) int a; double b; { ... }` - no prototype either, so calls are as an implicit declaration's:
        // each argument default-promoted and none checked. A later prototype is the name's from there on.
        bool unprototyped = false;
    };

    struct Declared {
        std::string name;
        const Type *type;
        std::size_t pos;
        bool sawPointer = false;
        bool pointerConst = false;

        std::size_t paramsAt = 0;
        bool objectIsConst(bool fromSpecifiers) const {
            return sawPointer ? pointerConst : fromSpecifiers;
        }
    };

    enum StorageClass { StorageNone, StorageStatic, StorageExtern, StorageTypedef,
                        StorageRegister, StorageAuto };

    struct Qualifiers {
        bool isConst = false;
        bool isVolatile = false;
    };

    struct TypedefName {
        std::string name;
        const Type *type;
        // The typedefIndex_ entry this one hid, so leaving the block can put it back - or
        // noShadow() when the name was free. C90 6.1.2.1: a typedef declared in a block is a
        // new declaration in that block's scope which hides an outer one, not a collision with it.
        std::size_t shadowed;
    };

    struct EnumConst {
        std::string name;
        long long value;
    };

    const Source &src_;
    std::vector<Token> tokens_;
    // Every name a declaration that says `volatile` gives, and every name inside a struct, union or body such a
    // declaration opens or closes: what a function may reach volatile storage by (Function::touchesVolatile).
    std::set<std::string> volatileNames_;
    void collectVolatileNames();
    bool touchesVolatile(std::size_t from, std::size_t to) const;
    TypeTable &types_;
    const Target &target_;

    int structReturnLimit_;

    bool aggregatesByReference_;

    bool homogeneousFloatAggregates_;
    bool returnsIndirectly(const Type *t) const {
        int size = t->size(target_);

        if (containsX87(t, target_)) return true;
        if (aggregatesByReference_)
            return !(size == 1 || size == 2 || size == 4 || size == 8);
        if (homogeneousFloatAggregates_) {
            Kind elem;
            if (homogeneousFloatCount(t, &elem) > 0) return false;
        }
        return size > structReturnLimit_;
    }
    bool variadicBody_ = false;
    bool bodyCallsAlloca_ = false;   // the function body being parsed calls `_alloca` (Function::callsAlloca)
    bool bodyHasAsm_ = false;        // ... holds an asm statement (Function::hasAsm)
    bool ti_ = false;                // compiled for the C6747 (setTi)
    // **TI's asm statement** (1.12): `asm("text");`, `__asm(...)`, `__asm__(...)`, in a function or at file scope.
    // `asm` is no keyword of C90's, so a program's own function or object of that name is called or used as it is.
    bool asmHere() const;
    std::string asmStatement();

    std::size_t at_ = 0;

    std::vector<Local> locals_;

    std::vector<::Local> fnVars_;
    bool inParams_ = false;
    std::vector<std::size_t> scopeStarts_;
    std::vector<int> blocks_;
    std::vector<int> blockStack_;

    bool atFunctionBody_ = false;
    bool inlineAllowed_ = false;                  // `inline` may be read: a declaration's specifiers (1.17)
    bool sawInline_ = false;                      // and it was
    std::set<std::string> externalFns_;           // functions declared here other than inline alone (1.17)
    std::vector<StmtPtr> bodyPrologue_;   // statements the next function body starts with (1.17: old-style parameters)
    int frameSize_ = 0;
    const Type *returnType_ = nullptr;
    std::string functionName_;
    std::vector<std::string> staticSymbols_;

    std::vector<Signature> functions_;
    std::unordered_map<std::string, std::size_t> functionIndex_;
    std::vector<GlobalSym> globals_;
    std::unordered_map<std::string, std::size_t> globalIndex_;
    std::vector<TypedefName> typedefs_;
    std::unordered_map<std::string, std::size_t> typedefIndex_;
    // Where each open scope's typedefs begin, exactly as scopeStarts_ marks locals_. Without it
    // the table was one flat map: an inner typedef could not hide an outer one, AND a block's
    // typedef stayed visible after the block closed. Both were wrong, and both were this missing vector.
    std::vector<std::size_t> typedefStarts_;
    std::vector<EnumConst> enums_;
    // The enums as types, for the debugger only (Program::enums): by tag, by typedef
    // name, and the one the last specifiers() named, or -1.
    std::vector<EnumType> enumTypes_;
    std::unordered_map<std::string, int> enumTags_, typedefEnums_;
    int lastEnum_ = -1;
    int enumOf(const Type *declared, const Type *base, int baseEnum) const {
        return baseEnum >= 0 && declared == base ? baseEnum : -1;
    }
    std::unordered_map<std::string, std::size_t> enumIndex_;
    int strings_ = 0;
    int loopDepth_ = 0;
    int switchDepth_ = 0;
    int caseIds_ = 0;

    struct SwitchCtx {
        std::vector<const Case *> cases;
        const Case *deflt;
        const Type *governing;
    };
    std::vector<SwitchCtx> switches_;

    struct LabelDef { std::string name; std::size_t pos; };
    std::vector<LabelDef> labels_;
    std::vector<LabelDef> gotos_;

    // **TI's `interrupt`** (1.10). A name to ISO C, and it stays one: it is the function specifier only at file
    // scope, where a declaration's type is still to come after it (`interrupt void isr(void)`), or stands between
    // the type and the name (`void interrupt isr(void)`). interruptFns_ is every function so declared - by the
    // word or by #pragma INTERRUPT, which the preprocessor turns into such a prototype - 1 for IRP, 2 for the NMI.
    static int interruptWord(const std::string &w) {
        return w == "interrupt" || w == "__interrupt" ? 1 : w == "__nmi_interrupt" ? 2 : 0;
    }
    // **TI's `__cregister`** (1.11; SPRUI04 7.5.3, read on TI's site at the user's word): `extern __cregister volatile
    // unsigned int CSR;` at file scope makes CSR the control register of that name. It is no object - it has no
    // address - so a read of it is a call of __cregister_get_CSR() and a write a call of __cregister_set_CSR(value),
    // two routines of one MVC each that the C6747 backend writes into the file. A call, so that the scheduler, which
    // reorders what it can, keeps a write of CSR or IER where the program put it. `cregister` without the underscores
    // is the word too where a type follows it, and a name everywhere else, as `interrupt` is.
    static bool cregisterWord(const std::string &w) { return w == "cregister" || w == "__cregister"; }
    static bool cregisterName(const std::string &n);          // one of the C6740's control registers
    bool cregisterAllowed_ = false;
    bool cregisterSpec_ = false;
    std::set<std::string> cregisters_;                        // the registers the file declared
    std::set<std::string> cregisterGets_, cregisterSets_;     // those it read, those it wrote
    ExprPtr cregisterRead(const std::string &name);
    ExprPtr cregisterWrite(const std::string &name, ExprPtr value, std::size_t pos);
    static bool isCregisterRead(const Expr &e, std::string &name);
    bool interruptAllowed_ = false;
    bool implicitIntAllowed_ = false;   // 1.18: a file-scope declaration with no specifier at all is int (TI warns)
    int interruptSpec_ = 0;
    std::map<std::string, int> interruptFns_;
    // Every call of a function by its name - `f()`, `(f)()`, `(*f)()`, `(&f)()` - where it was (1.21, C23): on the
    // C6747 one of an interrupt function is refused, also when the word comes after the call - on the definition, or
    // by a #pragma INTERRUPT further down.
    std::vector<std::pair<std::string, std::size_t> > namedCalls_;
    void refuseInterruptCall(const std::string &name, std::size_t pos) const;

    // **One level of the program's nesting is one level of the parser's** (1.20, the full-scale audit of 2026-12-16,
    // C6): parentheses, casts, unary operators, '?:' arms, blocks, statements, initialiser braces, struct bodies
    // and declarators each count one, and past kMaxNesting the file is refused with a message, as cpp11 refuses it,
    // rather than end in a stack overflow with none. 1.19 died of 1000 nested parentheses or 3000 blocks.
    static const int kMaxNesting = 2048;
    int nesting_ = 0;
    struct Nesting {
        Parser *p;
        Nesting(Parser *pp, std::size_t pos, const char *what);
        ~Nesting() { p->nesting_--; }
        Nesting(const Nesting &) = delete;
        Nesting &operator=(const Nesting &) = delete;
    };

    // **Struct and union tags are scoped with blocks** (1.20, C10; C90 6.1.2.1, 6.5.2.3): `struct s { ... }` or
    // `struct s;` in a block declares a new tag there, which hides an outer s until the block closes; any other
    // `struct s` means the one in sight. File-scope tags stay in the TypeTable as before; a block's are here, each
    // block's from tagStarts_.back() on. 1.19 had one table for the file, and an inner definition was "defined twice".
    struct BlockTag {
        Kind kind;
        std::string tag;
        Type *type;
    };
    std::vector<BlockTag> blockTags_;
    std::vector<std::size_t> tagStarts_;
    Type *tagType(Kind kind, const std::string &tag, bool declaresHere);

    // **A chain of operators has a longest length** (1.20, the review of WP2.1): `a + a + ... + a` is read in a
    // loop, but the tree it makes is as deep as the chain is long, and the walkers after the parser follow it down -
    // a sum of a million terms ran c90 out of its 256 MB of stack, with no message. Every binary operator, comma and
    // postfix operator (a postfix one makes up to two nodes, and counts two) of one expression is counted, and past
    // kMaxChain the file is refused by name. Counted afresh for each statement, initialiser and constant expression
    // (FreshChain), which are trees of their own.
    static const int kMaxChain = 250000;
    int chain_ = 0;
    void link(std::size_t pos, int n = 1);
    struct FreshChain {
        Parser *p;
        int saved;
        explicit FreshChain(Parser *pp) : p(pp), saved(pp->chain_) { p->chain_ = 0; }
        ~FreshChain() { p->chain_ = saved; }
        FreshChain(const FreshChain &) = delete;
        FreshChain &operator=(const FreshChain &) = delete;
    };

    const Token &peek() const { return tokens_[at_]; }
    const Token &peekAt(std::size_t n) const;
    bool consume(const char *s);
    // `restrict`, `__restrict` and `__restrict__` after a declarator's '*' (1.20, C17): C99's and TI's pointer
    // qualifier, read and dropped - it only promises that two pointers do not alias, and c90 makes no use of that
    bool consumeRestrict(bool nameOptional);
    void expect(const char *s);
    std::string expectIdent(const char *what);
    long long expectNumber(const char *what);

    bool atTypeName() const;
    const Type *findTypedef(const std::string &name) const;
    void defineTypedef(const Declared &td);
    const EnumConst *findEnum(const std::string &name) const;
    const Type *structOrUnionSpecifier(Kind kind);
    const Type *enumSpecifier();
    bool atDeclarationStart() const;
    const Type *specifiers(StorageClass *storage, Qualifiers *quals = nullptr);

    Declared declarator(const Type *base, bool nameOptional = false,
                        bool insideParens = false);
    const Type *arraySuffix(const Type *base, std::size_t pos);
    const Type *promote(const Type *t) const;
    const Type *usualArithmetic(const Type *a, const Type *b) const;
    ExprPtr convert(ExprPtr e, const Type *to) const;
    const Type *unsignedVersion(const Type *t) const;

    ExprPtr decay(ExprPtr e);
    void requireScalar(const Expr &e, std::size_t pos, const char *what);

    void checkAssignable(const Expr &from, const Type *to, std::size_t pos,
                         const std::string &what) const;

    int declare(const std::string &name, const Type *type, std::size_t pos);
    int allocateFrameSlot(const Type *type);
    void declareStaticLocal(const std::string &name, const Type *type,
                            std::size_t pos, const std::string &symbol);
    void requireAssignable(const Expr &e, std::size_t pos, const char *what);
    const Local *findLocal(const std::string &name) const;
    void enterScope();
    void leaveScope();

    int enterBlock();
    void leaveBlock();
    int currentBlock() const { return blockStack_.empty() ? 0 : blockStack_.back(); }
    const GlobalSym *findGlobal(const std::string &name) const;
    GlobalSym *findGlobalToUpdate(const std::string &name);

    const Type *composite(const Type *a, const Type *b);
    void declareFunction(const std::string &name, const Type *returns,
                         const std::vector<const Type *> &params,
                         bool variadic, bool defining, std::size_t pos, bool prototype = true);
    ExprPtr defaultPromote(ExprPtr e);
    void functionParameter(Declared &pd);
    void inlineOnFunctionOnly(const Type *base, StorageClass sc);
    static bool functionTypesAgree(const Type *a, const Type *b);
    void oldStyleParameters(const std::vector<std::pair<std::string, std::size_t> > &names,
                            std::vector<const Type *> &params, std::vector<Param> &slots);
    const Signature &lookupFunction(const std::string &name, std::size_t pos) const;
    const Signature *findFunction(const std::string &name) const;

    void parameterTypes(std::vector<const Type *> &params, bool &variadic);
    bool listWasEmpty_ = false;    // the last parameterTypes read `()`: no parameter information (1.13)
    void blockFunctionDeclaration(const Declared &d);

    ExprPtr finishCall(const std::string &name, ExprPtr callee, const Type *returns,
                       const std::vector<const Type *> &params, bool variadic,
                       std::size_t pos, bool unprototyped = false);

    ExprPtr objectRef(const std::string &name);

    struct Init {
        bool isList = false;
        ExprPtr value;
        std::vector<Init> items;
        std::size_t pos = 0;
    };

    struct InitStep {
        const Member *member = nullptr;
        long long index = 0;
    };

    struct InitCursor {
        std::vector<Init> *items = nullptr;
        std::size_t at = 0;
        bool done() const { return items == nullptr || at >= items->size(); }
        Init &cur() const { return (*items)[at]; }
    };

    Init parseInitialiser();
    ExprPtr targetFor(const std::string &name, const std::vector<InitStep> &path);

    void initStore(const std::string &name, std::vector<InitStep> &path,
                   ExprPtr value, std::size_t pos, std::vector<StmtPtr> &out);
    void initZero(const std::string &name, std::vector<InitStep> &path,
                  const Type *type, std::size_t pos, std::vector<StmtPtr> &out);
    void emitString(const std::string &name, std::vector<InitStep> &path,
                    const Type *type, const StrLit *s, std::size_t pos,
                    std::vector<StmtPtr> &out);
    void emitFill(const std::string &name, std::vector<InitStep> &path,
                  const Type *type, InitCursor &c, std::vector<StmtPtr> &out);
    void emitAggregate(const std::string &name, std::vector<InitStep> &path,
                       const Type *type, InitCursor &c, std::size_t pos,
                       std::vector<StmtPtr> &out);
    void emitInit(const std::string &name, std::vector<InitStep> &path,
                  const Type *type, Init &in, std::vector<StmtPtr> &out);

    void flattenScalar(const Type *type, Init &in, int base,
                       std::vector<GlobalPiece> &out);
    void flattenFill(const Type *type, InitCursor &c, int base,
                     std::vector<GlobalPiece> &out);
    void flattenAggregate(const Type *type, InitCursor &c, int base,
                          std::vector<GlobalPiece> &out);
    void flattenInit(const Type *type, Init &in, int base,
                     std::vector<GlobalPiece> &out);

    void skipInit(const Type *type, InitCursor &c);
    long long inferredLength(const Init &in, const Type *element, std::size_t pos);
    static const StrLit *stringInitialiser(const Init &in, const Type *type);

    void topLevel(Program &program);
    // The rest of a file-scope declaration list from d, objects and function declarators alike, to its ';'.
    void fileScopeList(Program &program, Declared d, const Type *base, StorageClass sc,
                       const Qualifiers &quals, int baseEnum);
    bool listedFunction(const Declared &d);
    void freshFileScope();
    StmtPtr block();
    StmtPtr statement();
    StmtPtr statementBody();
    StmtPtr declarationBody();
    StmtPtr forStatement();
    StmtPtr switchStatement();
    // **A run of labels is read in a loop** (1.20, the review of WP2.1): `case 1: case 2: ... case 5000: x;` is one
    // statement with 5000 labels, not 5000 statements nested, so it does not count against kMaxNesting - cl and
    // cl6x compile it. Each label's head is read into one of these; statement() wraps the statement in them,
    // innermost first, which is the order the cases were numbered and listed in when each label read the next.
    struct PendingLabel {
        bool isCase = false;       // case or default; else an ordinary label
        bool isDefault = false;
        long long value = 0;
        std::string name;
        std::size_t pos = 0;
    };
    PendingLabel caseLabel(const std::vector<PendingLabel> &run);
    PendingLabel gotoLabel();
    StmtPtr declaration();
    void resolveGotos();

    long long constantExpression(const char *what);
    bool fold(const Expr &e, long long *out, std::size_t pos) const;
    // fold, where a division by zero or a shift out of range is no constant rather than an error: for the warnings,
    // which look at expressions that need not be constant and must not refuse what compiles (1.25)
    bool foldQuietly(const Expr &e, long long *out) const;
    mutable bool foldQuiet_ = false;

    // **The three warnings of 1.25** (the full-scale audit's C21; question Q12: warnings, no error recovery). None
    // stops a build or changes the code written.
    // (1) A function returning a value whose end control can reach: reachesEnd follows the body as a flow of
    //     control - a return, a goto, a break, a loop that never ends and a call of exit, abort, longjmp and their
    //     kin end a path; a label a goto names, and a case of a switch control reaches, start one again.
    struct FlowFrame { bool isLoop; bool entered; bool broke; bool continued; };
    struct FlowState { std::set<std::string> gotoTargets; std::vector<FlowFrame> frames; };
    bool reachesEnd(const Stmt &s, bool in, FlowState &st) const;
    void warnFallingOffEnd(const Stmt &body, const std::string &name, const Type *returns);
    bool lastImplicitInt_ = false;   // the last specifiers() gave C90's implicit int (no warning for such a function)
    // (2) A plain '=' at the top of an if, while, do or for condition, unless the condition is in a second pair of
    //     parentheses, `if ((a = b))`, as gcc and clang take it; tokens [from, to) are the condition.
    void warnAssignmentAsCondition(const Expr &cond, std::size_t from, std::size_t to);
    // (3) An integer constant an initialiser gives an integer object that cannot hold it in either signedness of its
    //     width - `char c = 1000;`, `unsigned char u = 256;` - where the value stored is not the one written.
    void warnInitialiserRange(const Expr &value, const Type *to, std::size_t pos);
    bool foldIntegerAddress(const Expr &e, long long *out, std::size_t pos) const;

    void typedefFunctionSuffix(Declared &td);

    bool foldAddress(const Expr &e, std::string *sym, long long *off) const;
    bool addressOfObject(const Expr &e, std::string *sym, long long *off) const;
    long long narrowTo(long long v, const Type *t) const;

    ExprPtr expr();
    ExprPtr assign();
    ExprPtr conditional();
    ExprPtr bitOr();
    ExprPtr bitXor();
    ExprPtr bitAnd();
    ExprPtr compound(BinOp op, ExprPtr target, ExprPtr value, std::size_t pos);
    ExprPtr incDec(ExprPtr target, bool increment, bool prefix, std::size_t pos);
    ExprPtr clonePure(const Expr &e);
    ExprPtr cloneLvalue(const Expr &e, std::size_t pos);
    ExprPtr shiftOf(BinOp op, ExprPtr lhs, ExprPtr rhs);
    ExprPtr logicalOr();
    ExprPtr logicalAnd();
    ExprPtr equality();
    ExprPtr relational();
    ExprPtr shift();
    ExprPtr add();
    ExprPtr mul();
    ExprPtr castExpr();
    ExprPtr unary();
    ExprPtr unaryOperator();
    ExprPtr postfix();
    ExprPtr primary(Program *program);

    ExprPtr arithmetic(BinOp op, ExprPtr lhs, ExprPtr rhs, std::size_t pos);
    ExprPtr comparison(BinOp op, ExprPtr lhs, ExprPtr rhs);
    ExprPtr pointerAdd(ExprPtr p, ExprPtr n);
    ExprPtr pointerSub(ExprPtr l, ExprPtr r, std::size_t pos);

    Program *current_ = nullptr;
};
