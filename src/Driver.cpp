#include "Driver.h"
#include "Name.h"
#include "backend/X86_64Windows.h"

#include "backend/Backend.h"
#include "Lexer.h"
#include "Parser.h"
#include "Preprocessor.h"
#include "Source.h"
#include "Type.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <cctype>
#include <fstream>
#include <iostream>
#include <thread>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <glob.h>
#endif

#include <unistd.h>

#ifdef __linux__
#include <sched.h>
#endif

// Where the running program is, which is how a released compiler finds the
// headers it ships with: see standardIncludeDirectory().
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace {

const std::size_t kThreadFrom = 4;

}

#ifndef CC1_INCLUDE_DIR
#define CC1_INCLUDE_DIR ""
#endif
#ifndef CC1_WIN_INCLUDE_DIR
#define CC1_WIN_INCLUDE_DIR ""
#endif

namespace {

// The directory the running program is in. A released compiler is unpacked
// somewhere nobody chose at build time, so the headers it ships with cannot
// be found by a path compiled into it - they are found beside it.
std::string programDirectory(const std::string &argv0) {
    std::string full;
#ifdef _WIN32
    char buf[4096];
    DWORD n = GetModuleFileNameA(nullptr, buf, sizeof(buf));
    if (n > 0 && n < sizeof(buf)) full.assign(buf, n);
#elif defined(__APPLE__)
    char buf[4096];
    uint32_t n = sizeof(buf);
    if (_NSGetExecutablePath(buf, &n) == 0) {
        char real[4096];
        full = realpath(buf, real) != nullptr ? real : buf;
    }
#elif defined(__linux__)
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) full.assign(buf, static_cast<std::size_t>(n));
#endif
    if (full.empty()) full = argv0;
    std::size_t cut = full.find_last_of("/\\");
    if (cut == std::string::npos) return std::string(".");
    return full.substr(0, cut);
}

bool directoryHas(const std::string &dir, const char *name) {
    std::ifstream probe((dir + "/" + name).c_str());
    return probe.good();
}

}

// **Where the standard headers are, asked in the order a release wants:** $C90_LIB, then
// include/c and include/win beside the binary or one directory up - the C headers c90 shares with
// cpp11 - then the lib/ an earlier installation has there, and last the directories compiled in,
// which name the checkout this was built from and outlive nothing that moves.
void Driver::standardIncludeDirectory(const std::string &argv0) {
    const char *env = std::getenv(program::env("LIB").c_str());
    if (env != nullptr && env[0] != '\0') { searchPath_.push_back(env); return; }

    const std::string here = programDirectory(argv0);
    const std::string shared[2] = { here + "/include", here + "/../include" };
    for (const std::string &dir : shared) {
        if (!directoryHas(dir + "/c", "stddef.h")) continue;
        searchPath_.push_back(dir + "/c");
        searchPath_.push_back(dir + "/win");
        return;
    }
    const std::string candidates[2] = { here + "/lib", here + "/../lib" };
    for (const std::string &dir : candidates) {
        if (!directoryHas(dir, "stddef.h")) continue;
        searchPath_.push_back(dir);
        return;
    }

    if (CC1_INCLUDE_DIR[0] != '\0') searchPath_.push_back(CC1_INCLUDE_DIR);
    if (CC1_WIN_INCLUDE_DIR[0] != '\0') searchPath_.push_back(CC1_WIN_INCLUDE_DIR);
}

