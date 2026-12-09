CC         ?= cc
PKG_CONFIG ?= pkg-config

CFLAGS ?= -O2
CFLAGS += -Wall -Wextra
CFLAGS += $(shell $(PKG_CONFIG) --cflags libcjson)

LDLIBS += $(shell $(PKG_CONFIG) --libs libcjson)

TARGET := fru
SRC    := fru.c

EXAMPLE_OUT ?= fru.bin
BOARD_DATE  ?= 15/01/2026 00:00:00

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS) $(LDLIBS)

example: $(TARGET)
	./$(TARGET) -g -o $(EXAMPLE_OUT) \
		--chassis-type 0x17 \
		--chassis-pn CHASSIS_PN \
		--chassis-serial CHASSIS_SERIAL \
		--board-mfg mlsd \
		--board-pname BOARD_PNAME \
		--board-serial BOARD_SERIAL \
		--board-pn BOARD_PN \
		--board-file BOARD_FILE \
		--board-custom BOARD_CUSTOM \
		--board-date "$(BOARD_DATE)" \
		--prod-mfg mlsd \
		--prod-name PROD_NAME \
		--prod-modelpn PROD_MODELPN \
		--prod-version PROD_VERSION \
		--prod-serial PROD_SERIAL \
		--prod-atag PROD_ATAG \
		--prod-file PROD_FILE

clean:
	rm -f $(TARGET)

.PHONY: all clean example
