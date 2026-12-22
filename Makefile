# rcc - a C99/C11 compiler on top of Raicho (embedded as a git submodule)
CC ?= cc
CFLAGS ?= -O2 -g
RAICHO := third_party/raicho
B ?= build
INCDIR ?= $(CURDIR)/include
ALL_CFLAGS := -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -I$(RAICHO)/include -DRCC_INCDIR='"$(INCDIR)"' $(CFLAGS)
SRC := $(wildcard src/*.c)
OBJ := $(SRC:src/%.c=$(B)/%.o)
LIB := $(RAICHO)/build/libraicho.a

all: $(B)/rcc libs libc libc-cross $(B)/crt_win.o

# static libraries: librcc.a (the compiler as a library, API in api/rcc.h) and libraicho.a (the backend);
# on Windows (or WINLIB=1) they are also provided as rcc.lib / raicho.lib
LIBOBJ := $(filter-out $(B)/main.o,$(OBJ))
libs: $(B)/librcc.a $(B)/libraicho.a
$(B)/librcc.a: $(LIBOBJ)
	rm -f $@
	$(AR) rcs $@ $(LIBOBJ)
$(B)/libraicho.a: $(LIB) | $(B)
	cp $(LIB) $@
ifneq (,$(or $(WINLIB),$(findstring Windows,$(OS))))
libs: $(B)/rcc.lib $(B)/raicho.lib
$(B)/rcc.lib: $(B)/librcc.a
	cp $< $@
$(B)/raicho.lib: $(B)/libraicho.a
	cp $< $@
endif

$(RAICHO)/include/raicho.h:
	git submodule update --init --recursive

$(LIB): $(RAICHO)/include/raicho.h FORCE
	$(MAKE) -C $(RAICHO) build/libraicho.a

FORCE:
.PHONY: FORCE

$(B)/%.o: src/%.c src/rcc.h api/rcc.h $(wildcard src/*.inc src/*.h) | $(B)
	$(CC) $(ALL_CFLAGS) -c $< -o $@

$(B):
	mkdir -p $(B)

$(B)/rcc: $(OBJ) $(LIB)
	$(CC) $(OBJ) $(LIB) -lm -o $@

# the built-in C library (x86_64 Linux), compiled by rcc itself and archived by tools/mkar
LIBC_SRC := unix string ctype malloc stdlib stdio printf scanf math time libgcc extra sys
LIBC_OBJ := $(patsubst %,$(B)/libc/%.o,$(LIBC_SRC)) $(B)/libc/crt.o
$(B)/crt_win.o: libc/crt_win.c $(B)/rcc
	$(B)/rcc -target x86_64-windows -nostdlibinc -c $< -o $@

libc: $(B)/libc.a
$(B)/libc.a: $(LIBC_OBJ) $(B)/mkar
	$(B)/mkar $@ $(LIBC_OBJ)
$(B)/mkar: tools/mkar.c | $(B)
	$(CC) -O1 tools/mkar.c -o $@
$(B)/libc/%.o: libc/%.c libc/internal.h $(B)/rcc
	mkdir -p $(B)/libc
	$(B)/rcc -nostdlibinc -Ilibc -c $< -o $@
$(B)/libc/crt.o: libc/crt_x86_64.s $(B)/rcc
	mkdir -p $(B)/libc
	$(B)/rcc -c $< -o $@

# the same library for aarch64 and riscv64 Linux (start-up code is encoded by tools/mkcrt)
LIBC_CROSS_OBJ = $(patsubst %,$(B)/libc-$(1)/%.o,$(LIBC_SRC)) $(B)/libc-$(1)/crt.o
libc-cross: $(B)/libc-aarch64.a $(B)/libc-riscv64.a
$(B)/mkcrt: tools/mkcrt.c $(LIB) | $(B)
	$(CC) -O1 -I$(RAICHO)/include tools/mkcrt.c $(LIB) -lm -o $@
define CROSS_RULES
$$(B)/libc-$(1)/%.o: libc/%.c libc/internal.h $$(B)/rcc
	mkdir -p $$(B)/libc-$(1)
	$$(B)/rcc -target $(1)-linux -nostdlibinc -Ilibc -c $$< -o $$@
$$(B)/libc-$(1)/crt.o: $$(B)/mkcrt
	mkdir -p $$(B)/libc-$(1)
	$$(B)/mkcrt $(1) $$@
$$(B)/libc-$(1).a: $$(call LIBC_CROSS_OBJ,$(1)) $$(B)/mkar
	$$(B)/mkar $$@ $$(call LIBC_CROSS_OBJ,$(1))
endef
$(eval $(call CROSS_RULES,aarch64))
$(eval $(call CROSS_RULES,riscv64))
.PHONY: libc libc-cross

check: $(B)/rcc $(B)/libc.a
	sh tests/multi.sh
	sh tests/driver.sh
	sh tests/shared.sh
	sh tests/asm.sh
	sh tests/asmfile.sh
	sh tests/libc.sh
	sh tests/win.sh
	sh tests/c/run.sh
	sh tests/cross.sh
	sh tests/abi/run.sh
	sh tests/abi/cross.sh

clean:
	rm -rf $(B)
	-$(MAKE) -C $(RAICHO) clean

.PHONY: all check clean libs