// **1.1 is the first version this compiler has had a number for**, numbered with the group rather than on its own - see CLAUDE.md.
// 1.17 (2026-12-15, Fable 5.2's review of the three compilers): an old-style definition's char, short and float
// parameters are converted to their declared types on entry (6.7.1); `()` gives no parameter information in every
// function type - pointers, typedefs, members - not only in a function's own declaration; a parameter declared as a
// function is a pointer to one; `&*pf` is pf and `& &f` is refused; a static object is in scope in its own
// initialiser; an address made of an integer constant plus or minus an integer constant initialises a static
// pointer; a non-static inline definition is the file's own, and inline is refused on anything but a function; a
// macro defined again against a -D is said, and white space inside a string counts; on Windows a static function
// is no longer public (MASM's PROC is, unless OPTION PROC:PRIVATE).
// 1.18 (2026-12-16, the user: "Yes, as TI"): C90's implicit int is taken with a warning - a declaration with a storage
// class or a qualifier and no type (`static x = 3;`), and at file scope one with no specifier at all (`f(a) { ... }`),
// is int - as TI's cl6x 8.2.2, 8.3.13 and 8.5.0 LTS take it ("explicit type is missing"); 1.17 refused it.
// 1.19 (2026-12-16, the full-scale audit's wrong code, the user: "Yes, fix the four"): on the C6747 a long long or
// double assigned to an element whose address is worked out with a double or a long long keeps its high word - the
// assignment saved A4 alone while the address was made, so `da[gd > 1.0 ? 1 : 0] = 2.5` stored 1e+19 (and `+=`, an
// assignment too); and a C name that is also a register's (a4, B3, b15, A0) is written ||B3||, TI's escape, where
// asm6x had read the register - `int B3(int)` returned its argument. cases\review18.c.
// 1.20 (2026-12-16, the audit's mending plan WP2.1, the front end): nesting past 2048 levels - parentheses, blocks,
// statements, operators, initialisers - is refused with a message, and c90 has 256 MB of stack, where 1000 nested
// parentheses or a sum of 3001 terms had ended it with a stack overflow and no word (C6); a struct or union tag
// declared again in a block is that block's own (C10); `(int)3.9` is an integer constant (C11); `#if` reads the
// right of `||` and `&&`, and the arm of `?:`, that it does not need without a division by zero error (C14); a file
// of tables alone compiles, and an empty one is a warning (C15 B); two members of one name are an error (C15 C);
// `restrict`, `__restrict` and `__restrict__` after a '*' are taken and ignored (C17); the nine trigraphs are
// replaced, with a warning (C22). cases\frontend20.c. After the review of WP2.1 (the same day, still 1.20): a tag named
// in a block before it is defined there is one type, where the first writing made two; a run of labels before a
// statement is read in a loop and is not nesting (5000 case labels compile); one expression may chain 250,000
// operators and an #if condition nest 2048 levels, past which each is refused by name - a sum of a million terms
// and an #if of three million parentheses had still ended in a stack overflow.
// 1.21 (2026-12-16, the audit's mending plan WP2.2, code generation): `arr->m` decays the array (C7); postfix `++`
// and `--` on a bit-field read it into a slot and write it back (C9); a member of a struct that an assignment, a
// comma or a `?:` gives is read from a slot the struct is kept in, as a call's result is, and such a member, an
// assignment and a comma have no address (C12) - 1.20 said "codegen: this has no address", with no line;
// <stdbool.h> and <iso646.h> (C16); c90's own C6747 link gives a 1 MB stack in a memory range of its own at the
// bottom of RAM, where 16 KB above .bss had let `int a[5000]` in two frames run over the data (C19); and for the
// C6747 a call of an interrupt function is refused - `f()`, `(f)()`, `(*f)()`, `(&f)()` - also one written before
// the word or the #pragma INTERRUPT that makes it one (C23). cases\codegen21.c.
// 1.22 (2026-12-16, the mending plan's WP2.4, item C4 of the audit): a C name that is a word ml64 reserves - `str`,
// `code`, `option`, `frame`, `addr`, `echo`, `repeat`, `equ`, `real4`, `subtitle` - builds on Windows, with
// ml64 and with GRIDE's masm: the reserved words are ml64's own 2312 (src/backend/MasmReservedWords.inc, shared with
// cpp11), where 337 had been listed. A listed word the file does not itself write is given up with OPTION NOKEYWORD
// and keeps its name (before, only div, dup and the x87 words were) - a listed word only, since ml64 may give up
// another word for one it does not know, `<push_back>` giving up PUSH - the words after OPTION PROC:PRIVATE and
// every spelling of `option` on one last line; `section`, GRIDE's masm's word, the same; a word the file does write
// (SECTIONREL under -g, the instructions and registers it uses, `_bss` beside zeroed data) is renamed `$name` where
// defined, with a warning when the name is external, and refused where imported. What a file writes is collected
// from its text, not from a list. Functions are written `PROC`, and their unwind data by hand at the head of the
// file, so `frame` is no word of it (it was `PROC FRAME`). Of the registers' names only xmm0-xmm15
// are refused by name (question Q3: refused at first were all but the general and segment registers', `k1`, `ymm2`,
// `cr0` as well; the user decided on 2026-12-17 that those build). cases\asmwords*.c. (Corrected the same day after
// Fable 5.2's review, docs\reviews\mending-2026-12\WP2.4-fable-review.md.)
// 1.24 (2026-12-18, the mending plan's WP2.6, items D10 and D11 of the audit), the C6747's -g only: a loop's branch
// back has a .dwpsn of its own - the body's closing brace, or the loop's line when the body is one statement - and
// so has a function's closing brace, as cl6x writes it, so a step over an `if` that was not taken no longer shows
// the `if` body's last line (D10); every file-scope and static object is a DW_TAG_variable at its symbol, outside
// any subprogram, so sim6747 and vm6747 print and watch it (D11).
// 1.25 (2026-12-18, the mending plan's WP2.12, item C21 of the audit; question Q12: the warnings, no error recovery):
// three warnings, none of which stops a build or changes the code - control reaching the end of a function that
// returns a value (not main, nor a function of implicit int; a return, a goto, a break, an endless loop and a call of
// exit, abort or longjmp end a path), a plain '=' as an if, while, do or for condition unless it is in parentheses of
// its own, and an integer constant an initialiser gives an object too narrow for it in either signedness
// (`char c = 1000;`). cases\audit\warnings.c, warnings-clean.c.
// 1.26 (2026-12-18, the user's report of `// count down timer if required(??)`): a trigraph in a comment is still
// replaced, as C90 5.1.1.2 asks and TI's cl6x does, but no longer draws the file's trigraph warning - save a ??/ that
// ends a // comment's line, which carries the next line into the comment. cases\trigraph26*.c. And a ';' on its own
// at file scope - `INIT_STRA(TESTER, test, { 0.0 });` with an empty INIT_STRA - is passed over, as TI's cl6x, cl and
// gcc pass it over; it was "expected a type". cases\semicolon26.c.
// 1.28 (2026-12-21): the speed round of Compiler-Ci c9c9c2f (2026-12-20), merged from GRIDE1's source 4ba67ec: a
// double pushed and popped back kept in a register, a small leaf walked in place at -O2 without -g, fabs, sqrt, abs and
// labs as instructions (ABS on the C6747). And va_start after five or more named parameters on Windows, which had
// pointed at the fifth instead of past the last. A leaf holding a switch, walked in place twice in one function, names its
// case labels by the walk (Walker::caseLabel): the merge's own, cases\frontend20.c. The warning on a
// C library function called undeclared names its header, memcpy's <string.h> (cases\header28.c). A qualifier after the name of a typedef, a struct or an
// enum is taken (Count const n), and a leaf walked in place inside a function that returns a struct returns for itself
// (cases\audit\leaf_in_struct_return.c, leaves_in_place.c). 1.27 is passed over: GRIDE1 numbers another change with it.
// 1.29 (2026-12-22, the user: selected functions placed at an address of their own): TI's #pragma CODE_SECTION(f, "sect")
// is honoured on the C6747 - f's code goes into that section, as TI's cl6x puts it, and its unwind entry into
// .c6xabi.exidx:<sect> - where it was ignored with a warning. A command file then places it: `.text:fast > 0xC1000000`.
// DATA_SECTION is still ignored and said; so is CODE_SECTION on Windows. cases\pragmasection.c.
// 1.30 (2026-12-22, the user after Fable 5.2's report of 2026-12-21: registers, at once): **locals in registers** at -O1
// and -O2. A local of a word or less (x86-64: eight bytes or less, not floating) whose address nothing takes lives in a
// register for the whole function - rbx, rsi, rdi, r12-r15 on Windows (pushed after rbp, named in the unwind data and in
// CodeView as S_LOCAL + S_DEFRANGE_REGISTER, so gride-dbg shows them); A10-A13 and B10-B13 on the C6747, saved with the
// frame, and A16-A23 and B16-B23 in a function that calls nothing (left out of the .dwtag lines: no frame slot is theirs).
// The address of a global array a loop names is kept the same way (C6747: at -O1). Operands that are constants or such
// locals are named by the instruction, `p[i]` is one address ([rbx+rsi*4], *+A10[A11]), `v = v op x` works on the
// register, a loop is tested at its bottom on x86-64. On the C6747 the scheduler then pipelines the counted loops (-O2),
// which it could not while the counter was in memory. Kept in memory as before: a local whose address is taken, a
// struct, an array, and every local of a function that touches volatile storage, is variadic, has an asm statement or
// calls setjmp; -O0 is unchanged. What may be volatile is asked more closely: a name read in the initialiser of a volatile
// declaration is not one (`volatile Kernel run = kernels[i].run;` had cost every function with a loop on i its scheduling).
// A division by a power of two is shifts on both targets, and on x86-64 at -O2 without -g a loop's first instruction
// is put at a multiple of 16 (a quicksort ran at half speed with a compare and its jump across a 32-byte block's end).
// cases\regs30a.c, regs30b.c, at all three levels on both targets.
// 1.31 (2026-12-22, the user: "more on c90 optimization or acceleration (-O2)"; Fable 5.2). x86-64: float and double locals
// in XMM registers (Windows xmm6-xmm15, saved and named in the unwind data; System V xmm8-xmm15 in a function whose
// calls are none or sqrt's own, parked round those) and floating constants in read-only data; at -O2 without -g a
// counted loop over global arrays - a sum of whole numbers, or one element stored - is written a second time ahead
// of itself with SSE2, eight elements a turn (whole numbers and element-by-element floating arithmetic only: no
// floating sum is ever reordered), a for loop of 2 to 16 constant turns is written out, a function starts on a
// sixteen-byte line; an index's constant part is a displacement; a signed remainder by a power of two has no idiv;
// a value pushed while the rest of an expression is worked out waits in r11, r9 or r8 where those are free; a call
// by name reads and leaves neither rax (Microsoft's ABI), r10 nor r11. -O0 is unchanged; under -g the vector loops,
// the XMM locals and the alignment stay off (gride-dbg reads the general registers only). cases\fast31xa.c to
// fast31xd.c, at all three levels on both targets; fast31xe.c (each loop shape in a function of its own, fourteen
// lengths: elements that depend on each other, the same store by another name, a function in place that reads what
// the loop stores) and fast31xf.c (loops written out with goto, break and a changed counter; floats in registers
// round longjmp; repeats across a store; extensions) as cl prints them. GRIDE's masm must be 1.2 for the loops.
// 1.31 as well (2026-12-22, Fable 5.2): **the C6747 at -O1 and -O2**, measured against
// TI's cl6x 8.2.2 on speed\kernels.c. The backend: a double or long long local lives in an aligned pair of the saved or
// leaf registers (A11:A10), a float in one; a global array's address is kept in a register at -O2 as well; a function
// that calls nothing, saves nothing and names no A15 has no frame; a function that calls keeps the callee's word in its
// frame, so a call without stack arguments moves no stack pointer; an operand waits for a call in the other operand in
// a saved register no local took, and one such register keeps the return address (B3 is still stored in the frame for
// the unwinder). The scheduler it shares with cpp11 (C6xSched.cpp, C6xPipe.cpp - cpp11's C6747 code changes with it):
// a switch's short arms are predicated in place of its branches, and the tests of the arms left go one a cycle, each
// branch in the delay slots of the one before; `[P] B L; arm; L:` is the arm under !P; a first block that ends in a
// branch to the epilogue returns by `[P] B B3` before the frame is made; a call whose arguments take cycles is a branch
// with them in its slots; `*+base[i]` in a loop is a stepped pointer, a register that holds a symbol stands for it when
// two accesses are told apart, a counter nothing reads is summed before the kernel, and the body's units are balanced
// across the two sides; an `if` with no else is its statement under the test. -O0 is unchanged, and so is every
// function that touches volatile storage, is variadic, has an asm statement or is an interrupt routine; one that calls
// setjmp keeps 1.30's frame and locals, and the scheduler's call and return passes still go over it. cases\fast31ta.c
// to fast31te.c, at all three levels on both targets (fast31tb's wadd and wadd32: a carry loop whose predicated write
// the pipeliner once took for the end of a value). cpp11 with this scheduler is 2.11. The x86-64 cases run on the C6747
// too, and fast31xa found one more there at -O2: a float stored from A4 a cycle after the next turn's double sum had
// put its low word in it (C6xPipe.cpp, the copies a renamed register needs).
// 1.32 (2026-12-23, from GRIDE1 at its c26dc5d, with cpp11 2.12): the scheduler c90 shares does not give a value's first
// register another name past a branch whose target reads it - `a && b && a` as a value returned the first test's
// result from its first exit on the C6747 at -O1 and -O2 up to 1.30. 1.31's schedules do not meet it, and its own
// cases and kernels.c are compiled to the code 1.31 wrote; the guard is there for the schedule that would.
// cases\audit\tested_again.c (audit.tsv, va8).
// 1.33 (2026-12-23, with cpp11 2.13): the C6747 scheduler c90 shares reads the stretch between two labels for its free
// registers once for the runs in it, not once for each: a switch of 16,384 labels written in C took 209 seconds at
// -O2, now 5. Its cases and kernels.c are compiled to the code 1.32 wrote.
const char *cc1Version() { return "1.33"; }

