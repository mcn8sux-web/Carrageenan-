# ============================================================================
#  Build It: turns C / C++ source code into a Windows .exe.
#
#  Drop onto "Build It.bat" any of:
#    - a project folder (for example one unzipped from GitHub)
#    - a .zip downloaded from GitHub ("Code > Download ZIP")
#    - a Visual Studio solution (.sln)
#    - one or more loose .c / .cpp files
#  ...or run it and paste a GitHub address (https://github.com/owner/project).
#
#  It works out how the project is built (CMake, Visual Studio, or plain files),
#  offers to install Microsoft's free compiler if it's missing, builds a release
#  version, and copies the finished program(s) to "Built Programs" on the Desktop.
#
#  Works with Windows PowerShell 5.1 (built into Windows 10/11). Plain ASCII on purpose.
# ============================================================================
param(
    [Parameter(ValueFromRemainingArguments = $true)] [string[]] $Inputs,
    [string] $OutDir = "",        # where finished programs go (default: Desktop\Built Programs)
    [switch] $NoPause,            # don't wait for Enter at the end (for automated tests)
    [switch] $Yes                 # answer "yes" to install questions (for automated tests)
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"   # makes downloads much faster in PowerShell 5.1
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$script:LogFile = $null
$WorkRoot = Join-Path $env:LOCALAPPDATA "BuildIt"

# ---------------------------------------------------------------------------
#  Messages
# ---------------------------------------------------------------------------
function Say([string] $text, [string] $colour = "Gray") { Write-Host $text -ForegroundColor $colour }
function Step([string] $text) { Write-Host ""; Write-Host "== $text" -ForegroundColor Cyan }
function Good([string] $text) { Write-Host $text -ForegroundColor Green }
function Warn([string] $text) { Write-Host $text -ForegroundColor Yellow }

function Finish([int] $code) {
    if (-not $NoPause) {
        Write-Host ""
        Read-Host "Press Enter to close" | Out-Null
    }
    exit $code
}

function Fail([string] $text, [string] $hint = "") {
    Write-Host ""
    Write-Host "Couldn't build it: $text" -ForegroundColor Red
    if ($hint) { Write-Host $hint -ForegroundColor Yellow }
    if ($script:LogFile -and (Test-Path $script:LogFile) -and (Get-Item $script:LogFile).Length -gt 0) {
        Write-Host ""
        Write-Host "The last lines of the build log:" -ForegroundColor DarkGray
        Get-Content $script:LogFile -Tail 25 | ForEach-Object { Write-Host "  $_" -ForegroundColor DarkGray }
        Write-Host ""
        Write-Host "Full log: $($script:LogFile)" -ForegroundColor DarkGray
    }
    Finish 1
}

function Ask([string] $question) {
    if ($Yes) { return $true }
    $a = Read-Host "$question [Y/N]"
    return ($a -match '^\s*y')
}

# Runs a program, sending everything it prints to the log, with a live "still working" line.
function Run([string] $exe, [string[]] $arguments, [string] $what) {
    Add-Content -Path $script:LogFile -Value ("`r`n> " + $exe + " " + ($arguments -join " "))
    $quoted = @($arguments | ForEach-Object { if ($_ -eq "" -or $_ -match '[\s"]') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ } })
    $out = "$($script:LogFile).out"; $err = "$($script:LogFile).err"
    $p = Start-Process -FilePath $exe -ArgumentList $quoted -NoNewWindow -PassThru -RedirectStandardOutput $out -RedirectStandardError $err
    $null = $p.Handle   # (PowerShell 5.1 only reports the exit code if this is read before it ends)
    $started = Get-Date
    while (-not $p.WaitForExit(1000)) {
        $last = ""
        try { $last = (Get-Content -LiteralPath $out -Tail 1 -ErrorAction Stop) } catch { }
        if ($last -is [array]) { $last = $last[-1] }
        $last = ("" + $last).Trim()
        if ($last.Length -gt 60) { $last = "..." + $last.Substring($last.Length - 57) }
        $t = (Get-Date) - $started
        $line = "   {0} {1:m\:ss}  {2}" -f $what, $t, $last
        $w = 79
        try { $w = $Host.UI.RawUI.WindowSize.Width - 1 } catch { }
        if ($line.Length -gt $w) { $line = $line.Substring(0, $w) }
        Write-Host ("`r" + $line.PadRight($w)) -NoNewline -ForegroundColor DarkGray
    }
    $p.WaitForExit()
    $t = (Get-Date) - $started
    $done = "   {0} - {1:m\:ss}" -f $what, $t
    $w = 79
    try { $w = $Host.UI.RawUI.WindowSize.Width - 1 } catch { }
    Write-Host ("`r" + $done.PadRight([Math]::Max($w, $done.Length))) -ForegroundColor DarkGray
    foreach ($f in @($out, $err)) {
        if (Test-Path -LiteralPath $f) { Get-Content -LiteralPath $f | Add-Content -Path $script:LogFile; Remove-Item -LiteralPath $f -Force }
    }
    return $p.ExitCode
}

