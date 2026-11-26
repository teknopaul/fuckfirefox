CC      = gcc
GTK_CFLAGS  = $(shell pkg-config --cflags gtk+-3.0 webkit2gtk-4.1 2>/dev/null)
GTK_LIBS    = $(shell pkg-config --libs   gtk+-3.0 webkit2gtk-4.1 2>/dev/null)
CFLAGS  = -std=gnu11 -Wall -Wextra -g -O0 $(GTK_CFLAGS)
LDFLAGS = $(GTK_LIBS) -lm
SRCDIR  = src
OBJDIR  = target/obj
TARGET  = target/fuckfirefox

SRCS = $(SRCDIR)/main.c $(SRCDIR)/render.c $(SRCDIR)/esc2html.c $(SRCDIR)/md-view.c $(SRCDIR)/md4c/md4c.c
OBJS = $(patsubst $(SRCDIR)/%.c,$(OBJDIR)/%.o,$(SRCS))

.PHONY: all clean test check dirs test-esc2html

all: dirs $(TARGET)

dirs:
	mkdir -p $(OBJDIR) $(OBJDIR)/md4c target

$(OBJDIR)/%.o: $(SRCDIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

test: $(TARGET) test-esc2html
	@echo "Tests: run ./target/fuckfirefox <url>"

# Standalone unit tests, no GTK needed
TEST_CFLAGS = -std=gnu11 -Wall -Wextra -g -O0 -I$(SRCDIR)

target/tests/test_esc2html: tests/test_esc2html.c $(SRCDIR)/esc2html.c $(SRCDIR)/esc2html.h
	mkdir -p target/tests
	$(CC) $(TEST_CFLAGS) -o $@ tests/test_esc2html.c $(SRCDIR)/esc2html.c

test-esc2html: target/tests/test_esc2html
	./target/tests/test_esc2html

# No automated tests — check verifies the build compiles cleanly
check: $(TARGET)

clean:
	rm -rf $(OBJDIR) target/tests
	rm -f $(TARGET)

deb:
	sudo deploy/build-deb.sh