// The line printed before each compile and by --version. `-nologo` omits it.
const char *Driver::bannerLine() { return "©2026 G. R. Akhtar - ISO C 90"; }

void Driver::usage(char *file) {
    std::fprintf(stderr,
        "%s %s - ISO C 90 compiler\n"
        "\n"
        "usage: %s <file.c> [more.c ...] [-S|-c] [-o out] [-D n[=v]] [-U n]\n"
        "               [-I dir] [-j n] [-arch a] [-masm=m] [-g] [-time]\n"
        "       with neither -S nor -c the inputs are compiled, assembled and\n"
        "         linked into a program, named by -o, or a.out - a.exe on a\n"
        "         Windows host; several inputs\n"
        "         link together\n"
        "       -c stops at one object file per input, named by -o or after the\n"
        "         input, in the current directory\n"
        "       an input named .asm or .s is assembly: it is not compiled but\n"
        "         assembled with the rest, by the target's assembler, and linked\n"
        "       -E writes each input as the preprocessor leaves it, on stdout or\n"
        "         to the file -o names, and compiles nothing; --preproc_only\n"
        "         (-ppo), TI's spelling, writes <name>.pp here as cl6x does\n"
        "       -S stops after this compiler and writes assembly instead: one .s\n"
        "         per input, or -o to name the output of a single one\n"
        "       -D defines a macro, '-DN' meaning '-DN=1'; -U removes one, and\n"
        "         either may name one of the target's own\n"
        "       -I adds a directory to the ones <...> searches\n"
        "       -j sets how many files are compiled at once; -j 1 is serial\n"
        "       -arch picks the architecture the code is generated for - one of\n"
        "         x86_64-linux, x86_64-windows, arm64-darwin, tms6747; the host\n"
        "         by default, and another host's only reaches -S, since the\n"
        "         assembler here is this machine's; tms6747 is assembled on any\n"
        "         host by asm6x, the project's own C6000 assembler (C90_AS, or\n"
        "         the one beside this program), and linked into a .out by lnk6x\n"
        "         (C90_LD, or the one beside this program) against RTS6x (-rts=\n"
        "         names its directory or .lib, or 'ti' for TI's rts6740, which\n"
        "         C90_TI or C90_TILIB then finds; unsaid: RTS6X, or lib/tms6747\n"
        "         beside this program)\n"
        "       an input named .o .obj .a or .lib, in any case, is not compiled:\n"
        "         it is handed to the link with what the run compiles\n"
        "       -masm picks the assembly syntax for x86_64-windows: 'masm' for\n"
        "         ml64, which is the default; 'gnu' for the GNU spelling of a COFF\n"
        "         object, which clang assembles; 'gnu-elf' for the same code in\n"
        "         an ELF object, as the Linux suites run the Microsoft convention\n"
        "       -g writes a line table, so a debugger can stop on a line of C\n"
        "         and step through it: DWARF; on x86_64-windows CodeView for cdb -\n"
        "         with -masm=gnu through clang, in the MASM spelling as the .FILE and\n"
        "         .LINE directives GRIDE's masm reads (C90_AS, or the one beside\n"
        "         this program; ml64 has no such words)\n"
        "       -time reports how long each phase took\n", program::kName, cc1Version(), file);
}

static std::string workingDirectory() {
    char buf[4096];
    if (getcwd(buf, sizeof buf) == nullptr) return std::string();
    return std::string(buf);
}

static bool hostIsWindows() {
    return std::strcmp(defaultBackend().name(), "x86_64-windows") == 0;
}

#ifdef _WIN32
// vswhere's answer, fetched through a temporary file rather than a pipe.
// _popen would be the obvious way and does not work here: cc1 is itself run through a pipe by
// the editor, and a nested _popen fails when the parent's stdio are not consoles - see CLAUDE.md.
static std::string askVswhere() {
    char temp[MAX_PATH];
    char folder[MAX_PATH];
    if (GetTempPathA(MAX_PATH, folder) == 0) return std::string();
    if (GetTempFileNameA(folder, program::kName, 0, temp) == 0) return std::string();

    std::string command =
        "\"\"C:\\Program Files (x86)\\Microsoft Visual Studio\\Installer\\vswhere.exe\""
        " -latest -products * -property installationPath > \"";
    command += temp;
    command += "\"\"";
    std::string found;
    if (std::system(command.c_str()) == 0) {
        std::ifstream answer(temp);
        std::getline(answer, found);
    }
    std::remove(temp);
    while (!found.empty() && (found.back() == '\n' || found.back() == '\r')) {
        found.pop_back();
    }
    return found;
}

static std::string findVcvars() {
    std::string root = askVswhere();
    if (!root.empty()) {
        const std::string bat = root + "\\VC\\Auxiliary\\Build\\vcvars64.bat";
        std::ifstream there(bat.c_str());
        if (there) return bat;
    }
    // vswhere is itself part of an installation and can be absent. The
    // default places are worth trying before giving up on a machine that
    // plainly has the tools.
    static const char *const roots[] = {
        "C:\\Program Files\\Microsoft Visual Studio\\2022\\",
        "C:\\Program Files (x86)\\Microsoft Visual Studio\\2019\\"
    };
    static const char *const editions[] = {
        "Community", "Professional", "Enterprise", "BuildTools"
    };
    for (std::size_t r = 0; r < sizeof roots / sizeof roots[0]; ++r) {
        for (std::size_t e = 0; e < sizeof editions / sizeof editions[0]; ++e) {
            const std::string bat = std::string(roots[r]) + editions[e] +
                                    "\\VC\\Auxiliary\\Build\\vcvars64.bat";
            std::ifstream there(bat.c_str());
            if (there) return bat;
        }
    }
    return std::string();
}
#endif

// ml64 and link live in Visual Studio and are on PATH only inside a Developer Command Prompt,
// which an editor launched from Explorer is not - so when the tools are not already reachable
// the command runs inside a shell that has sourced vcvars64.bat, which sets LIB as well as PATH. Empty when there is nothing to add.
#ifdef _WIN32
static std::string developerShell() {
    const char *inside = std::getenv("VCToolsInstallDir");
    if (inside != nullptr && inside[0] != '\0') return std::string();
    static bool asked = false;
    static std::string cached;
    if (!asked) { asked = true; cached = findVcvars(); }
    return cached;
}
#endif

static std::string lastToolCommand;

#ifdef _WIN32
// The program a command starts: its first word, without the quotes around it.
static std::string programOf(const std::string &command) {
    const std::string::size_type start = command.find_first_not_of("\" ");
    if (start == std::string::npos) return std::string();
    const std::string::size_type end = command.find_first_of(command[0] == '"' ? "\"" : " ", start);
    return command.substr(start, end == std::string::npos ? end : end - start);
}

// **Started directly, not through cmd.exe** (GRIDEx3, 2026-10-20). A machine may have cmd disabled by
// policy, as the one GRIDE is built on does: there every c90 -c and every link through cmd failed, and an
// IDE that starts c90 itself had no cmd to lend it. The command line is the one a shell would have been
// given - the program's quoted path, then its arguments - which CreateProcess reads the same way.
static int runDirect(const std::string &command) {
    STARTUPINFOA si;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof pi);
    std::vector<char> line(command.begin(), command.end());
    line.push_back('\0');
    if (!CreateProcessA(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) return -1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}
#endif

// A tool named by its path (GRIDE's own masm and link) is started as it is; only a bare name - Visual
// Studio's ml64 and link, which reach PATH through vcvars64.bat - runs from a batch file that calls
// vcvars first, and that takes cmd.
static int runTool(const std::string &command) {
    lastToolCommand = command;
#ifdef _WIN32
    const bool byPath = programOf(command).find_first_of("/\\") != std::string::npos;
    const std::string vcvars = byPath ? std::string() : developerShell();
    if (vcvars.empty()) return runDirect(command);

    char folder[MAX_PATH];
    char script[MAX_PATH];
    if (GetTempPathA(MAX_PATH, folder) == 0) return runDirect(command);
    if (GetTempFileNameA(folder, program::kName, 0, script) == 0) {
        return runDirect(command);
    }
    // **The reserved name is kept until the script is done**: removed first, a
    // second compiler running at once was handed it and overwrote this script.
    std::string batch = script;
    batch += ".cmd";

    {
        std::ofstream out(batch.c_str());
        if (!out) { std::remove(script); return runDirect(command); }
        out << "@echo off\n";
        out << "call \"" << vcvars << "\" >nul 2>&1\n";
        out << command << "\n";
    }
    lastToolCommand = command + "   [inside " + vcvars + "]";
    const int rc = std::system(("\"" + batch + "\"").c_str());
    std::remove(batch.c_str());
    std::remove(script);
    return rc;
#else
    return std::system(command.c_str());
#endif
}

