# PC unit tests of game/: `make test`, `make sanitize`, `make screens` (PNGs of every screen).
MODE ?= plain
BUILD := build/$(MODE)
GAME := ../../game
CFLAGS := -std=c11 -g -O1 -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion -I$(GAME) -Ivendor/unity -I. -MMD -MP
ifeq ($(MODE),sanitize)
CFLAGS += -fsanitize=address,undefined -fno-sanitize-recover=all
endif
GAME_OBJ := $(patsubst $(GAME)/%.c,$(BUILD)/game/%.o,$(wildcard $(GAME)/*.c))
TESTS := $(patsubst %.c,$(BUILD)/%,$(wildcard test_*.c))

.PHONY: test sanitize screens clean
.SECONDARY:
test: $(TESTS)
	@fail=0; for t in $(TESTS); do echo "== $$(basename $$t)"; $$t || fail=1; done; exit $$fail
sanitize:
	@$(MAKE) --no-print-directory MODE=sanitize test
screens: $(BUILD)/screens
	$(BUILD)/screens build/screens

$(BUILD)/game/%.o: $(GAME)/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/unity.o: vendor/unity/unity.c
	@mkdir -p $(@D)
	$(CC) -g -c $< -o $@
$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/test_%: $(BUILD)/test_%.o $(GAME_OBJ) $(BUILD)/unity.o
	$(CC) $(CFLAGS) $^ -o $@
$(BUILD)/screens: $(BUILD)/screens.o $(GAME_OBJ)
	$(CC) $(CFLAGS) $^ -o $@
clean:
	rm -rf build
-include $(wildcard $(BUILD)/*.d $(BUILD)/game/*.d)