# Runs a command line inside the Visual Studio compiler environment (cl.exe, msbuild, ...)
function RunInVsEnv([string] $vsPath, [string] $commandLine, [string] $what, [string] $workDir) {
    $vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
    $bat = Join-Path $env:TEMP ("buildit-" + [guid]::NewGuid().ToString("N") + ".bat")
    Set-Content -Path $bat -Encoding ASCII -Value @(
        "@echo off",
        "call `"$vcvars`" >nul",
        "if errorlevel 1 exit /b 1",
        "cd /d `"$workDir`"",
        $commandLine
    )
    $code = Run "cmd.exe" @("/c", $bat) $what
    Remove-Item $bat -Force -ErrorAction SilentlyContinue
    return $code
}

# ---------------------------------------------------------------------------
#  Tools: Visual Studio's compiler, CMake, Git
# ---------------------------------------------------------------------------
function Get-VsWhere {
    $p = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $p) { return $p }
    return $null
}

function Find-VisualStudio {
    $vswhere = Get-VsWhere
    if (-not $vswhere) { return $null }
    $path = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
    if ($path) { return ($path | Select-Object -First 1).Trim() }
    return $null
}

function Install-BuildTools {
    Warn "Microsoft's C++ compiler isn't installed on this computer."
    Say  "Build It can install it for you: 'Visual Studio Build Tools' (free, from Microsoft)."
    Say  "It's a large download (about 3-6 GB) and takes 10-30 minutes. Windows will ask"
    Say  "for permission (a 'Do you want to allow...' box) - click Yes."
    if (-not (Ask "Install it now?")) {
        Fail "the C++ compiler is needed." "Install 'Visual Studio Build Tools' with the 'Desktop development with C++' option from https://visualstudio.microsoft.com/downloads/ and try again."
    }
    $installer = Join-Path $env:TEMP "vs_BuildTools.exe"
    Step "Downloading the Visual Studio Build Tools installer"
    Invoke-WebRequest -Uri "https://aka.ms/vs/17/release/vs_BuildTools.exe" -OutFile $installer -UseBasicParsing
    Step "Installing (this takes a while - a progress window will appear)"
    $vsArgs = @("--passive", "--wait", "--norestart",
                "--add", "Microsoft.VisualStudio.Workload.VCTools",
                "--add", "Microsoft.VisualStudio.Component.VC.CMake.Project",
                "--includeRecommended")
    $p = Start-Process -FilePath $installer -ArgumentList $vsArgs -Verb RunAs -Wait -PassThru
    # 3010 = installed, restart recommended
    if ($p.ExitCode -ne 0 -and $p.ExitCode -ne 3010) {
        Fail "the Visual Studio installer stopped with code $($p.ExitCode)." "Try running it again, or install 'Desktop development with C++' from https://visualstudio.microsoft.com/downloads/"
    }
    if ($p.ExitCode -eq 3010) { Warn "Installed. Windows would like a restart at some point, but building should work now." }
    $vs = Find-VisualStudio
    if (-not $vs) { Fail "the compiler still can't be found after installing." "Restart the computer and try again." }
    return $vs
}

function Find-CMake([string] $vsPath) {
    $c = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    $bundled = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    if (Test-Path $bundled) { return $bundled }
    foreach ($p in @("$env:ProgramFiles\CMake\bin\cmake.exe", "${env:ProgramFiles(x86)}\CMake\bin\cmake.exe")) {
        if (Test-Path $p) { return $p }
    }
    return $null
}