// Only where the tool was asked for by name, as Visual Studio's ml64 and link are: a tool named by
// its path - the project's own masm and link - was found and ran, and its messages above are the answer.
static void noteWindowsToolchain(const std::string &command) {
    if (!hostIsWindows()) return;
    const std::string::size_type start = command.find_first_not_of("\" ");
    const std::string::size_type end = command.find_first_of(command[0] == '"' ? "\"" : " ", start);
    const std::string program = command.substr(start, end == std::string::npos ? end : end - start);
    if (program.find_first_of("/\\") != std::string::npos) return;
    std::fprintf(stderr, "  ml64 and link ship with Visual Studio and reach "
                         "PATH only after vcvars64.bat has run - a Developer "
                         "Command Prompt is that same environment.\n");
}

const char *Driver::hostCompiler() {
    const char *env = std::getenv(program::env("CC").c_str());
    return (env != nullptr && env[0] != '\0') ? env : "cc";
}

const char *Driver::hostAssembler() {
    const char *env = std::getenv(program::env("AS").c_str());
    return (env != nullptr && env[0] != '\0') ? env : "ml64.exe";
}

// **clang for the GNU spelling, asked for the Microsoft target**: ml64 reads only MASM.
// Visual Studio's own (the "C++ Clang tools" component) in any edition, then LLVM's, then
// PATH. C90_CLANG names one; not C90_AS, which names the MASM assembler.
const char *Driver::hostGnuAssembler() {
    static std::string found;
    static bool searched = false;
    if (searched) return found.c_str();
    searched = true;
    const char *env = std::getenv(program::env("CLANG").c_str());
    if (env != nullptr && env[0] != '\0') { found = env; return found.c_str(); }
#ifdef _WIN32
    std::vector<std::string> tries;
    const std::string llvm = "\\VC\\Tools\\Llvm\\x64\\bin\\clang.exe";
    const char *vc = std::getenv("VCINSTALLDIR");
    if (vc != nullptr && vc[0] != '\0') tries.push_back(std::string(vc) + "Tools\\Llvm\\x64\\bin\\clang.exe");
    const std::string vs = askVswhere();
    if (!vs.empty()) tries.push_back(vs + llvm);
    static const char *const editions[] = { "Community", "Professional", "Enterprise", "BuildTools" };
    for (const char *e : editions)
        tries.push_back(std::string("C:\\Program Files\\Microsoft Visual Studio\\2022\\") + e + llvm);
    tries.push_back("C:\\Program Files\\LLVM\\bin\\clang.exe");
    char onPath[MAX_PATH];
    if (SearchPathA(nullptr, "clang.exe", nullptr, MAX_PATH, onPath, nullptr) > 0) tries.push_back(onPath);
    for (const std::string &t : tries)
        if (std::ifstream(t.c_str()).good()) { found = t; return found.c_str(); }
#endif
    found = "clang";
    return found.c_str();
}

const char *Driver::hostLinker() {
    const char *env = std::getenv(program::env("LD").c_str());
    return (env != nullptr && env[0] != '\0') ? env : "link.exe";
}

bool Driver::targetIsTi() const {
    return std::strcmp(backend_->name(), "tms6747") == 0;
}

// **A file name with `*` or `?` in it, expanded here**, as cl does: cmd hands the pattern through as
// written, and a POSIX shell only when it was quoted. Sorted; a file already named is not taken twice.
static bool expandPattern(const std::string &arg, std::vector<std::string> &into) {
    if (arg.find_first_of("*?") == std::string::npos || std::ifstream(arg.c_str()).good()) {
        if (std::find(into.begin(), into.end(), arg) == into.end()) into.push_back(arg);
        return true;
    }
    std::vector<std::string> found;
#ifdef _WIN32
    const std::size_t slash = arg.find_last_of("/\\");
    const std::string dir = slash == std::string::npos ? std::string() : arg.substr(0, slash + 1);
    WIN32_FIND_DATAA entry;
    HANDLE h = FindFirstFileA(arg.c_str(), &entry);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) found.push_back(dir + entry.cFileName);
        } while (FindNextFileA(h, &entry));
        FindClose(h);
    }
    std::sort(found.begin(), found.end());
#else
    glob_t g;
    if (glob(arg.c_str(), 0, nullptr, &g) == 0)
        for (std::size_t k = 0; k < g.gl_pathc; k++) found.push_back(g.gl_pathv[k]);
    globfree(&g);
#endif
    for (const std::string &name : found)
        if (std::find(into.begin(), into.end(), name) == into.end()) into.push_back(name);
    return !found.empty();
}

// **Two jobs never write one file**: -j runs them at once, and dir1/*.c and dir2/*.c may each
// hold an x.c whose object is x.o. Refused by name before any job starts.
static bool distinctOutputs(const char *program, const std::vector<std::string> &inputs,
                            const std::vector<std::string> &outputs) {
    for (std::size_t i = 0; i < outputs.size(); i++)
        for (std::size_t k = 0; k < i; k++)
            if (!outputs[i].empty() && outputs[i] == outputs[k]) {
                std::fprintf(stderr, "%s: %s and %s would both be written to %s\n", program,
                             inputs[k].c_str(), inputs[i].c_str(), outputs[i].c_str());
                return false;
            }
    return true;
}

// A file beside this program - GRIDE lays asm6x.exe beside c90.exe - or
// nothing, when argv[0] was a bare name found on PATH.
static std::string besideProgram(const std::string &program, const char *leaf) {
    std::size_t slash = program.find_last_of("/\\");
    if (slash == std::string::npos) return std::string();
    std::string path = program.substr(0, slash + 1) + leaf;
    std::ifstream probe(path.c_str());
    return probe.good() ? path : std::string();
}

// **asm6x, the project's C6000 assembler, which runs on every host.** C90_AS
// names another; else the one beside this program; else the name, on PATH.
std::string Driver::tiAssembler() const {
    const char *env = std::getenv(program::env("AS").c_str());
    if (env != nullptr && env[0] != '\0') return env;
    std::string found = besideProgram(program_, "asm6x.exe");
    if (found.empty()) found = besideProgram(program_, "asm6x");
    return found.empty() ? std::string("asm6x") : found;
}

// **TI's linker, which only a machine with CCS has.** C90_LD names it; else
// C90_TI names the C6000 compiler directory, the one with bin\lnk6x and
// lib\rts6740_elf.lib; else lnk6x is asked for by name.
std::string Driver::tiLinker() const {
    const char *env = std::getenv(program::env("LD").c_str());
    if (env != nullptr && env[0] != '\0') return env;
    const char *ti = std::getenv(program::env("TI").c_str());
    if (ti != nullptr && ti[0] != '\0') {
        std::string dir = std::string(ti) + (hostIsWindows() ? "\\bin\\" : "/bin/");
        std::ifstream exe((dir + "lnk6x.exe").c_str());
        if (exe.good()) return dir + "lnk6x.exe";
        return dir + "lnk6x";
    }
    // GRIDE's own, beside this program, as cpp11 takes it (1.14)
    std::string own = besideProgram(program_, "lnk6x.exe");
    if (own.empty()) own = besideProgram(program_, "lnk6x");
    return own.empty() ? std::string("lnk6x") : own;
}

// The linker command file lnk6x needs: one flat memory for the C6747 and
// every section the compilers and TI's runtime write placed in it - as the
// file VM6747's tests link with does. **1.21 (C19): a 1 MB stack, as the IDE's plan gives, in a range of
// its own, the first megabyte of RAM** - 16 KB was too little for `int a[5000]` in two frames, and the stack, which
// lay above .bss, grew down into the program's data without a word; at the bottom an overflow leaves RAM and
// faults. The range is what puts it there: lnk6x, GRIDE's and TI's, lays the sections of one range out by size, the
// largest first, whatever order this file names them in, so a stack named first in RAM would lie above any section
// larger than itself (the review of WP2.2: 2.4 MB of .bss went below it).
static const char *const kTiLinkCommands =
    "--rom_model\n"
    "--stack_size=0x100000\n"
    "--heap_size=0x100000\n"
    "MEMORY\n"
    "{\n"
    "    STACK : origin = 0xC0000000, length = 0x00100000\n"
    "    RAM   : origin = 0xC0100000, length = 0x03F00000\n"
    "}\n"
    "SECTIONS\n"
    "{\n"
    "    .stack       > STACK\n"
    "    .text        > RAM\n"
    "    .const       > RAM\n"
    "    .data        > RAM\n"
    "    .bss         > RAM\n"
    "    .far         > RAM\n"
    "    .fardata     > RAM\n"
    "    .neardata    > RAM\n"
    "    .rodata      > RAM\n"
    "    .cinit       > RAM\n"
    "    .init_array  > RAM\n"
    "    .switch      > RAM\n"
    "    .cio         > RAM\n"
    "    .sysmem      > RAM\n"
    "    .vm6747.eh   > RAM\n"
    "    .c6xabi.exidx > RAM\n"
    "    .c6xabi.extab > RAM\n"
    "    vectors      > RAM\n"
    "}\n";

