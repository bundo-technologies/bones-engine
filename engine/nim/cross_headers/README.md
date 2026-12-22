# Cross-compilation header shims

Nim's `dynlib` imports emit `#include "<library>"` (for example
`#include "winmm"`) instead of the header named in the `header` pragma. These
extension-less files forward those names to the real MinGW-w64 headers so the
C generated for a Windows target compiles with Zig's bundled mingw headers.
