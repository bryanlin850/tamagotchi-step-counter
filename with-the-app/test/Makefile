# Host unit tests for the firmware's pure logic (lunagotchi/src/core). No board needed.
#
#   make -C test
#
# The only dependency is ArduinoJson, which is header-only. The default path is where Arduino
# IDE 2 on a Mac installs it; CI passes its own.

ARDUINOJSON_DIR ?= $(HOME)/Documents/Arduino/libraries/ArduinoJson/src
CORE := ../catwalk_egg/src/core
BUILD := build

CXXFLAGS ?= -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer
CPPFLAGS += -isystem $(ARDUINOJSON_DIR)
# GCC still reports ArduinoJson's inlined internals as maybe-uninitialized; clang does not know the flag.
ifeq ($(findstring clang,$(shell $(CXX) --version)),)
CXXFLAGS += -Wno-maybe-uninitialized
endif
LDFLAGS += -fsanitize=address,undefined

SRCS := $(wildcard $(CORE)/*.cpp) $(wildcard *.cpp)
OBJS := $(patsubst %.cpp,$(BUILD)/%.o,$(notdir $(SRCS)))
DEPS := $(OBJS:.o=.d)

vpath %.cpp $(CORE) .

.PHONY: test clean
test: $(BUILD)/run_tests
	./$(BUILD)/run_tests

$(BUILD)/run_tests: $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $^

$(BUILD)/%.o: %.cpp | $(BUILD)
	@test -f $(ARDUINOJSON_DIR)/ArduinoJson.h || { echo "ArduinoJson not found in $(ARDUINOJSON_DIR); pass ARDUINOJSON_DIR=..."; exit 1; }
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c -o $@ $<

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)

-include $(DEPS)