static bool fileExists(const std::string &path) {
    std::ifstream probe(path.c_str());
    return probe.good();
}

std::string Driver::temporaryName(int index) {
    const char *dir = std::getenv("TMPDIR");
    if (dir == nullptr || dir[0] == '\0') dir = std::getenv("TEMP");
    if (dir == nullptr || dir[0] == '\0') dir = std::getenv("TMP");
    std::string base = (dir != nullptr && dir[0] != '\0') ? dir : "/tmp";
    while (!base.empty() && (base[base.size() - 1] == '/' ||
                             base[base.size() - 1] == '\\'))
        base.erase(base.size() - 1);
    return base + (hostIsWindows() ? "\\" : "/") + program::kName + "-" +
           std::to_string(static_cast<long>(getpid())) + "-" +
           std::to_string(index) + ".s";
}

static std::vector<std::string> &temporaryNames() {
    static std::vector<std::string> names;
    return names;
}

void Driver::removeTemporaries() {
    std::vector<std::string> &names = temporaryNames();
    for (const std::string &t : names) std::remove(t.c_str());
    names.clear();
    temporaries_.clear();
}

static std::string shellQuote(const std::string &s) {
    if (hostIsWindows()) {
        std::string out = "\"";
        for (char c : s) {
            if (c == '"') out += "\\\"";
            else          out += c;
        }
        return out + "\"";
    }
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else           out += c;
    }
    return out + "'";
}

void Driver::addMacroEdit(const char *text, bool undef) {
    std::string s(text);
    std::size_t eq = s.find('=');
    if (undef || eq == std::string::npos)
        macroEdits_.push_back(MacroEdit{ s, undef ? "" : "1", undef });
    else
        macroEdits_.push_back(MacroEdit{ s.substr(0, eq), s.substr(eq + 1), false });
}

std::vector<std::pair<std::string, std::string> > Driver::macrosFor() const {
    std::vector<std::pair<std::string, std::string> > macros =
        predefinedMacros(*backend_);

    for (const MacroEdit &e : macroEdits_) {
        for (std::size_t i = macros.size(); i-- > 0; )
            if (macros[i].first == e.name)
                macros.erase(macros.begin() + static_cast<long>(i));
        if (!e.undef) macros.push_back(std::make_pair(e.name, e.value));
    }
    return macros;
}

// One assembly file to one object: clang for the GNU spelling, ml64 for MASM.
std::string Driver::windowsAssemble(const std::string &source, const std::string &object) const {
    if (windowsAsmIsGnu())
        return shellQuote(hostGnuAssembler()) + " -target x86_64-pc-windows-msvc -c " +
               shellQuote(source) + " -o " + shellQuote(object);
    // -g in the MASM spelling writes .FILE and .LINE, which GRIDE's masm reads and ml64 refuses:
    // C90_AS, else the masm beside this program
    std::string assembler = hostAssembler();
    const char *env = std::getenv(program::env("AS").c_str());
    if (debug_ && (env == nullptr || env[0] == '\0')) {
        const std::string own = besideProgram(program_, "masm.exe");
        if (!own.empty()) assembler = own;
    }
    return shellQuote(assembler) + " /nologo /c /Fo " + shellQuote(object) + " " +
           shellQuote(source);
}

// **An assembly source among the inputs** (1.10; the user's "any project could have .asm file in it as well which by
// default would be acceptible to the compiler"): cl6x takes file.asm beside file.c and hands it to its assembler
// (--asm_file, "default for .asm"), and so does this - .asm or .s, to asm6x for tms6747, to the assembler the
// Windows spelling goes to there. Nothing is compiled of it; it is assembled with what was, and linked.
static bool isAssemblyInput(const std::string &name) {
    const std::size_t dot = name.rfind('.');
    if (dot == std::string::npos) return false;
    std::string s = name.substr(dot);
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s == ".asm" || s == ".s";
}
// The object a file to assemble goes to on the way to a link: beside this compiler's own .s, under its name - and
// for a source the caller gave, a temporary's name, so that nothing is written, or removed, beside their file.
std::string Driver::objectForTemporary(std::size_t k) const {
    std::string t = k < given_.size() && given_[k] ? temporaryName(static_cast<int>(k)) : temporaries_[k];
    const std::size_t dot = t.rfind('.');
    return (dot == std::string::npos ? t : t.substr(0, dot)) + ".obj";
}

bool Driver::assembleObjects() {
    for (std::size_t i = 0; i < temporaries_.size(); i++) {
        std::string command;
        if (targetIsTi()) {
            command = shellQuote(tiAssembler());
            command += " " + shellQuote(temporaries_[i]);
            command += " -o " + shellQuote(objects_[i]);
        } else if (hostIsWindows()) {
            command = windowsAssemble(temporaries_[i], objects_[i]);
        } else {
            command = shellQuote(hostCompiler());

            if (debug_) command += " -g";
            command += " -c " + shellQuote(temporaries_[i]);
            command += " -o " + shellQuote(objects_[i]);
        }
        if (runTool(command) != 0) {
            std::fprintf(stderr, "%s: the assembler failed - the command was:\n"
                                 "  %s\n", program_.c_str(), lastToolCommand.c_str());
            noteWindowsToolchain(lastToolCommand);
            return false;
        }
    }
    return true;
}

// **A TI program: every .s through asm6x, the objects through lnk6x against
// TI's runtime.** The exception-handling build of the runtime where there is
// one - C90_TILIB names a directory holding it, as CCS ships only the other.
bool Driver::linkTi() {
    std::vector<std::string> objects;
    for (std::size_t k = 0; k < temporaries_.size(); k++) {
        const std::string &t = temporaries_[k];
        std::string obj = objectForTemporary(k);
        std::string step = shellQuote(tiAssembler()) + " " + shellQuote(t) +
                           " -o " + shellQuote(obj);
        if (runTool(step) != 0) {
            std::fprintf(stderr, "%s: the assembler failed - the command was:\n  %s\n",
                         program_.c_str(), lastToolCommand.c_str());
            return false;
        }
        objects.push_back(obj);
        temporaryNames().push_back(obj);
    }

    std::string cmdfile = temporaryName(static_cast<int>(temporaries_.size()));
    cmdfile.replace(cmdfile.size() - 2, 2, ".cmd");
    {
        std::ofstream out(cmdfile.c_str());
        if (!out) {
            std::fprintf(stderr, "%s: cannot write %s\n", program_.c_str(), cmdfile.c_str());
            return false;
        }
        out << kTiLinkCommands;
    }
    temporaryNames().push_back(cmdfile);

    const std::string sep = hostIsWindows() ? "\\" : "/";
    std::vector<std::string> libraryDirs;
    const char *ti = std::getenv(program::env("TI").c_str());
    const char *tilib = std::getenv(program::env("TILIB").c_str());
    const bool tiNamed = (ti != nullptr && ti[0] != '\0') || (tilib != nullptr && tilib[0] != '\0');
    // **RTS6x, GRIDE's own runtime, as cpp11 links it** (1.14, the review of 2026-12-14: c90 asked TI's rts6740 of a
    // machine that has none): -rts= names it or asks for TI's; else RTS6X, or lib/tms6747 beside this program,
    // unless C90_TI or C90_TILIB names TI's.
    std::string ours, rts;
    if (rtsChoice_ != "ti") {
        std::string want = rtsChoice_;
        const char *env = std::getenv("RTS6X");
        if (want.empty() && !tiNamed && env != nullptr && env[0] != '\0') want = env;
        if (want.empty() && !tiNamed) {
            std::string beside = besideProgram(program_, ("lib" + sep + "tms6747" + sep + "rts6x.lib").c_str());
            if (!beside.empty()) want = beside.substr(0, beside.size() - std::strlen("rts6x.lib") - 1);
        }
        if (!want.empty()) {
            const bool named = want.size() > 4 && want.compare(want.size() - 4, 4, ".lib") == 0;
            const std::size_t cut = want.find_last_of("/\\");
            ours = named ? (cut == std::string::npos ? std::string(".") : want.substr(0, cut)) : want;
            rts = named ? want.substr(cut == std::string::npos ? 0 : cut + 1) : std::string("rts6x.lib");
            if (!fileExists(ours + sep + rts)) {
                std::fprintf(stderr, "%s: no %s in %s - -rts= names RTS6x's directory or its .lib, "
                                     "or -rts=ti asks for TI's rts6740\n", program_.c_str(), rts.c_str(), ours.c_str());
                return false;
            }
        }
    }
    if (!ours.empty()) {
        libraryDirs.push_back(ours);
    } else {
        if (ti != nullptr && ti[0] != '\0') libraryDirs.push_back(std::string(ti) + sep + "lib");
        if (tilib != nullptr && tilib[0] != '\0') libraryDirs.push_back(tilib);
        rts = "rts6740_elf.lib";
        for (const std::string &d : libraryDirs)
            if (fileExists(d + sep + "rts6740_elf_eh.lib")) rts = "rts6740_elf_eh.lib";
    }
    if (!quiet_)
        std::fprintf(stderr, "%s: linking against %s%s%s\n", program_.c_str(), ours.empty() ? "TI's " : "RTS6x, ",
                     ours.empty() ? rts.c_str() : (ours + sep + rts).c_str(), ours.empty() && libraryDirs.empty() ? ", on lnk6x's own search path" : "");

    std::string command = shellQuote(tiLinker()) + " -mv6740 --abi=eabi";
    for (const std::string &d : libraryDirs) command += " -i " + shellQuote(d);
    command += " " + shellQuote(cmdfile);
    for (const std::string &o : objects) command += " " + shellQuote(o);
    for (const std::string &o : alreadyObjects_) command += " " + shellQuote(o);
    command += " -l " + rts + " -o " + shellQuote(linkTo_);

    if (runTool(command) != 0) {
        std::fprintf(stderr, "%s: the linker failed - the command was:\n  %s\n",
                     program_.c_str(), command.c_str());
        if (ours.empty())
            std::fprintf(stderr, "  rts6740_elf.lib is TI's, under CCS's C6000 "
                                 "compiler directory: C90_TI names it, C90_TILIB a "
                                 "directory holding rts6740_elf_eh.lib, C90_LD the "
                                 "linker; -rts= names RTS6x in its place.\n");
        return false;
    }
    return true;
}

