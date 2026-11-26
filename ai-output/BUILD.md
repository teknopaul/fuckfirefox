# fuckfirefox build
- C, `make` (gtk+-3.0, webkit2gtk-4.1), output target/fuckfirefox
- Newer webkit/libsoup headers redeclare typedefs (valid C11, flagged by -std=c99 -pedantic).
  Fix: Makefile CFLAGS now `-std=gnu11 -Wall -Wextra` (dropped -pedantic).
- Remaining warning: src/render.c:947 "/*" within comment (harmless).
