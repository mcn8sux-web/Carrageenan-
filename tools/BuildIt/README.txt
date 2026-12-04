BUILD IT - turn C / C++ code into a Windows program (.exe)
==========================================================

HOW TO USE
  Drag one of these onto "Build It.bat":
    - a project folder (for example one you unzipped from GitHub)
    - a .zip you downloaded from GitHub (the green "Code" button > "Download ZIP")
    - a Visual Studio solution file (.sln)
    - one or more .c or .cpp files
  Or double-click "Build It.bat" and paste a GitHub address, like
    https://github.com/DaveGamble/cJSON
  then press Enter.

  A window shows what it's doing. When it's done, the finished program opens in
  "Built Programs" on your Desktop, in a folder named after the project.

THE FIRST TIME
  If Microsoft's C++ compiler isn't installed, Build It offers to install it
  ("Visual Studio Build Tools", free from Microsoft). It's a big download
  (about 3-6 GB) and takes 10-30 minutes. Windows asks for permission: click Yes.
  You only do this once.
  Some projects also need Git (for downloading code); Build It offers to install
  that too.

  The first build of a project can take a while (Carrageenan: about 10 minutes,
  because it downloads and compiles the JUCE library). Building the same project
  again is much faster: only what changed is recompiled.

WHAT IT CAN BUILD
  - C and C++ projects that have a CMakeLists.txt file (most projects on GitHub)
  - Visual Studio projects (.sln)
  - Plain .c / .cpp files with no project file
  It explains what a project is if it can't build it (Python, Rust, Go,
  JavaScript, or Linux-only C code with just a Makefile).

IF IT FAILS
  It shows the last lines of the build log and where the full log is. Common
  reasons:
    - The project needs another library installed first. Its README.md on GitHub
      usually says which.
    - The project uses "submodules" and you dropped a GitHub ZIP, which leaves
      them out. Paste the GitHub address instead.
    - The code was written for Linux or Mac only.

CARRAGEENAN
  Drop the Carrageenan folder on it and you get Carrageenan.exe, built the same
  way as on GitHub (with ASIO and VST2 support). You don't have to, though:
  GitHub builds it for you on every change (see Carrageenan's README).

  Where things go:
    Finished programs:  Desktop\Built Programs\<project>
    Working files:      %LOCALAPPDATA%\BuildIt\<project>  (safe to delete any time)
