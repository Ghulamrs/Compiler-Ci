# c90's own tests (2026-12-14; Fable 5.2's review of everything since Setup 1.10.23 found none in the tree): what c90
# 1.12 to 1.14 changed, built and run on Windows (masm and link beside c90) and on the C6747 (asm6x, lnk6x and RTS6x
# beside c90, run on sim6747), each program's output compared with cases\<name>.expected - the output Microsoft's cl
# gave for the same C.
#   forms     the C90 forms c90 1.13 took: a name in its own initialiser, `int f();`, a K&R definition
#   redefine  c90 1.14's warnings for a macro defined again - the program's own twice, the program's after the
#             library's, the library's after the program's - and the later definition taken
#   objects   an upper-case .C is C (1.13), and a .OBJ is a link input (1.14)
#   suffix    a .CPP is refused by name (1.13)
#   inline    inline, __inline and __inline__ in C (1.15), with the U-Boot line that stopped on it
#   funcaddr  &f, f a function, is the same pointer as f (1.16): example(&myFcn) as example(myFcn)
#   review17  what Fable 5.2's review of 2026-12-15 found (1.17): old-style parameters converted on entry, `()` in
#             pointers, typedefs and members, a function-typed parameter, &*pf, a static in its own initialiser,
#             (int *)0x1000 + 4 as a static initialiser
#   implicitint  C90's implicit int taken with a warning, as TI's cl6x takes it (1.18): static x, const k, y;, f(a),
#             a member, a typedef, locals
#   inline2   an inline definition in a header two files include links (1.17), and a static function of one name
#             in each file is each file's own
#   refused   inline on an object refused, & of a function's address refused, a macro again against a -D said (1.17)
#   review18  what the full-scale audit of 2026-12-16 found (1.19), at -O0 and -O2: a long long or double assigned to
#             an element whose address takes a double or a long long, and C names that are registers' (a4, B3, b15, A0)
#   audit     the full-scale audit of 2026-12-16's reproducers for c90 (cases\audit.tsv, files in cases\audit\): each row
#             names its files, targets, levels and what is expected - "output" (cl's, in <name>.expected), "refused
#             /regex/" (an error that says so), "warned /regex/;/regex/" (built, each warning said, and cl's output when
#             there is a <name>.expected). Its state is "pass", or "known <WP>" for a fault not yet mended: such a row
#             is reported as "known" and not counted while it fails, and counted as a failure ("NOW PASSES") once it
#             passes - the package that mends it sets its state to pass.
#   frontend20  the audit's front-end refusals (1.20, mending plan WP2.1), at -O0 and -O2: a tag declared again in a
#             block, (int)3.9 as an integer constant, #if 2 || 1 / 0, restrict, trigraphs, and a file of tables alone
#             (frontend20tab.c) linked with it; a member declared twice and #if 0 || 1 / 0 refused; an empty file a
#             warning; 3000 nested parentheses or blocks refused by name, 1000 and a sum of 200,000 terms built.
#             After the review of WP2.1: a tag named in a block before it is defined there, a run of labels, 5000
#             case labels in a row built and run, a sum of 300,000 terms refused by name, `int restrict x;` refused
#             with the note
#   codegen21  the audit's code-generation refusals (1.21, mending plan WP2.2), at -O0 and -O2: arr->m, postfix ++ and
#             -- on bit-fields, a member of a struct an assignment, a comma or a ?: gives, <stdbool.h> and <iso646.h>,
#             and frames of 20 KB eight deep in the 1 MB stack; & of an assignment and of a struct value's member
#             refused, and on the C6747 a call of an interrupt function made before #pragma INTERRUPT names it.
#             After the review of WP2.2: the stack below a program with sections over 1 MB (codegen21stack.c, addresses
#             compared), and a call of an interrupt function in five spellings (codegen21isr.c: the word, __interrupt,
#             (f)(), (*f)(), (&f)() before the pragma) refused for the C6747, built and run for Windows
#   asmwords  names that are words ml64 reserves (1.22, mending plan WP2.4), functions and objects, at -O0 and -O2 on
#             both targets, as cl's; on Windows xmm0 as a name refused by name (asmwordsreg.c: xmm0-xmm15 alone, as the
#             user decided question Q3), and xmm15, the last of them (asmwordsreg15.c); on the C6747 both built.
#             After the review of WP2.4, on Windows and through both assemblers - c90's own line (ml64) and the IDE's
#             (c90 -S, then GRIDE's masm, Release's and Debug's options): such names defined in one file and used in
#             another (asmwords2a.c, asmwords2b.c: frame, setp, lock, jnz); words the first list missed, _bss and
#             section (asmwords3.c); and, for masm, option in two spellings (asmwordsopt.c). After the user's answer to
#             Q3: the names of the other register families - k1, ymm2, cr0, zmm31, xmm16, dr7, mm1, tmm0, bnd1 - and
#             tr3, which is no word of ml64's and builds as the ordinary name it is,
#             defined in one file and used in another, through both assemblers (asmwordsreg2a.c, asmwordsreg2b.c)
#   warnings25  c90 1.25's three warnings (mending plan WP2.12, the audit's C21), at -O0 and -O2: each line of
#             warnings25.c marked "warns" gets its warning - control reaching the end of a function that returns a
#             value, a plain '=' as a condition, a constant its initialiser's object cannot hold - and no other line
#             any; warnings25clean.c, what looks like them (an endless loop, exit, abort, longjmp, a goto, a switch
#             with a default, doubled parentheses, +=, 255 into char, a cast, main, implicit int), none; both as cl's
#   trigraph26  c90 1.26: trigraphs in comments are replaced but draw no warning (trigraph26.c, the user's
#             `// count down timer if required(??)` among them); a ??/ ending a // comment's line still does, and the
#             next line is the comment's (trigraph26splice.c prints 1, as C90 and TI's cl6x have it; cl prints 2)
#   semicolon26  c90 1.26: a ';' on its own at file scope - what an empty macro leaves of `INIT_STRA(...);` - built
#   header28  c90 1.28: a C library function called undeclared has its header named - memcpy <string.h>, abs <stdlib.h>;
#             the program's own (ours) is still "declare it, or include its header" (header28.c)
#   regs30    c90 1.30, locals in registers, at -O0, -O1 and -O2 on both targets: regs30a.c (integer, pointer, char and
#             short locals, parameters in registers and on the stack, addresses taken, setjmp, recursion) and regs30b.c
#             (structs by value, bit-fields, every index type, loops left every way, compound assignment, calls through
#             pointers, a variadic function, _alloca, division by powers of two), each as cl prints it
#   pragmasection  DATA_SECTION and CODE_SECTION ignored with a warning that says where the object goes instead - the
#             section c90 gives it, which the linker command file places - and not that every section is in one memory
# A program that cannot be started ("Access is denied" - the machine's antivirus) or that has gone after its build is
# built and run once more; if that fails the same way it is reported "blocked (antivirus?)", not as a wrong output
# (the audit, C27). -SelfTest proves it: a program locked against execution must come out blocked.
# Run from any folder: run-c90.ps1 [-Bin <folder with c90.exe and its tools>] [-Only <regex on the audit's names>]
# [-SelfTest]. Exits 1 on any failure.
param(
    [string]$Bin = (Join-Path $PSScriptRoot "..\..\..\..\GRIDEd\x64\Release"),
    [string]$Out = (Join-Path $env:TEMP "c90-tests"),
    [string]$Only = "",
    [switch]$SelfTest
)
$Bin = (Resolve-Path $Bin).Path
$cases = Join-Path $PSScriptRoot "cases"
if (Test-Path $Out) { Remove-Item $Out -Recurse -Force }
New-Item -ItemType Directory -Force $Out | Out-Null
$c90 = Join-Path $Bin "c90.exe"
$sim = Join-Path $Bin "sim6747.exe"
$failed = 0; $known = 0; $blocked = 0