bool Driver::link() {
    if (targetIsTi()) return linkTi();
    std::string command;
    if (hostIsWindows()) {

        std::vector<std::string> objects;
        for (std::size_t k = 0; k < temporaries_.size(); k++) {
            const std::string &t = temporaries_[k];
            std::string obj = objectForTemporary(k);
            const std::string step = windowsAssemble(t, obj);
            if (runTool(step) != 0) {
                std::fprintf(stderr, "%s: the assembler failed - the command "
                                     "was:\n  %s\n", program_.c_str(),
                             lastToolCommand.c_str());
                noteWindowsToolchain(lastToolCommand);
                return false;
            }
            objects.push_back(obj);
            temporaryNames().push_back(obj);
        }

        command = shellQuote(hostLinker());
        command += " /nologo /subsystem:console /out:" + shellQuote(linkTo_);
        // -g's CodeView goes into a PDB beside the program, which is where cdb looks.
        if (debug_) command += " /debug";
        for (const std::string &o : objects) command += " " + shellQuote(o);
        for (const std::string &o : alreadyObjects_) command += " " + shellQuote(o);

        command += " libcmt.lib libucrt.lib libvcruntime.lib kernel32.lib"
                   " legacy_stdio_definitions.lib oldnames.lib";
    } else {
        command = shellQuote(hostCompiler());

        if (debug_) command += " -g";
        for (const std::string &t : temporaries_) command += " " + shellQuote(t);
        for (const std::string &o : alreadyObjects_) command += " " + shellQuote(o);
        command += " -o " + shellQuote(linkTo_);

        command += " -lm";
    }

    int rc = runTool(command);
    if (rc != 0) {
        std::fprintf(stderr, "%s: the assembler or linker failed - the command "
                             "was:\n  %s\n", program_.c_str(), command.c_str());
        noteWindowsToolchain(command);
        return false;
    }
    return true;
}

std::string Driver::assemblyNameFor(const std::string &source) {
    std::size_t dot = source.rfind('.');
    std::size_t slash = source.find_last_of('/');
    bool hasSuffix = dot != std::string::npos &&
                     (slash == std::string::npos || dot > slash);
    return hasSuffix ? source.substr(0, dot) + ".s" : source + ".s";
}

std::string Driver::objectNameFor(const std::string &source) const {
    std::size_t slash = source.find_last_of(hostIsWindows() ? "/\\" : "/");
    std::string base = slash == std::string::npos ? source
                                                  : source.substr(slash + 1);
    std::size_t dot = base.rfind('.');
    // .obj for the TI target, which is what asm6x and TI's tools call one
    return (dot == std::string::npos ? base : base.substr(0, dot)) +
           (targetIsTi() ? ".obj" : ".o");
}