function Find-Git([string] $vsPath) {
    $g = Get-Command git.exe -ErrorAction SilentlyContinue
    if ($g) { return $g.Source }
    foreach ($p in @("$env:ProgramFiles\Git\cmd\git.exe",
                     (Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\TeamFoundation\Team Explorer\Git\cmd\git.exe"))) {
        if ($p -and (Test-Path $p)) { return $p }
    }
    return $null
}

function Install-Git {
    Warn "This needs Git (a free tool for downloading code from GitHub), and it isn't installed."
    $winget = Get-Command winget.exe -ErrorAction SilentlyContinue
    if (-not $winget) {
        Fail "Git isn't installed." "Install it from https://git-scm.com/download/win (the default options are fine) and try again."
    }
    if (-not (Ask "Install Git now?")) {
        Fail "Git is needed for this project." "Install it from https://git-scm.com/download/win and try again."
    }
    $code = Run $winget.Source @("install", "--id", "Git.Git", "-e", "--silent", "--accept-package-agreements", "--accept-source-agreements") "Installing Git"
    $env:Path = [Environment]::GetEnvironmentVariable("Path", "Machine") + ";" + [Environment]::GetEnvironmentVariable("Path", "User")
    $g = Find-Git ""
    if (-not $g) { Fail "Git didn't install (code $code)." "Install it from https://git-scm.com/download/win and try again." }
    return $g
}

# ---------------------------------------------------------------------------
#  Working out what was dropped
# ---------------------------------------------------------------------------
# One working folder per project name, kept between runs so a rebuild only
# recompiles what changed (much faster the second time).
function New-WorkDir([string] $name) {
    $safe = ($name -replace '[^A-Za-z0-9._-]', '_')
    if ($safe.Length -gt 40) { $safe = $safe.Substring(0, 40) }
    if (-not $safe) { $safe = "project" }
    $d = Join-Path $WorkRoot $safe
    New-Item -ItemType Directory -Force -Path $d | Out-Null
    return $d
}

# A zip from GitHub has everything inside one top folder: step into it
function Get-ProjectRoot([string] $folder) {
    $items = @(Get-ChildItem -LiteralPath $folder -Force | Where-Object { $_.Name -ne "__MACOSX" })
    if ($items.Count -eq 1 -and $items[0].PSIsContainer) { return Get-ProjectRoot $items[0].FullName }
    return $folder
}

function Find-Solution([string] $root) {
    # .sln, or .slnx from Visual Studio 2026
    $sln = @(Get-ChildItem -LiteralPath $root -File -ErrorAction SilentlyContinue | Where-Object { $_.Extension -match '^\.slnx?$' })
    if ($sln.Count -eq 0) {
        # some projects keep it one level down (e.g. "msvc", "win32", "build", "vs2022")
        $sln = @(Get-ChildItem -LiteralPath $root -Directory -ErrorAction SilentlyContinue |
                 ForEach-Object { Get-ChildItem -LiteralPath $_.FullName -File -ErrorAction SilentlyContinue | Where-Object { $_.Extension -match '^\.slnx?$' } })
    }
    if ($sln.Count -eq 0) { return $null }
    # prefer the newest Visual Studio version's solution if there are several
    return ($sln | Sort-Object { if ($_.Name -match '20(\d\d)') { [int]$Matches[1] } else { 0 } } -Descending | Select-Object -First 1).FullName
}

function Describe-Other([string] $root) {
    if (Test-Path (Join-Path $root "Cargo.toml"))   { return "a Rust project (it's built with 'cargo build', not a C/C++ compiler)" }
    if (Test-Path (Join-Path $root "go.mod"))       { return "a Go project (it's built with 'go build')" }
    if (Test-Path (Join-Path $root "package.json")) { return "a JavaScript / Node.js project (it runs with Node, there's usually no .exe to build)" }
    if (@(Get-ChildItem -LiteralPath $root -Filter *.py -File -ErrorAction SilentlyContinue).Count -gt 0 -or
        (Test-Path (Join-Path $root "setup.py")) -or (Test-Path (Join-Path $root "pyproject.toml"))) {
        return "a Python project (Python runs the code directly; it doesn't need compiling)"
    }
    if (@(Get-ChildItem -LiteralPath $root -Filter *.csproj -Recurse -File -ErrorAction SilentlyContinue).Count -gt 0) {
        return "a C# project with no .sln file"
    }
    if (Test-Path (Join-Path $root "meson.build"))  { return "a C/C++ project that uses Meson, which Build It doesn't handle yet" }
    if (Test-Path (Join-Path $root "configure"))    { return "a Linux-style C/C++ project ('./configure && make'), which usually needs Linux or WSL" }
    if (Test-Path (Join-Path $root "Makefile"))     { return "a C/C++ project that only has a Makefile (usually written for Linux or Mac)" }
    return $null
}

# ---------------------------------------------------------------------------
#  Collecting the finished programs
# ---------------------------------------------------------------------------
# $since: only programs written after this time (for builds inside the project's own
# folder, which may already contain other .exe files); $null = all of them.
function Collect-Programs([string] $buildDir, $since, [string] $dest) {
    $all = @(Get-ChildItem -LiteralPath $buildDir -Recurse -Filter *.exe -File -ErrorAction SilentlyContinue |
             Where-Object { $_.FullName -notmatch '\\CMakeFiles\\' -and $_.FullName -notmatch '\\_deps\\' -and
                            $_.FullName -notmatch '\\(obj|intermediate|source)\\' -and $_.Name -notmatch '^CompilerId' })
    $exes = $all
    if ($since) {
        $exes = @($all | Where-Object { $_.LastWriteTime -ge $since.AddSeconds(-5) })
        # nothing changed since last time, so nothing was re-linked: take the release builds
        if ($exes.Count -eq 0) { $exes = @($all | Where-Object { $_.FullName -match '\\Release\\' }) }
    }
    if ($exes.Count -eq 0) { return @() }
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    foreach ($e in $exes) {
        Copy-Item -LiteralPath $e.FullName -Destination $dest -Force
        # DLLs built alongside it (the program may need them to start)
        Get-ChildItem -LiteralPath $e.DirectoryName -Filter *.dll -File -ErrorAction SilentlyContinue |
            ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $dest -Force }
    }
    return $exes
}

# ---------------------------------------------------------------------------
#  Builders
# ---------------------------------------------------------------------------
function Build-CMake([string] $root, [string] $vsPath, [string] $work, [string] $dest, [string] $name) {
    $cmake = Find-CMake $vsPath
    if (-not $cmake) {
        Fail "CMake (the tool this project uses to set up its build) isn't installed." "Run the Visual Studio Installer, choose Modify, and tick 'C++ CMake tools for Windows'. Or install CMake from https://cmake.org/download/"
    }
    $build = Join-Path $work "build"
    # A different folder with the same project name was built here before: start fresh
    $cache = Join-Path $build "CMakeCache.txt"
    if (Test-Path -LiteralPath $cache) {
        $cacheHome = (Select-String -LiteralPath $cache -Pattern '^CMAKE_HOME_DIRECTORY:INTERNAL=(.*)$' | Select-Object -First 1)
        if (-not $cacheHome -or ((($cacheHome.Matches[0].Groups[1].Value) -replace '/', '\').TrimEnd('\') -ine $root.TrimEnd('\'))) {
            Remove-Item -LiteralPath $build -Recurse -Force
        }
    }
    $cfg = @("-S", $root, "-B", $build, "-A", "x64")
    $targets = @()

    $cm = Get-Content -LiteralPath (Join-Path $root "CMakeLists.txt") -Raw
    # Projects that download code with git need Git
    if ($cm -match 'GIT_REPOSITORY|ExternalProject_Add|CPMAddPackage') {
        $git = Find-Git $vsPath
        if (-not $git) { $git = Install-Git }
        $env:Path = (Split-Path $git) + ";" + $env:Path
    }

    # Carrageenan: build it the same way as the GitHub build server does
    if ($cm -match 'CARRAGEENAN_') {
        Say "   This is Carrageenan - adding ASIO and VST2 support like the GitHub build." DarkGray
        $extras = Join-Path $WorkRoot "carrageenan-extras"
        New-Item -ItemType Directory -Force -Path $extras | Out-Null
        try {
            $asioZip = Join-Path $extras "asiosdk.zip"
            if (-not (Get-ChildItem -LiteralPath $extras -Recurse -Filter iasiodrv.h -ErrorAction SilentlyContinue)) {
                Invoke-WebRequest -Uri "https://www.steinberg.net/asiosdk" -OutFile $asioZip -UseBasicParsing
                Expand-Archive -LiteralPath $asioZip -DestinationPath (Join-Path $extras "asiosdk") -Force
            }
            $h = Get-ChildItem -LiteralPath $extras -Recurse -Filter iasiodrv.h | Select-Object -First 1
            if ($h) { $cfg += "-DCARRAGEENAN_ASIO_SDK_COMMON=$($h.DirectoryName)" }
        } catch { Warn "   (Couldn't download the ASIO SDK - building without ASIO.)" }
        try {
            $fstCommit = "647af068765b75867e3a28b4dd8991ab9ed47f7c"
            $fstDir = Join-Path $extras "fst"
            if (-not (Get-ChildItem -LiteralPath $extras -Recurse -Filter fst.h -ErrorAction SilentlyContinue)) {
                $fstZip = Join-Path $extras "fst.zip"
                Invoke-WebRequest -Uri "https://git.iem.at/zmoelnig/FST/-/archive/$fstCommit/FST-$fstCommit.zip" -OutFile $fstZip -UseBasicParsing
                Expand-Archive -LiteralPath $fstZip -DestinationPath $fstDir -Force
            }
            $fh = Get-ChildItem -LiteralPath $extras -Recurse -Filter fst.h | Where-Object { $_.Directory.Name -eq "fst" } | Select-Object -First 1
            if ($fh) { $cfg += "-DCARRAGEENAN_FST_DIR=$($fh.Directory.Parent.FullName)" }
        } catch { Warn "   (Couldn't download the VST2 header - building with VST3 only.)" }
        $cfg += "-DCARRAGEENAN_BUILD_TESTS=OFF"
        $targets = @("--target", "Carrageenan")
    }

    Step "Setting up the build (the first time can take a few minutes: it may download libraries)"
    $start = Get-Date
    $code = Run $cmake $cfg "Running CMake"
    if ($code -ne 0) {
        Fail "CMake couldn't set the project up." "Look at the log for the first 'CMake Error'. A missing library (for example 'Could not find package ...') means the project needs something extra installed - its README usually says what."
    }

    Step "Compiling (this is the slow part)"
    $code = Run $cmake (@("--build", $build, "--config", "Release", "--parallel") + $targets) "Building"
    if ($code -ne 0) {
        Fail "the code didn't compile." "Look at the log for the first line containing 'error'. If the README of the project mentions extra steps (submodules, dependencies), they may be needed."
    }
    return Collect-Programs $build $null $dest
}

function Build-Solution([string] $sln, [string] $vsPath, [string] $dest) {
    $vswhere = Get-VsWhere
    $msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" 2>$null | Select-Object -First 1
    if (-not $msbuild) { Fail "MSBuild (Visual Studio's build tool) wasn't found." "Repair Visual Studio Build Tools from the Visual Studio Installer." }
    $root = Split-Path $sln
    $start = Get-Date
    Step "Compiling $(Split-Path $sln -Leaf)"
    $base = @($sln, "/m", "/nologo", "/v:minimal", "/p:Configuration=Release")
    # The newest compiler version installed (v143 = VS 2022), for projects made with older ones
    $toolset = Get-ChildItem -Path (Join-Path $vsPath "MSBuild\Microsoft\VC\*\Platforms\x64\PlatformToolsets") -Directory -ErrorAction SilentlyContinue |
               Where-Object { $_.Name -match '^v1\d\d$' } | Sort-Object Name -Descending | Select-Object -First 1
    $ts = if ($toolset) { $toolset.Name } else { "v143" }
    # Try 64-bit first, then whatever the solution defaults to, then with the current toolset
    # (older projects ask for compiler versions that aren't installed)
    $attempts = @(
        @("/p:Platform=x64"),
        @(),
        @("/p:Platform=x64", "/p:PlatformToolset=$ts", "/p:WindowsTargetPlatformVersion=10.0"),
        @("/p:PlatformToolset=$ts", "/p:WindowsTargetPlatformVersion=10.0")
    )
    $labels = @("Building (64-bit)", "Trying the project's own settings", "Trying with your compiler version (64-bit)", "Trying with your compiler version")
    $ok = $false
    for ($i = 0; $i -lt $attempts.Count; $i++) {
        $code = Run $msbuild ($base + $attempts[$i]) $labels[$i]
        if ($code -eq 0) { $ok = $true; break }
    }
    if (-not $ok) { Fail "the solution didn't build." "Look at the log for the first 'error'. The project's README may list things to install first." }
    return Collect-Programs $root $start $dest
}

function Build-LooseFiles([string[]] $files, [string] $vsPath, [string] $work, [string] $dest, [string] $name) {
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    $exe = Join-Path $work ($name + ".exe")
    $list = ($files | ForEach-Object { '"' + $_ + '"' }) -join " "
    $isCpp = @($files | Where-Object { $_ -match '\.(cpp|cc|cxx)$' }).Count -gt 0
    $std = if ($isCpp) { "/std:c++17" } else { "" }
    $cmd = "cl /nologo /O2 /EHsc /utf-8 $std /Fe:`"$exe`" $list user32.lib gdi32.lib shell32.lib ole32.lib winmm.lib ws2_32.lib advapi32.lib"
    Step "Compiling $($files.Count) file(s)"
    $start = Get-Date
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $code = RunInVsEnv $vsPath $cmd "Compiling with Microsoft C/C++" $work
    if ($code -ne 0 -or -not (Test-Path $exe)) {
        Fail "the code didn't compile." "Look at the log for lines containing 'error'. Code written for Linux or Mac (for example using unistd.h) won't compile on Windows without changes."
    }
    return Collect-Programs $work $start $dest
}

# ===========================================================================
#  Main
# ===========================================================================
$Host.UI.RawUI.WindowTitle = "Build It"
Say ""
Say "  Build It - turns C/C++ source code into a Windows program" White
Say "  -----------------------------------------------------------" DarkGray

if (-not $Inputs -or $Inputs.Count -eq 0) {
    Say ""
    Say "Drag a project folder, a .zip from GitHub, a .sln, or .c/.cpp files into this window,"
    Say "or paste a GitHub address, then press Enter."
    $line = Read-Host ">"
    if (-not $line) { Fail "nothing was given to build." }
    # several dragged paths arrive as "a b" or "C:\x y" "C:\z"
    $Inputs = @([regex]::Matches($line, '"[^"]+"|\S+') | ForEach-Object { $_.Value.Trim('"') })
}
$Inputs = @($Inputs | ForEach-Object { $_.Trim().Trim('"') } | Where-Object { $_ })

New-Item -ItemType Directory -Force -Path $WorkRoot | Out-Null
if (-not $OutDir) { $OutDir = Join-Path ([Environment]::GetFolderPath("Desktop")) "Built Programs" }

# --- Compiler first (everything needs it) ---
Step "Checking for the C/C++ compiler"
$vs = Find-VisualStudio
if (-not $vs) { $vs = Install-BuildTools }
Good "   Found: $vs"

# --- What did we get? ---
$first = $Inputs[0]
$mode = ""
$name = ""
$root = ""
$looseFiles = @()

if ($first -match '^https?://(www\.)?github\.com/([^/\s]+)/([^/\s#?]+)') {
    $owner = $Matches[2]; $repo = ($Matches[3] -replace '\.git$', '')
    $name = $repo
    $work = New-WorkDir $name
    $script:LogFile = Join-Path $work "build-log.txt"
    $git = Find-Git $vs
    if (-not $git) { $git = Install-Git }
    Step "Downloading $owner/$repo from GitHub"
    $src = Join-Path $work "source"
    if (Test-Path -LiteralPath $src) { Remove-Item -LiteralPath $src -Recurse -Force }
    $code = Run $git @("clone", "--depth", "1", "--recurse-submodules", "--shallow-submodules", "https://github.com/$owner/$repo.git", $src) "Downloading"
    if ($code -ne 0) { Fail "couldn't download https://github.com/$owner/$repo" "Check the address. Private projects need you to be signed in to Git." }
    $root = $src
}
elseif ($Inputs.Count -ge 1 -and @($Inputs | Where-Object { $_ -match '\.(c|cpp|cc|cxx)$' }).Count -eq $Inputs.Count) {
    foreach ($f in $Inputs) { if (-not (Test-Path -LiteralPath $f)) { Fail "can't find $f" } }
    $mode = "loose"
    $looseFiles = @($Inputs | ForEach-Object { (Resolve-Path -LiteralPath $_).Path })
    $name = [IO.Path]::GetFileNameWithoutExtension($looseFiles[0])
    $work = New-WorkDir $name
    $script:LogFile = Join-Path $work "build-log.txt"
}
else {
    if (-not (Test-Path -LiteralPath $first)) { Fail "can't find '$first'." "Drag the folder or file straight onto 'Build It.bat'." }
    $item = Get-Item -LiteralPath $first
    $name = [IO.Path]::GetFileNameWithoutExtension($item.Name)
    $name = $name -replace '-(main|master)$', ''      # GitHub zips are named project-main.zip
    $work = New-WorkDir $name
    $script:LogFile = Join-Path $work "build-log.txt"
    if ($item.PSIsContainer) {
        $root = $item.FullName
    }
    elseif ($item.Extension -ieq ".zip") {
        Step "Unpacking $($item.Name)"
        $unz = Join-Path $work "source"
        if (Test-Path -LiteralPath $unz) { Remove-Item -LiteralPath $unz -Recurse -Force }
        Expand-Archive -LiteralPath $item.FullName -DestinationPath $unz -Force
        $root = Get-ProjectRoot $unz
    }
    elseif ($item.Extension -match '^\.slnx?$') {
        $mode = "sln"
        $root = $item.DirectoryName
    }
    elseif ($item.Name -ieq "CMakeLists.txt") {
        $root = $item.DirectoryName
    }
    else {
        Fail "Build It doesn't know what to do with '$($item.Name)'." "Drop the whole project folder, a .zip from GitHub, a .sln, or .c/.cpp files."
    }
}
New-Item -ItemType File -Force -Path $script:LogFile | Out-Null
$dest = Join-Path $OutDir $name

if (-not $mode) {
    if (Test-Path -LiteralPath (Join-Path $root "CMakeLists.txt")) { $mode = "cmake" }
    else {
        $sln = Find-Solution $root
        if ($sln) { $mode = "sln"; $first = $sln }
    }
}
if (-not $mode) {
    # A folder of plain source files with no build system: compile them all together
    $src = @(Get-ChildItem -LiteralPath $root -File | Where-Object { $_.Extension -match '^\.(c|cpp|cc|cxx)$' })
    $other = Describe-Other $root
    if ($src.Count -gt 0 -and -not $other) {
        $mode = "loose"
        $looseFiles = @($src | ForEach-Object { $_.FullName })
    }
    elseif ($other) {
        Fail "this looks like $other." "Build It makes .exe files from C and C++ projects that use CMake or Visual Studio, or from plain .c/.cpp files."
    }
    else {
        Fail "there's no C/C++ code (or CMakeLists.txt / .sln) at the top of '$root'." "If you dropped a folder, drop the folder that contains CMakeLists.txt or the .sln."
    }
}

# Projects with submodules: GitHub's "Download ZIP" leaves those folders empty
if ($mode -ne "loose" -and (Test-Path -LiteralPath (Join-Path $root ".gitmodules"))) {
    if (Test-Path -LiteralPath (Join-Path $root ".git")) {
        $git = Find-Git $vs
        if ($git) { Run $git @("-C", $root, "submodule", "update", "--init", "--recursive") "Fetching submodules" | Out-Null }
    } else {
        Warn "Note: this project uses 'submodules' (other projects inside it), and a ZIP from GitHub"
        Warn "leaves those out. If the build fails, run Build It again and paste the GitHub address instead."
    }
}

Say ""
Say "   Project:  $name"
Say "   Type:     $(switch ($mode) { 'cmake' { 'CMake project' } 'sln' { 'Visual Studio solution' } default { 'plain source files' } })"
Say "   Log:      $($script:LogFile)" DarkGray

$built = @()
switch ($mode) {
    "cmake" { $built = Build-CMake $root $vs $work $dest $name }
    "sln"   { $built = Build-Solution $first $vs $dest }
    "loose" { $built = Build-LooseFiles $looseFiles $vs $work $dest $name }
}

if (@($built).Count -eq 0) {
    Fail "it built, but no .exe came out." "Some projects build a library (.lib / .dll) for other programs to use rather than a program. Check the project's README."
}
Copy-Item -LiteralPath $script:LogFile -Destination (Join-Path $dest "build-log.txt") -Force

Write-Host ""
Good "Done! Your program is in:"
Good "   $dest"
foreach ($b in $built) { Say "   - $($b.Name)" White }
if (-not $NoPause) { Start-Process explorer.exe $dest }
Finish 0
