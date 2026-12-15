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

all: $(B)/rcc

$(RAICHO)/include/raicho.h:
	git submodule update --init --recursive

$(LIB): $(RAICHO)/include/raicho.h
	$(MAKE) -C $(RAICHO) build/libraicho.a

$(B)/%.o: src/%.c src/rcc.h | $(B)
	$(CC) $(ALL_CFLAGS) -c $< -o $@

$(B):
	mkdir -p $(B)

$(B)/rcc: $(OBJ) $(LIB)
	$(CC) $(OBJ) $(LIB) -lm -o $@

check: $(B)/rcc
	sh tests/c/run.sh
	sh tests/cross.sh

clean:
	rm -rf $(B)
	-$(MAKE) -C $(RAICHO) clean

.PHONY: all check clean