bool Driver::parseArguments(int argc, char **argv) {
    std::vector<std::string> inputs;
    std::string output;

    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "-o") == 0) {
            if (++i == argc) {
                std::fprintf(stderr, "%s: -o needs a file name\n", argv[0]);
                return false;
            }
            output = argv[i];
        } else if (std::strncmp(argv[i], "-I", 2) == 0) {
            const char *dir = argv[i][2] != '\0' ? argv[i] + 2 : nullptr;
            if (!dir) {
                if (++i == argc) {
                    std::fprintf(stderr, "%s: -I needs a directory\n", argv[0]);
                    return false;
                }
                dir = argv[i];
            }
            searchPath_.push_back(dir);
        } else if (std::strncmp(argv[i], "-j", 2) == 0) {
            const char *n = argv[i][2] != '\0' ? argv[i] + 2 : nullptr;
            if (!n) {
                if (++i == argc) {
                    std::fprintf(stderr, "%s: -j needs a number\n", argv[0]);
                    return false;
                }
                n = argv[i];
            }
            char *end = nullptr;
            long value = std::strtol(n, &end, 10);
            if (*n == '\0' || (end && *end != '\0') || value < 1) {
                std::fprintf(stderr,
                    "%s: -j needs a positive number of jobs, not '%s'\n", argv[0], n);
                return false;
            }
            threads_ = static_cast<unsigned>(value);
        } else if (std::strncmp(argv[i], "-rts=", 5) == 0 && argv[i][5] != '\0') {
            rtsChoice_ = argv[i] + 5;
        } else if (std::strncmp(argv[i], "-masm=", 6) == 0) {
            const char *want = argv[i] + 6;
            if (std::strcmp(want, "gnu") == 0) {
                setWindowsAsmSyntax(WindowsAsm::Gnu);
            } else if (std::strcmp(want, "gnu-elf") == 0) {
                setWindowsAsmSyntax(WindowsAsm::GnuElf);
            } else if (std::strcmp(want, "masm") == 0 ||
                       std::strcmp(want, "intel") == 0) {
                setWindowsAsmSyntax(WindowsAsm::Masm);
            } else {
                std::fprintf(stderr,
                    "%s: -masm= takes 'masm', 'gnu' or 'gnu-elf', not '%s'\n", argv[0], want);
                return false;
            }
        } else if (std::strncmp(argv[i], "-arch", 5) == 0) {
            const char *name = argv[i][5] == '=' ? argv[i] + 6 : nullptr;
            if (!name) {
                if (++i == argc) {
                    std::fprintf(stderr, "%s: -arch needs a name - one of %s\n",
                                 argv[0], backendNames().c_str());
                    return false;
                }
                name = argv[i];
            }
            backend_ = findBackend(name);
            if (backend_ == nullptr) {
                std::fprintf(stderr, "%s: unknown architecture '%s' - one of %s\n",
                             argv[0], name, backendNames().c_str());
                return false;
            }
            if (!backend_->emits()) {
                std::fprintf(stderr, "%s: the %s backend is not written yet - it "
                             "knows what its types measure but has no instructions\n",
                             argv[0], backend_->name());
                return false;
            }
        } else if (std::strncmp(argv[i], "-D", 2) == 0 ||
                   std::strncmp(argv[i], "-U", 2) == 0) {
            bool undef = argv[i][1] == 'U';
            const char *text = argv[i][2] != '\0' ? argv[i] + 2 : nullptr;
            if (!text) {
                if (++i == argc) {
                    std::fprintf(stderr, "%s: -%c needs a name\n",
                                 argv[0], undef ? 'U' : 'D');
                    return false;
                }
                text = argv[i];
            }
            if (text[0] == '\0' || text[0] == '=') {
                std::fprintf(stderr, "%s: -%c needs a name before the '='\n",
                             argv[0], undef ? 'U' : 'D');
                return false;
            }
            addMacroEdit(text, undef);
        } else if (std::strcmp(argv[i], "-S") == 0) {
            assemblyOnly_ = true;
        } else if (std::strcmp(argv[i], "-E") == 0) {
            preprocessOnly_ = true;
        } else if (std::strcmp(argv[i], "--preproc_only") == 0 || std::strcmp(argv[i], "-ppo") == 0) {
            preprocessOnly_ = preprocessToFile_ = true;
        } else if (std::strcmp(argv[i], "-c") == 0) {
            objectOnly_ = true;
        } else if (std::strcmp(argv[i], "--version") == 0) {
            // The shape every program of the toolchain answers in (2026-11-12): its name, its number and what it
            // is, then the copyright on a line of its own. The banner before a compile is bannerLine(), as it was.
            std::printf("%s %s - ISO C 90 compiler\n\xC2\xA9" "2026 G. R. Akhtar\n", program::kName, cc1Version());
            answered_ = true;
            return false;
        } else if (std::strcmp(argv[i], "-time") == 0) {
            timing_ = true;
        } else if (std::strcmp(argv[i], "-O0") == 0) {
            optimize_ = 0;
        } else if (std::strcmp(argv[i], "-O1") == 0) {
            optimize_ = 1;
        } else if (std::strcmp(argv[i], "-O2") == 0) {
            optimize_ = 2;
        } else if (std::strcmp(argv[i], "-g") == 0) {
            debug_ = true;
        } else if (std::strcmp(argv[i], "-nologo") == 0) {
            quiet_ = true;
        } else if (argv[i][0] == '-' && argv[i][1] != '\0') {
            std::fprintf(stderr, "%s: unknown option %s\n", argv[0], argv[i]);
            return false;
        } else if (!expandPattern(argv[i], inputs)) {
            std::fprintf(stderr, "%s: no file matches %s\n", argv[0], argv[i]);
            return false;
        }
    }

    const std::size_t givenDirectories = searchPath_.size();
    standardIncludeDirectory(argv[0]);
    systemPath_.assign(searchPath_.begin() + static_cast<long>(givenDirectories), searchPath_.end());

    // **An object file is an input too** (1.14, as cpp11's since 1.97 - the review of 2026-12-14: c90 compiled
    // HELP.OBJ as C): .o .obj .a .lib in any case are handed to the link with everything this run produces.
    {
        std::vector<std::string> sources;
        for (std::size_t i = 0; i < inputs.size(); i++) {
            const std::string &in = inputs[i];
            const std::size_t dot = in.find_last_of('.');
            std::string ext = dot == std::string::npos ? std::string() : in.substr(dot);
            for (char &c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (ext == ".o" || ext == ".obj" || ext == ".a" || ext == ".lib") alreadyObjects_.push_back(in);
            else sources.push_back(in);
        }
        inputs.swap(sources);
        if (!alreadyObjects_.empty() && (assemblyOnly_ || objectOnly_)) {
            std::fprintf(stderr, "%s: %s was given with %s, and there is nothing to compile in it - an object file is an "
                                 "input to the link step only\n", argv[0], alreadyObjects_[0].c_str(), assemblyOnly_ ? "-S" : "-c");
            return false;
        }
    }

    if (inputs.empty() && alreadyObjects_.empty()) { usage(argv[0]); return false; }

    // **-E: each input as the preprocessor leaves it, and nothing compiled** (1.10; the user's "add a feature to
    // generate a preprocessed file", with CCS 7.4 for reference). On stdout, or in the file -o names; TI's spelling,
    // --preproc_only or -ppo, writes <name>.pp in the current directory as cl6x does, or where -o says.
    if (preprocessOnly_) {
        std::vector<std::string> sources;
        for (const std::string &in : inputs) if (!isAssemblyInput(in)) sources.push_back(in);
        if (sources.empty()) { std::fprintf(stderr, "%s: nothing to preprocess - the inputs are assembly\n", argv[0]); return false; }
        if (!output.empty() && sources.size() > 1) {
            std::fprintf(stderr, "%s: -o names a single output, but %zu inputs were given\n", argv[0], sources.size());
            return false;
        }
        for (const std::string &in : sources) {
            std::string to = output;
            if (to.empty() && preprocessToFile_) {
                const std::size_t slash = in.find_last_of("/\\");
                const std::string leaf = slash == std::string::npos ? in : in.substr(slash + 1);
                const std::size_t dot = leaf.rfind('.');
                to = (dot == std::string::npos || dot == 0 ? leaf : leaf.substr(0, dot)) + ".pp";
            }
            const Source src = Preprocessor(in, searchPath_, macrosFor()).systemDirectories(systemPath_).run();
            if (to.empty()) { std::fputs(src.text().c_str(), stdout); continue; }
            std::ofstream file(to.c_str(), std::ios::binary);
            if (!file) { std::fprintf(stderr, "%s: cannot write %s\n", argv[0], to.c_str()); return false; }
            file << src.text();
            if (!quiet_) std::fprintf(stderr, "%s\n", to.c_str());
        }
        answered_ = true;
        return false;
    }

    // **A C++ suffix is turned away by name, not by a parse error.** cc1 reads C; handed a .cpp
    // it used to lex `virtual`, `class` or `::` as ordinary C and stop with something like
    // "expected a type", which reads as a fault in the file rather than the file being the wrong language.
    // **The suffix in any case** (1.13, the user's 2026-12-10 "any such small/CAPS alternation ... taken care of"):
    // a Windows name is the same file in either case, so LIB.C is C and MAIN.CPP is C++, as cl and GRIDE's planner
    // read them - where 1.12 turned .C away as C++ (gcc's convention on a file system that tells the two apart) and
    // let .CPP through to be read as C.
    for (std::size_t k = 0; k < inputs.size(); ++k) {
        std::size_t dot = inputs[k].rfind('.');
        if (dot == std::string::npos) continue;
        const std::string written = inputs[k].substr(dot);
        std::string suffix = written;
        for (char &c : suffix) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (suffix == ".cpp" || suffix == ".cc" || suffix == ".cxx" || suffix == ".c++" ||
            suffix == ".hpp" || suffix == ".hh" || suffix == ".hxx") {
            std::fprintf(stderr,
                "%s: %s looks like C++ (%s), and %s compiles C, not C++ - "
                "compile it with cpp11\n",
                argv[0], inputs[k].c_str(), written.c_str(), program::kName);
            return false;
        }
    }

    if (debug_ && optimize_ > 0 && std::strcmp(backend_->name(), "tms6747") == 0) {
        std::fprintf(stderr, "%s: -g with -O is not supported yet for tms6747 - a line position is written at -O0 alone, "
                             "as cpp11 writes it; compile with -g alone\n", argv[0]);
        return false;
    }

    if (debug_ && !backend_->emitsLineTable()) {
        std::fprintf(stderr,
                     "%s: -g asks where each line of C went, and this compiler "
                     "writes no such thing for %s in the MASM spelling: MASM "
                     "carries no line table and ml64 builds none from it, and "
                     "a native Windows debugger wants CodeView. Add -masm=gnu, "
                     "whose COFF spelling clang assembles with CodeView, or "
                     "compile without -g.\n",
                     argv[0], backend_->name());
        return false;
    }

    if (assemblyOnly_ && objectOnly_) {
        std::fprintf(stderr, "%s: -S and -c ask for different things - -S stops "
                             "at assembly, -c goes one step further to an "
                             "object\n", argv[0]);
        return false;
    }

    if (assemblyOnly_) {
        if (!output.empty() && inputs.size() > 1) {
            std::fprintf(stderr,
                "%s: -o names a single output, but %zu inputs were given\n",
                argv[0], inputs.size());
            return false;
        }
        std::vector<std::string> outs;
        for (const std::string &in : inputs) {
            if (isAssemblyInput(in)) {
                std::fprintf(stderr, "%s: %s is assembly already - -S writes nothing for it\n", argv[0], in.c_str());
                outs.push_back(in);
                continue;
            }
            if (!output.empty()) jobs_.push_back(Job{ in, output });
            else if (toStdout_)  jobs_.push_back(Job{ in, "" });
            else                 jobs_.push_back(Job{ in, assemblyNameFor(in) });
            outs.push_back(jobs_.back().output);
        }
        return distinctOutputs(argv[0], inputs, outs);
    }

    if (backend_ != &defaultBackend() && !targetIsTi()) {
        std::fprintf(stderr,
            "%s: cannot assemble %s code on this machine, which is %s - use -S "
            "to write the assembly and take it there\n",
            argv[0], backend_->name(), defaultBackend().name());
        return false;
    }

    if (objectOnly_ && !output.empty() && inputs.size() > 1) {
        std::fprintf(stderr,
            "%s: -o names a single object, but %zu inputs were given\n",
            argv[0], inputs.size());
        return false;
    }

    if (!objectOnly_)
        linkTo_ = !output.empty() ? output
                : (hostIsWindows() && !targetIsTi() ? "a.exe" : "a.out");

    for (std::size_t i = 0; i < inputs.size(); i++) {
        if (isAssemblyInput(inputs[i])) {
            // assembled as it is, with the .s of what is compiled; the file is the caller's and stays
            temporaries_.push_back(inputs[i]);
            given_.push_back(true);
            if (objectOnly_) objects_.push_back(output.empty() ? objectNameFor(inputs[i]) : output);
            continue;
        }
        std::string temp = temporaryName(static_cast<int>(i));
        temporaries_.push_back(temp);
        given_.push_back(false);
        temporaryNames().push_back(temp);
        jobs_.push_back(Job{ inputs[i], temp });
        if (objectOnly_) objects_.push_back(output.empty()
                                            ? objectNameFor(inputs[i]) : output);
    }
    return !objectOnly_ || distinctOutputs(argv[0], inputs, objects_);
}