function Say([bool]$ok, [string]$what, [string]$detail = "") {
    if ($ok) { "ok    $what" } else { "FAIL  $what"; if ($detail) { "      $detail" }; $script:failed++ }
}
function Run([string]$exe, [string[]]$arguments) {
    if ($exe -eq $c90) { $script:lastBuild = $arguments }     # what built the program, should it have to be built again
    try { $o = & $exe @arguments 2>&1 | ForEach-Object { "$_" }; $code = $LASTEXITCODE }
    catch { $o = @("$_"); $code = -998 }                      # it could not be started
    return @{ Code = $code; Text = ($o -join "`n") }
}
# A program run once more when it could not be started or has gone (the antivirus), and "blocked (antivirus?)" when
# that fails the same way.
function Guarded([string]$file, [scriptblock]$start) {
    for ($try = 1; ; $try++) {
        if (-not (Test-Path $file) -and $script:lastBuild) { Run $c90 $script:lastBuild | Out-Null }
        if (-not (Test-Path $file)) { $r = @{ Code = -997; Text = "the program has gone" } }
        else { $r = & $start }
        if (-not ($r.Code -eq -997 -or $r.Code -eq -998 -or ($r.Code -ne 0 -and $r.Text -match 'Access is denied'))) { return $r }
        if ($try -ge 2) { $script:blocked++; return @{ Code = -997; Text = "blocked (antivirus?): $($r.Text)" } }
        Start-Sleep -Seconds 2
    }
}
if ($SelfTest) {
    $w = Join-Path $Out "selftest"; New-Item -ItemType Directory -Force $w | Out-Null
    $exe = Join-Path $w "forms.exe"
    $b = Run $c90 @("-nologo", (Join-Path $cases "forms.c"), "-o", $exe)
    if ($b.Code -ne 0) { "self-test: forms.c did not build: $($b.Text)"; exit 1 }
    & icacls $exe /deny "$($env:USERNAME):(RX)" | Out-Null
    $r = Guarded $exe { Run $exe @() }
    & icacls $exe /remove:d "$($env:USERNAME)" | Out-Null
    "self-test: a program locked against execution: $($r.Text.Split("`n")[0])"
    if ($r.Text -like "blocked (antivirus?)*") { "self-test: as it should be"; exit 0 } else { "self-test: FAILED - a locked program must be blocked"; exit 1 }
}
function Expected([string]$name) { ((Get-Content (Join-Path $cases "$name.expected")) -join "`n").TrimEnd() }

foreach ($target in "windows", "tms6747") {
    $arch = if ($target -eq "tms6747") { @("-arch", "tms6747") } else { @() }
    $ext = if ($target -eq "tms6747") { ".out" } else { ".exe" }
    $w = Join-Path $Out $target
    New-Item -ItemType Directory -Force $w | Out-Null
    function Program([string]$file) {
        if ($target -eq "tms6747") { $r = Guarded $file { Run $sim @("--run", $file) } } else { $r = Guarded $file { Run $file @() } }
        return $r.Text.TrimEnd()
    }

    # forms
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "forms.c"), "-o", (Join-Path $w "forms$ext")))
    Say ($b.Code -eq 0) "$target forms: built" $b.Text
    if ($b.Code -eq 0) { $got = Program (Join-Path $w "forms$ext"); Say ($got -eq (Expected "forms")) "$target forms: as cl's" "got: $got" }

    # redefine: the three warnings, and the later definitions taken
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "redefine.c"), "-o", (Join-Path $w "redefine$ext")))
    Say ($b.Code -eq 0) "$target redefine: built" $b.Text
    Say ($b.Text -match "'LIMIT' is a macro already, defined differently") "$target redefine: the program's own two said" $b.Text
    Say ($b.Text -match "'EOF' is defined again here, by a header of the library's") "$target redefine: the library's after the program's said" $b.Text
    Say ($b.Text -match "'NULL' was defined differently at .*a header of the library's") "$target redefine: the program's after the library's said" $b.Text
    if ($b.Code -eq 0) { $got = Program (Join-Path $w "redefine$ext"); Say ($got -eq (Expected "redefine")) "$target redefine: as cl's" "got: $got" }

    # objects: HELP.C to HELP.OBJ, then MAIN.C with HELP.OBJ
    $obj = Join-Path $w "HELP.OBJ"
    $b = Run $c90 ($arch + @("-nologo", "-c", (Join-Path $cases "HELP.C"), "-o", $obj))
    Say ($b.Code -eq 0 -and (Test-Path $obj)) "$target objects: HELP.C compiled as C" $b.Text
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "MAIN.C"), $obj, "-o", (Join-Path $w "main$ext")))
    Say ($b.Code -eq 0) "$target objects: HELP.OBJ linked, not compiled" $b.Text
    if ($b.Code -eq 0) { $got = Program (Join-Path $w "main$ext"); Say ($got -eq (Expected "objects")) "$target objects: as cl's" "got: $got" }

    # inline
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "inline.c"), "-o", (Join-Path $w "inline$ext")))
    Say ($b.Code -eq 0) "$target inline: built" $b.Text
    if ($b.Code -eq 0) { $got = Program (Join-Path $w "inline$ext"); Say ($got -eq (Expected "inline")) "$target inline: as cl's" "got: $got" }

    # funcaddr
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "funcaddr.c"), "-o", (Join-Path $w "funcaddr$ext")))
    Say ($b.Code -eq 0) "$target funcaddr: built" $b.Text
    if ($b.Code -eq 0) { $got = Program (Join-Path $w "funcaddr$ext"); Say ($got -eq (Expected "funcaddr")) "$target funcaddr: as cl's" "got: $got" }
    # implicitint
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "implicitint.c"), "-o", (Join-Path $w "implicitint$ext")))
    Say ($b.Code -eq 0) "$target implicitint: built" $b.Text
    Say ($b.Text -match "this declaration has no type - C90 reads it as 'int'") "$target implicitint: the warning said" $b.Text
    if ($b.Code -eq 0) { $got = Program (Join-Path $w "implicitint$ext"); Say ($got -eq (Expected "implicitint")) "$target implicitint: as cl's" "got: $got" }
    # review17
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "review17.c"), "-o", (Join-Path $w "review17$ext")))
    Say ($b.Code -eq 0) "$target review17: built" $b.Text
    if ($b.Code -eq 0) { $got = Program (Join-Path $w "review17$ext"); Say ($got -eq (Expected "review17")) "$target review17: as cl's" "got: $got" }
    # review18, at both levels
    foreach ($lv in "-O0", "-O2") {
        $b = Run $c90 ($arch + @("-nologo", $lv, (Join-Path $cases "review18.c"), "-o", (Join-Path $w "review18$lv$ext")))
        Say ($b.Code -eq 0) "$target review18 $($lv): built" $b.Text
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "review18$lv$ext"); Say ($got -eq (Expected "review18")) "$target review18 $($lv): as cl's" "got: $got" }
    }
    # fast31t: the C6747 at -O1 and -O2 (after 1.30) - doubles, long longs and floats in register pairs (a); loops of
    # every trip count, read-backs, strides, scans, switches, calls and recursion (b); switches and chains of tests (c);
    # calls, returns and functions with no frame (d); assignments under an `if` with no else, in loops (e); and one
    # written apart from the work, as cl prints it: switches with arms that fall through and return, ifs whose test
    # changes what is tested, more doubles and long longs than pairs, calls among calls, fabs, setjmp, carry loops (f);
    # loops that keep a double, a float, a long long and an int at once - pairs and single registers side by side in
    # the pipelined loops, where a float was stored a cycle after a double's low word had landed on it (g) - at all
    # three levels
    foreach ($name in "fast31ta", "fast31tb", "fast31tc", "fast31td", "fast31te", "fast31tf", "fast31tg") { foreach ($lv in "-O0", "-O1", "-O2") {
        $b = Run $c90 ($arch + @("-nologo", $lv, (Join-Path $cases "$name.c"), "-o", (Join-Path $w "$name$lv$ext")))
        Say ($b.Code -eq 0) "$target $name $($lv): built" $b.Text
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "$name$lv$ext"); Say ($got -eq (Expected $name)) "$target $name $($lv): as cl's" "got: $got" }
    } }
    # regs30: locals in registers (1.30), at all three levels
    foreach ($name in "regs30a", "regs30b") { foreach ($lv in "-O0", "-O1", "-O2") {
        $b = Run $c90 ($arch + @("-nologo", $lv, (Join-Path $cases "$name.c"), "-o", (Join-Path $w "$name$lv$ext")))
        Say ($b.Code -eq 0) "$target $name $($lv): built" $b.Text
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "$name$lv$ext"); Say ($got -eq (Expected $name)) "$target $name $($lv): as cl's" "got: $got" }
    } }
    # fast31x: x86-64's faster code after 1.30 (float and double locals in registers; small functions in place; loops
    # several elements a turn), at all three levels, each as cl /Od prints it
    foreach ($name in @(Get-ChildItem (Join-Path $cases "fast31x*.c") | ForEach-Object { $_.BaseName })) { foreach ($lv in "-O0", "-O1", "-O2") {
        $b = Run $c90 ($arch + @("-nologo", $lv, (Join-Path $cases "$name.c"), "-o", (Join-Path $w "$name$lv$ext")))
        Say ($b.Code -eq 0) "$target $name $($lv): built" $b.Text
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "$name$lv$ext"); Say ($got -eq (Expected $name)) "$target $name $($lv): as cl's" "got: $got" }
    } }
    # frontend20, at both levels, with a file of tables alone
    foreach ($lv in "-O0", "-O2") {
        $b = Run $c90 ($arch + @("-nologo", $lv, (Join-Path $cases "frontend20.c"), (Join-Path $cases "frontend20tab.c"), "-o", (Join-Path $w "frontend20$lv$ext")))
        Say ($b.Code -eq 0) "$target frontend20 $($lv): built" $b.Text
        Say ($b.Text -match "9 trigraphs in this file") "$target frontend20 $($lv): the trigraphs said" $b.Text
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "frontend20$lv$ext"); Say ($got -eq (Expected "frontend20")) "$target frontend20 $($lv): as cl's" "got: $got" }
    }
    # trigraph26 (c90 1.26): trigraphs in comments replaced without a warning; a ??/ ending a // comment's line warned
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "trigraph26.c"), "-o", (Join-Path $w "trigraph26$ext")))
    Say ($b.Code -eq 0 -and $b.Text -notmatch "trigraph") "$target trigraph26: those in comments not warned" $b.Text
    if ($b.Code -eq 0) { $got = Program (Join-Path $w "trigraph26$ext"); Say ($got -eq (Expected "trigraph26")) "$target trigraph26: as cl's" "got: $got" }
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "trigraph26splice.c"), "-o", (Join-Path $w "trigraph26splice$ext")))
    Say ($b.Code -eq 0 -and $b.Text -match "1 trigraph in this file") "$target trigraph26splice: a ??/ ending a // line warned" $b.Text
    if ($b.Code -eq 0) { $got = Program (Join-Path $w "trigraph26splice$ext"); Say ($got -eq (Expected "trigraph26splice")) "$target trigraph26splice: the next line in the comment" "got: $got" }
    # semicolon26 (c90 1.26): a ';' on its own at file scope passed over
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "semicolon26.c"), "-o", (Join-Path $w "semicolon26$ext")))
    Say ($b.Code -eq 0) "$target semicolon26: a ';' alone at file scope built" $b.Text
    if ($b.Code -eq 0) { $got = Program (Join-Path $w "semicolon26$ext"); Say ($got -eq (Expected "semicolon26")) "$target semicolon26: as cl's" "got: $got" }
    # header28 (c90 1.28): the undeclared library function's header named
    $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $cases "header28.c"), "-o", (Join-Path $w "header28.s")))
    Say ($b.Code -eq 0 -and $b.Text -match "'memcpy' is called.*include <string\.h>" -and $b.Text -match "'abs' is called.*include <stdlib\.h>" -and
         $b.Text -match "'ours' is called.*or include its header") "$target header28: the library's headers named" $b.Text
    # pragmasection: TI's placement pragmas ignored, and the warning says where the object goes instead
    $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $cases "pragmasection.c"), "-o", (Join-Path $w "pragmasection.s")))
    # 1.29: on the C6747 CODE_SECTION is honoured - f's code in .text:f, its unwind entry in .c6xabi.exidx:.text:f, no warning
    if ($target -eq "tms6747") {
        $s = if ($b.Code -eq 0) { Get-Content (Join-Path $w "pragmasection.s") -Raw } else { "" }
        Say ($b.Code -eq 0 -and $b.Text -match "object stays in the section c90 gives it \(\.bss, \.data or \.const\)" -and
             $b.Text -notmatch "CODE_SECTION" -and $s -match '\.sect\s+"\.text:f"\s*\r?\n(\s*\.global\s+f\s*\r?\n)?f:' -and
             $s -match '\.sect\s+"\.c6xabi\.exidx:\.text:f"') "$target pragmasection: CODE_SECTION honoured, DATA_SECTION said" ($b.Text + $s)
    } else {
        Say ($b.Code -eq 0 -and $b.Text -match "object stays in the section c90 gives it \(\.bss, \.data or \.const\)" -and
             $b.Text -match "function stays in \.text, which the linker command file places" -and $b.Text -notmatch "one memory") "$target pragmasection: the warnings say where" $b.Text
    }
    $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $cases "frontend20bad.c"), "-o", (Join-Path $w "frontend20bad.s")))
    Say ($b.Code -ne 0 -and $b.Text -match "member 'r' is declared twice in struct S") "$target frontend20: a member declared twice refused" $b.Text
    $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $cases "frontend20if.c"), "-o", (Join-Path $w "frontend20if.s")))
    Say ($b.Code -ne 0 -and $b.Text -match "division by zero in this condition") "$target frontend20: #if 0 || 1 / 0 refused" $b.Text
    Set-Content -Path (Join-Path $w "empty.c") -Value "" -NoNewline
    $b = Run $c90 ($arch + @("-nologo", "-c", (Join-Path $w "empty.c"), "-o", (Join-Path $w "empty.obj")))
    Say ($b.Code -eq 0 -and $b.Text -match "this file declares nothing") "$target frontend20: an empty file a warning only" $b.Text
    # nesting (C6): 3000 parentheses and 3000 blocks refused by name, 1000 parentheses and a sum of 200,000 terms built
    $deep = @{ "pp1000" = "int main(void) { return " + ("(" * 1000) + "0" + (")" * 1000) + "; }";
               "pp3000" = "int main(void) { return " + ("(" * 3000) + "0" + (")" * 3000) + "; }";
               "bb3000" = "int main(void) { " + ("{" * 3000) + ("}" * 3000) + " return 0; }";
               "sum200k" = "int a = 0; int main(void) { return " + ("a + " * 200000) + "a; }" }
    $caseRun = New-Object System.Text.StringBuilder
    foreach ($i in 1..5000) { [void]$caseRun.Append("case $($i): ") }
    $deep["case5000"] = "int f(int a) { switch (a) { " + $caseRun.ToString() + "return 1; } return 0; } int main(void) { return f(5000) * 2 + f(0) - 2; }"
    $deep["sum300k"] = "int a = 0; int main(void) { return " + ("a + " * 300000) + "a; }"
    foreach ($k in $deep.Keys) { Set-Content -Path (Join-Path $w "$k.c") -Value $deep[$k] }
    foreach ($k in "pp3000", "bb3000") {
        $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $w "$k.c"), "-o", (Join-Path $w "$k.s")))
        Say ($b.Code -eq 1 -and $b.Text -match "nested more than 2048 levels deep") "$target nesting: $k refused with the message" $b.Text
    }
    $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $w "sum300k.c"), "-o", (Join-Path $w "sum300k.s")))
    Say ($b.Code -eq 1 -and $b.Text -match "a chain of more than 250000 operators") "$target nesting: sum300k refused with the message" $b.Text
    Set-Content -Path (Join-Path $w "restrictx.c") -Value "int restrict x;"
    $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $w "restrictx.c"), "-o", (Join-Path $w "restrictx.s")))
    Say ($b.Code -eq 1 -and $b.Text -match "expected ';'" -and $b.Text -match "c90 takes it just after a '\*'") "$target frontend20: int restrict x; refused with the note" $b.Text
    foreach ($k in "pp1000", "sum200k", "case5000") {
        $b = Run $c90 ($arch + @("-nologo", (Join-Path $w "$k.c"), "-o", (Join-Path $w "$k$ext")))
        Say ($b.Code -eq 0) "$target nesting: $k built" $b.Text
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "$k$ext"); Say ($got -eq "") "$target nesting: $k ran" "got: $got" }
    }
    # inline2: two files, one header
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "inlineA.c"), (Join-Path $cases "inlineB.c"), "-o", (Join-Path $w "inline2$ext")))
    Say ($b.Code -eq 0) "$target inline2: built and linked" $b.Text
    if ($b.Code -eq 0) { $got = Program (Join-Path $w "inline2$ext"); Say ($got -eq (Expected "inline2")) "$target inline2: as cl's" "got: $got" }
    # refused
    $b = Run $c90 ($arch + @("-nologo", "-DLEVEL=1", "-S", (Join-Path $cases "refused.c"), "-o", (Join-Path $w "refused.s")))
    Say ($b.Code -ne 0 -and $b.Text -match "'LEVEL' is a macro already, defined differently by the compiler or the command line") "$target refused: a -D defined again said" $b.Text
    Say ($b.Text -match "'inline' is for a function, and this declares no function") "$target refused: inline on an object" $b.Text
    $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $cases "refused2.c"), "-o", (Join-Path $w "refused2.s")))
    Say ($b.Code -ne 0 -and $b.Text -match "of a function's address") "$target refused: & of a function's address" $b.Text
    # codegen21, at both levels
    foreach ($lv in "-O0", "-O2") {
        $b = Run $c90 ($arch + @("-nologo", $lv, (Join-Path $cases "codegen21.c"), "-o", (Join-Path $w "codegen21$lv$ext")))
        Say ($b.Code -eq 0) "$target codegen21 $($lv): built" $b.Text
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "codegen21$lv$ext"); Say ($got -eq (Expected "codegen21")) "$target codegen21 $($lv): as cl's" "got: $got" }
    }
    $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $cases "codegen21addr.c"), "-o", (Join-Path $w "codegen21addr.s")))
    Say ($b.Code -ne 0 -and $b.Text -match "an assignment or a comma is not an lvalue") "$target codegen21: & of an assignment refused" $b.Text
    $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $cases "codegen21mem.c"), "-o", (Join-Path $w "codegen21mem.s")))
    Say ($b.Code -ne 0 -and $b.Text -match "is a member of a struct value") "$target codegen21: & of a struct value's member refused" $b.Text
    if ($target -eq "tms6747") {
        $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $cases "codegen21int.c"), "-o", (Join-Path $w "codegen21int.s")))
        Say ($b.Code -ne 0 -and $b.Text -match "entered by the hardware, not called") "$target codegen21: a call of an interrupt function refused" $b.Text
        foreach ($form in 1..5) {
            $b = Run $c90 ($arch + @("-nologo", "-DFORM=$form", "-S", (Join-Path $cases "codegen21isr.c"), "-o", (Join-Path $w "codegen21isr$form.s")))
            Say ($b.Code -ne 0 -and $b.Text -match "'tick' is an interrupt function.*entered by the hardware, not called") "$target codegen21isr: form $form refused" $b.Text
        }
        # the stack below the program, whatever the sizes of its sections
        $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "codegen21stack.c"), "-o", (Join-Path $w "codegen21stack$ext")))
        Say ($b.Code -eq 0) "$target codegen21stack: built" $b.Text
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "codegen21stack$ext"); Say ($got -eq "the stack is below the program 3") "$target codegen21stack: the stack is below sections over 1 MB" "got: $got" }
    } else {
        # for Windows the word and the pragma make an ordinary function, which may be called
        foreach ($form in 1..5) {
            $b = Run $c90 ($arch + @("-nologo", "-DFORM=$form", (Join-Path $cases "codegen21isr.c"), "-o", (Join-Path $w "codegen21isr$form$ext")))
            Say ($b.Code -eq 0) "$target codegen21isr: form $form built" $b.Text
            if ($b.Code -eq 0) { $got = Program (Join-Path $w "codegen21isr$form$ext"); Say ($got -eq "ticks 2") "$target codegen21isr: form $form ran" "got: $got" }
        }
    }
    # asmwords, at both levels; xmm0-xmm15 refused as names on Windows only
    foreach ($lv in "-O0", "-O2") {
        $b = Run $c90 ($arch + @("-nologo", $lv, (Join-Path $cases "asmwords.c"), "-o", (Join-Path $w "asmwords$lv$ext")))
        Say ($b.Code -eq 0) "$target asmwords $($lv): built" $b.Text
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "asmwords$lv$ext"); Say ($got -eq (Expected "asmwords")) "$target asmwords $($lv): as cl's" "got: $got" }
    }
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "asmwordsreg.c"), "-o", (Join-Path $w "asmwordsreg$ext")))
    if ($target -eq "tms6747") { Say ($b.Code -eq 0) "$target asmwords: xmm0 a name like any other" $b.Text }
    else { Say ($b.Code -ne 0 -and $b.Text -match "'xmm0' is one of the registers xmm0-xmm15") "$target asmwords: xmm0 refused by name" $b.Text }
    $b = Run $c90 ($arch + @("-nologo", (Join-Path $cases "asmwordsreg15.c"), "-o", (Join-Path $w "asmwordsreg15$ext")))
    if ($target -eq "tms6747") { Say ($b.Code -eq 0) "$target asmwords: xmm15 a name like any other" $b.Text }
    else { Say ($b.Code -ne 0 -and $b.Text -match "'xmm15' is one of the registers xmm0-xmm15") "$target asmwords: xmm15, the last of the sixteen, refused by name" $b.Text }
    if ($target -eq "windows") {
        # c90's own line: ml64
        $b = Run $c90 @("-nologo", (Join-Path $cases "asmwords2a.c"), (Join-Path $cases "asmwords2b.c"), "-o", (Join-Path $w "asmwords2.exe"))
        Say ($b.Code -eq 0) "$target asmwords: two files sharing frame, setp, lock, jnz built (ml64)" $b.Text
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "asmwords2.exe"); Say ($got -eq (Expected "asmwords2")) "$target asmwords: two files (ml64) as cl's" "got: $got" }
        foreach ($lv in "-O0", "-O2") {
            $b = Run $c90 @("-nologo", $lv, (Join-Path $cases "asmwordsreg2a.c"), (Join-Path $cases "asmwordsreg2b.c"), "-o", (Join-Path $w "asmwordsreg2$lv.exe"))
            Say ($b.Code -eq 0) "$target asmwords: two files sharing k1, ymm2, cr0 and other registers' names built (ml64, $lv)" $b.Text
            if ($b.Code -eq 0) { $got = Program (Join-Path $w "asmwordsreg2$lv.exe"); Say ($got -eq (Expected "asmwordsreg2")) "$target asmwords: registers' names (ml64, $lv) as cl's" "got: $got" }
        }
        $b = Run $c90 @("-nologo", "-O2", (Join-Path $cases "asmwords3.c"), "-o", (Join-Path $w "asmwords3.exe"))
        Say ($b.Code -eq 0) "$target asmwords: jnz, setz, fwait, _bss, section built (ml64)" $b.Text
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "asmwords3.exe"); Say ($got -eq (Expected "asmwords3")) "$target asmwords: jnz, setz, fwait, _bss, section (ml64) as cl's" "got: $got" }
        # the IDE's line: c90 -S, GRIDE's masm, the objects linked - with Release's options and with Debug's
        $masm = Join-Path $Bin "masm.exe"
        foreach ($cfg in "Release", "Debug") {
            $opts = if ($cfg -eq "Debug") { @("-g", "-masm=masm") } else { @("-O2") }
            foreach ($set in @("asmwords2", "asmwords2a", "asmwords2b"), @("asmwords3", "asmwords3"), @("asmwordsopt", "asmwordsopt"), @("asmwordsreg2", "asmwordsreg2a", "asmwordsreg2b")) {
                $name = $set[0]
                $objs = @()
                $ok = $true
                $said = ""
                foreach ($src in $set[1..($set.Count - 1)]) {
                    $s = Join-Path $w "$src-$cfg.s"
                    $o = Join-Path $w "$src-$cfg.obj"
                    $b = Run $c90 (@("-nologo", "-S") + $opts + @((Join-Path $cases "$src.c"), "-o", $s))
                    if ($b.Code -eq 0) { $b = Run $masm @("-t", "x64", $s, "-o", $o) }
                    if ($b.Code -ne 0) { $ok = $false; $said = $b.Text }
                    $objs += $o
                }
                if ($ok) { $b = Run $c90 (@("-nologo") + $objs + @("-o", (Join-Path $w "$name-$cfg.exe"))); if ($b.Code -ne 0) { $ok = $false; $said = $b.Text } }
                Say $ok "$target $($name): built by the IDE's line (masm, $cfg)" $said
                if ($ok) { $got = Program (Join-Path $w "$name-$cfg.exe"); Say ($got -eq (Expected $name)) "$target $($name): (masm, $cfg) as cl's" "got: $got" }
            }
        }
    }
    # warnings25, at both levels: each line of warnings25.c marked "warns" gets its warning and no other line any of the
    # three; warnings25clean.c, what looks like them, none; both programs as cl's
    $kinds = "control can reach the end of|'=' assigns, and the condition|the constant -?\d+ does not fit in '"
    $marked = @(Select-String -Path (Join-Path $cases "warnings25.c") -Pattern '/\* warns \*/' | ForEach-Object { $_.LineNumber })
    foreach ($lv in "-O0", "-O2") {
        $b = Run $c90 ($arch + @("-nologo", $lv, (Join-Path $cases "warnings25.c"), "-o", (Join-Path $w "warnings25$lv$ext")))
        Say ($b.Code -eq 0) "$target warnings25 $($lv): built" $b.Text
        $said = @(($b.Text -split "`n") | Where-Object { $_ -match "warnings25\.c:\d+:\d+: warning: ($kinds)" } |
                  ForEach-Object { [int]($_ -replace '^.*warnings25\.c:(\d+):.*$', '$1') })
        Say ((($marked | Sort-Object) -join ',') -eq (($said | Sort-Object) -join ',')) "$target warnings25 $($lv): the $($marked.Count) lines marked warned, and no other" "marked: $($marked -join ','); warned: $($said -join ',')"
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "warnings25$lv$ext"); Say ($got -eq (Expected "warnings25")) "$target warnings25 $($lv): as cl's" "got: $got" }
        $b = Run $c90 ($arch + @("-nologo", $lv, (Join-Path $cases "warnings25clean.c"), "-o", (Join-Path $w "warnings25clean$lv$ext")))
        Say ($b.Code -eq 0) "$target warnings25clean $($lv): built" $b.Text
        $wrong = @(($b.Text -split "`n") | Where-Object { $_ -match "warning: ($kinds)" })
        Say ($wrong.Count -eq 0) "$target warnings25clean $($lv): none of the three warnings" ($wrong -join "`n")
        if ($b.Code -eq 0) { $got = Program (Join-Path $w "warnings25clean$lv$ext"); Say ($got -eq (Expected "warnings25clean")) "$target warnings25clean $($lv): as cl's" "got: $got" }
    }

    # suffix
    $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $cases "CPLUS.CPP"), "-o", (Join-Path $w "cplus.s")))
    Say ($b.Code -ne 0 -and $b.Text -match "\.CPP") "$target suffix: .CPP refused by its name" $b.Text

    # audit: the full-scale audit of 2026-12-16's reproducers, as cases\audit.tsv lists them
    $aw = Join-Path $w "audit"
    New-Item -ItemType Directory -Force $aw | Out-Null
    foreach ($a in @(Import-Csv (Join-Path $cases "audit.tsv") -Delimiter "`t")) {
        if ($Only -and $a.name -notmatch $Only) { continue }
        if (@($a.targets -split ',') -notcontains $target) { continue }
        foreach ($lv in @($a.levels -split ',')) {
            $what = "$target audit $($a.name) -$lv ($($a.item))"
            $files = @($a.files -split ' ' | ForEach-Object { Join-Path $cases "audit\$_" })
            $prog = Join-Path $aw "$($a.name)-$lv$ext"
            $b = Run $c90 ($arch + @("-nologo", "-$lv") + $files + @("-o", $prog))
            $stem = [IO.Path]::GetFileNameWithoutExtension(@($a.files -split " ")[0])     # the expected output is the first file's
            $want = Join-Path $cases "audit\$stem.expected"
            $why = ""
            if ($b.Code -lt 0 -or $b.Code -gt 255) { $why = "c90 ended with 0x{0:X8}" -f $b.Code }
            elseif ($a.expect -like "refused*") {
                $re = $a.expect -replace '^refused\s*/(.*)/$', '$1'
                if ($b.Code -eq 0) { $why = "built - it was to be refused" } elseif ($b.Text -notmatch $re) { $why = "refused without saying /$re/" }
            } else {
                if ($b.Code -ne 0) { $why = "not built" }
                elseif ($a.expect -like "warned*") {
                    foreach ($re in @(($a.expect -replace '^warned\s*', '') -split ';' | ForEach-Object { $_.Trim().Trim('/') })) {
                        if ($b.Text -notmatch $re) { $why = "no warning saying /$re/"; break }
                    }
                }
                if (-not $why -and $a.expect -eq "output" -and -not (Test-Path $want)) { $why = "no audit\$stem.expected to compare with" }
                if (-not $why -and (Test-Path $want)) {
                    $got = Program $prog
                    if ($got -like "blocked (antivirus?)*") { $why = $got }
                    elseif ($got -ne (Expected "audit\$stem")) { $why = "output differs from cl's: $(($got -split "`n")[0..2] -join ' | ')" }
                }
            }
            $firstLine = (($b.Text -split "`n") | Where-Object { $_ -match 'error|warning|codegen|\^' } | Select-Object -First 1)
            if ($why -like "blocked (antivirus?)*") { "BLOCKED $what - $why"; $script:failed++ }
            elseif ($a.state -like "known*") {
                if ($why) { "known $what - $($a.state -replace '^known\s*', 'until '): $why" + $(if ($firstLine) { " - $firstLine" }); $script:known++ }
                else { "FAIL  $what - NOW PASSES: set its state in cases\audit.tsv to pass"; $script:failed++ }
            }
            else { Say (-not $why) $what "$why$(if ($firstLine) { " - $firstLine" })" }
        }
    }
}

$tail = $(if ($known) { " ($known known failing, the audit's faults not yet mended)" } else { "" })
if ($blocked) { "$blocked program(s) blocked (antivirus?) - run again" }
if ($failed -eq 0) { "c90: as expected$tail"; exit 0 } else { "c90: $failed failed$tail"; exit 1 }
