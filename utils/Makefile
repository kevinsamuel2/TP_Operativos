include settings.mk

################################################################################

outname = lib/lib$(1).a

define compile_out
	$(AR) $(ARFLAGS) "$@" $^
endef

define compile_objs
	$(CC) $(CFLAGS) -c -o "$@" $< $(IDIRS:%=-I%)
endef

################################################################################

NAME := $(notdir $(abspath .))

CC=gcc
AR=ar
ARFLAGS=rcs
MAKE=make --no-print-directory

SRCS_C := tcp_server/tcp_server.c
SRCS_C += $(shell find src -iname "*.c" 2>/dev/null)

SRCS_H := tcp_server/tcp_server.h tcp_client/tcp_client.h
SRCS_H += $(shell find src -iname "*.h" 2>/dev/null)

DEPS = $(foreach SHL,$(SHARED_LIBPATHS),$(SHL:%=%/lib/lib$(notdir $(SHL)).so)) \
	$(foreach STL,$(STATIC_LIBPATHS),$(STL:%=%/lib/lib$(notdir $(STL)).a))

IDIRS += . tcp_server $(addsuffix /src,$(SHARED_LIBPATHS) $(STATIC_LIBPATHS) .) /usr/local/include

LIBDIRS = $(addsuffix /lib,$(SHARED_LIBPATHS) $(STATIC_LIBPATHS)) /usr/local/lib
RUNDIRS = $(SHARED_LIBPATHS:%=$(shell pwd)/%/lib)

OBJS = obj/tcp_server.o $(patsubst src/%.c,obj/%.o,$(filter src/%,$(SRCS_C)))

OUT = $(call outname,$(NAME))

TESTS_DIR=tests
TESTS_C += $(shell find $(TESTS_DIR)/ -iname "*.c" 2>/dev/null)
TEST_OBJS = $(filter-out $(TEST_EXCLUDE), $(TESTS_C)) $(filter-out $(TEST_EXCLUDE), $(OBJS))

TEST = bin/$(NAME)_tests

.PHONY: all
all: debug

.PHONY: debug
debug: CFLAGS = $(CDEBUG)
debug: $(OUT)

.PHONY: release
release: CFLAGS = $(CRELEASE)
release: $(OUT)

.PHONY: test
test: CFLAGS = $(CDEBUG)
test: $(TEST)

.PHONY: clean
clean:
	-rm -rfv $(dir $(TEST) $(OBJS) $(OUT))
	-for dir in $(SHARED_LIBPATHS) $(STATIC_LIBPATHS); do $(MAKE) -C $$dir clean; done

$(OUT): $(OBJS) | $(dir $(OUT))
	$(call compile_out)

$(TEST): $(TEST_OBJS) $(DEPS) | $(dir $(TEST))
	$(CC) $(CFLAGS) -o "$@" $^ $(IDIRS:%=-I%) $(LIBDIRS:%=-L%) $(RUNDIRS:%=-Wl,-rpath,%) $(LIBS:%=-l%) -lcspecs

obj/tcp_server.o: tcp_server/tcp_server.c tcp_server/tcp_server.h $(DEPS) | $(dir $(OBJS))
	$(CC) $(CFLAGS) -c -o "$@" $< $(IDIRS:%=-I%)

obj/%.o: src/%.c $(SRCS_H) $(DEPS) | $(dir $(OBJS))
	$(call compile_objs)

.SECONDEXPANSION:
$(DEPS): $$(shell find $$(patsubst %lib/,%src/,$$(dir $$@)) \( -iname "*.c" -or -iname "*.h" \) 2>/dev/null)
	$(MAKE) -C $(patsubst %lib/,%,$(dir $@)) 3>&1 1>&2 2>&3 | sed -E 's,(src/)[^ ]+\.(c|h)\:,$(patsubst %lib/,%,$(dir $@))&,' 3>&2 2>&1 1>&3

$(sort $(dir $(OUT) $(OBJS))):
	mkdir -pv $@