bool Driver::compile(const Job &job) {
    using Clock = std::chrono::steady_clock;
    auto ms = [](Clock::time_point a, Clock::time_point b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };

    const Target &target = backend_->target();
    TypeTable types;

    auto t0 = Clock::now();
    Source src = Preprocessor(job.input, searchPath_, macrosFor()).systemDirectories(systemPath_).run();
    // **The preprocessed text beside a compile** (1.10): where GRIDE_PREPROCESS_DIR names a folder, <name>.pp is
    // written there and the compile goes on - cl6x's --preproc_with_compile. An outlook's "Preprocess File" is a
    // compile of the one file with the variable set, so the text is what this compile, with the project's own
    // options, read.
    if (const char *ppDir = std::getenv("GRIDE_PREPROCESS_DIR")) {
        if (ppDir[0] != '\0') {
            const std::size_t slash = job.input.find_last_of("/\\");
            const std::string leaf = slash == std::string::npos ? job.input : job.input.substr(slash + 1);
            const std::size_t dot = leaf.rfind('.');
            const std::string to = std::string(ppDir) + "/" + (dot == std::string::npos || dot == 0 ? leaf : leaf.substr(0, dot)) + ".pp";
            std::ofstream pp(to.c_str(), std::ios::binary);
            if (pp) pp << src.text();
            else std::fprintf(stderr, "%s: cannot write %s\n", program_.c_str(), to.c_str());
        }
    }
    auto t1 = Clock::now();

    std::vector<Token> tokens = Lexer(src).tokenize();
    auto t2 = Clock::now();

    Parser parser(src, std::move(tokens), types, target,
                  backend_->abi().structReturnLimit,
                  backend_->abi().aggregatesByReference,
                  backend_->abi().homogeneousFloatAggregates);
    parser.setTi(targetIsTi());
    Program program = parser.parse();
    program.codeSections = src.codeSections;
    auto t3 = Clock::now();

    bool ok = true;
    if (job.output.empty()) {
        std::unique_ptr<CodeGen> gen = backend_->codegen(std::cout);
        gen->setOptimize(optimize_);
        if (debug_) gen->setLineSource(&src, workingDirectory());
        gen->run(program);
    } else {
        std::ofstream file(job.output);
        if (!file) {
            std::fprintf(stderr, "%s: cannot write %s\n", program_.c_str(),
                         job.output.c_str());
            return false;
        }
        std::unique_ptr<CodeGen> gen = backend_->codegen(file);
        gen->setOptimize(optimize_);
        if (debug_) gen->setLineSource(&src, workingDirectory());
        gen->run(program);
    }
    auto t4 = Clock::now();

    if (timing_) {
        double read = ms(t0, t1), lex = ms(t1, t2), parse = ms(t2, t3), gen = ms(t3, t4);
        double all = ms(t0, t4);
        std::fprintf(stderr,
            "%s: read+pp %.2f  lex %.2f  parse %.2f  codegen %.2f  total %.2f ms"
            "   (front end %.0f%%)\n",
            job.input.c_str(), read, lex, parse, gen, all,
            all > 0 ? 100.0 * (read + lex + parse) / all : 0.0);
    }
    return ok;
}

unsigned Driver::availableCores() {
#ifdef __linux__
    cpu_set_t allowed;
    CPU_ZERO(&allowed);
    if (sched_getaffinity(0, sizeof allowed, &allowed) == 0) {
        std::vector<std::pair<long, long>> cores;
        for (int cpu = 0; cpu < CPU_SETSIZE; cpu++) {
            if (!CPU_ISSET(cpu, &allowed)) continue;
            std::string base = "/sys/devices/system/cpu/cpu" +
                               std::to_string(cpu) + "/topology/";
            std::ifstream pkgFile(base + "physical_package_id");
            std::ifstream coreFile(base + "core_id");
            long pkg = 0, core = cpu;
            if (!(pkgFile >> pkg) || !(coreFile >> core)) { pkg = 0; core = cpu; }

            std::pair<long, long> id(pkg, core);
            bool seen = false;
            for (const std::pair<long, long> &k : cores)
                if (k == id) { seen = true; break; }
            if (!seen) cores.push_back(id);
        }
        if (!cores.empty()) return static_cast<unsigned>(cores.size());
    }
#endif
    unsigned n = std::thread::hardware_concurrency();
    return n != 0 ? n : 1;
}

unsigned Driver::threadCount() const {
    if (threads_ == 1) return 1;

    unsigned want;
    if (threads_ != 0) {
        want = threads_;
    } else {
        if (jobs_.size() < kThreadFrom) return 1;
        want = availableCores();
    }
    if (want > jobs_.size()) want = static_cast<unsigned>(jobs_.size());
    return want < 1 ? 1 : want;
}

bool Driver::runJobs() {
    unsigned n = threadCount();

    if (timing_)
        std::fprintf(stderr, "%s: %zu jobs on %u thread%s\n", program_.c_str(),
                     jobs_.size(), n, n == 1 ? "" : "s");

    if (n <= 1) {
        for (const Job &job : jobs_)
            if (!compile(job)) return false;
        return true;
    }

    std::atomic<std::size_t> next{0};
    std::atomic<bool> ok{true};

    std::vector<std::thread> pool;
    pool.reserve(n);
    for (unsigned t = 0; t < n; t++) {
        pool.emplace_back([this, &next, &ok] {
            for (;;) {
                std::size_t i = next.fetch_add(1);
                if (i >= jobs_.size()) return;
                if (!compile(jobs_[i])) { ok.store(false); return; }
            }
        });
    }
    for (std::thread &t : pool) t.join();
    return ok.load();
}

std::vector<std::string> Driver::produced() const {
    std::vector<std::string> out;
    if (assemblyOnly_) {
        if (!toStdout_)
            for (const Job &job : jobs_) out.push_back(job.output);
    } else if (objectOnly_) {
        out = objects_;
    } else {
        out.push_back(linkTo_);
    }
    return out;
}

int Driver::run(int argc, char **argv) {
    program_ = argv[0];

    int inputs = 0;
    bool sawO = false, sawS = false;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "-o") == 0) { sawO = true; i++; }
        else if (std::strcmp(argv[i], "-I") == 0) i++;
        else if (std::strcmp(argv[i], "-j") == 0) i++;
        else if (std::strcmp(argv[i], "-arch") == 0) i++;
        else if (std::strcmp(argv[i], "-D") == 0) i++;
        else if (std::strcmp(argv[i], "-U") == 0) i++;
        else if (std::strcmp(argv[i], "-S") == 0) sawS = true;
        else if (argv[i][0] != '-') inputs++;
    }
    toStdout_ = (sawS && inputs == 1 && !sawO);

    // **A question answered is not a failure.** --version leaves with 0 and a bad argument with 1; both used to be 1.
    if (!parseArguments(argc, argv)) return answered_ ? 0 : 1;

    // **Before each compile, once the arguments are known good.** cxx1 prints its banner the same way; -nologo omits it.
    saysDone_ = !quiet_;
    if (!quiet_) std::fprintf(stderr, "%s\n", bannerLine());

    std::atexit([] {
        std::vector<std::string> &names = temporaryNames();
        for (const std::string &t : names) std::remove(t.c_str());
        names.clear();
    });

    if (!runJobs()) { removeTemporaries(); return 1; }
    if (assemblyOnly_) return 0;

    bool ok = objectOnly_ ? assembleObjects() : link();
    removeTemporaries();
    return ok ? 0 : 1;
}
