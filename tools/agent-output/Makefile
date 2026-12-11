# Standalone - not part of the Write build; used only by tools/agent-display.sh (`size`).
#
# The protocol XML is vendored in protocol/ (wlr-protocols, unstable/wlr-output-management-unstable-v1.xml)
# for the same reason as agent-pointer's: Arch's wayland-protocols does not ship the wlr-* extensions.

CFLAGS ?= -O2 -Wall -Wextra
WAYLAND_FLAGS := $(shell pkg-config --cflags --libs wayland-client)
SCANNER := wayland-scanner

PROTO := protocol/wlr-output-management-unstable-v1.xml
GEN_H := wlr-output-management-unstable-v1-client-protocol.h
GEN_C := wlr-output-management-unstable-v1-protocol.c

all: agent-output

$(GEN_H): $(PROTO)
	$(SCANNER) client-header $< $@

$(GEN_C): $(PROTO)
	$(SCANNER) private-code $< $@

agent-output: agent-output.c $(GEN_C) $(GEN_H)
	$(CC) $(CFLAGS) -I. -o $@ agent-output.c $(GEN_C) $(WAYLAND_FLAGS)

clean:
	rm -f agent-output $(GEN_H) $(GEN_C)

.PHONY: all clean
