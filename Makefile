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

all: $(B)/rcc libs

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

check: $(B)/rcc
	sh tests/multi.sh
	sh tests/driver.sh
	sh tests/shared.sh
	sh tests/asm.sh
	sh tests/asmfile.sh
	sh tests/c/run.sh
	sh tests/cross.sh
	sh tests/abi/run.sh
	sh tests/abi/cross.sh

clean:
	rm -rf $(B)
	-$(MAKE) -C $(RAICHO) clean

.PHONY: all check clean libs
