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
# Run from any folder: run-c90.ps1 [-Bin <folder with c90.exe and its tools>]. Exits 1 on any failure.
param(
    [string]$Bin = (Join-Path $PSScriptRoot "..\..\..\..\GRIDEd\x64\Release"),
    [string]$Out = (Join-Path $env:TEMP "c90-tests")
)
$Bin = (Resolve-Path $Bin).Path
$cases = Join-Path $PSScriptRoot "cases"
if (Test-Path $Out) { Remove-Item $Out -Recurse -Force }
New-Item -ItemType Directory -Force $Out | Out-Null
$c90 = Join-Path $Bin "c90.exe"
$sim = Join-Path $Bin "sim6747.exe"
$failed = 0

function Say([bool]$ok, [string]$what, [string]$detail = "") {
    if ($ok) { "ok    $what" } else { "FAIL  $what"; if ($detail) { "      $detail" }; $script:failed++ }
}
function Run([string]$exe, [string[]]$arguments) {
    $o = & $exe @arguments 2>&1 | ForEach-Object { "$_" }
    return @{ Code = $LASTEXITCODE; Text = ($o -join "`n") }
}
function Expected([string]$name) { ((Get-Content (Join-Path $cases "$name.expected")) -join "`n").TrimEnd() }

foreach ($target in "windows", "tms6747") {
    $arch = if ($target -eq "tms6747") { @("-arch", "tms6747") } else { @() }
    $ext = if ($target -eq "tms6747") { ".out" } else { ".exe" }
    $w = Join-Path $Out $target
    New-Item -ItemType Directory -Force $w | Out-Null
    function Program([string]$file) {
        if ($target -eq "tms6747") { $r = Run $sim @("--run", $file) } else { $r = Run $file @() }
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
    # suffix
    $b = Run $c90 ($arch + @("-nologo", "-S", (Join-Path $cases "CPLUS.CPP"), "-o", (Join-Path $w "cplus.s")))
    Say ($b.Code -ne 0 -and $b.Text -match "\.CPP") "$target suffix: .CPP refused by its name" $b.Text
}

if ($failed -eq 0) { "c90: as expected"; exit 0 } else { "c90: $failed failed"; exit 1 }
