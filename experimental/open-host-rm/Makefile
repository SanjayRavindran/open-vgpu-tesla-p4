CC      ?= gcc
CFLAGS  ?= -O2 -Wall -Wextra -Werror -fPIC -std=c11

LIB_TARGET := libopen-host-rm-gp104.so
UNIT_BIN   := test_open_host_rm_unit
PROBE_BIN  := gp104_bar0_probe

.PHONY: all test clean

all: $(LIB_TARGET) $(UNIT_BIN) $(PROBE_BIN)

$(LIB_TARGET): open_host_rm_gp104.c open_host_rm_gp104.h
	$(CC) $(CFLAGS) -Wl,-soname,$(LIB_TARGET) -shared -o $@ open_host_rm_gp104.c

$(UNIT_BIN): test_open_host_rm_unit.c $(LIB_TARGET)
	$(CC) $(CFLAGS) -o $@ test_open_host_rm_unit.c -L. -lopen-host-rm-gp104 -Wl,-rpath,'$$ORIGIN'

$(PROBE_BIN): gp104_bar0_probe.c $(LIB_TARGET)
	$(CC) $(CFLAGS) -o $@ gp104_bar0_probe.c -L. -lopen-host-rm-gp104 -Wl,-rpath,'$$ORIGIN'

test: $(UNIT_BIN)
	./$(UNIT_BIN)

clean:
	rm -f $(LIB_TARGET) $(UNIT_BIN) $(PROBE_BIN) *.o
