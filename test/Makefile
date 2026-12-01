# Host unit tests for the standalone egg's logic (../catwalk_egg/src/core). No board needed.
#
#   make -C standalone/test
#
# Set LUNA_SCREENS_DIR=<dir> to also write the screens the tests draw there as .ppm pictures.

CORE := ../catwalk_egg/src/core
ART := ../catwalk_egg/src/art
BUILD := build

CXXFLAGS ?= -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer
CFLAGS ?= -std=c11 -O2 -g -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS += -fsanitize=address,undefined -lm

SRCS := $(wildcard $(CORE)/*.cpp) $(wildcard *.cpp)
CSRCS := $(wildcard $(CORE)/*.c) $(ART)/cat_rig_data.c
OBJS := $(patsubst %.cpp,$(BUILD)/%.o,$(notdir $(SRCS))) $(patsubst %.c,$(BUILD)/%.o,$(notdir $(CSRCS)))
DEPS := $(OBJS:.o=.d)

vpath %.cpp $(CORE) .
vpath %.c $(CORE) $(ART)

.PHONY: test clean
test: $(BUILD)/run_tests
	./$(BUILD)/run_tests

$(BUILD)/run_tests: $(OBJS)
	$(CXX) -o $@ $^ $(LDFLAGS)

$(BUILD)/%.o: %.cpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c -o $@ $<

# The rig is one 5.5 MB string: no sanitizers or optimiser needed to compile it.
$(BUILD)/cat_rig_data.o: $(ART)/cat_rig_data.c | $(BUILD)
	$(CC) -std=c11 -O0 -c -o $@ $<

$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c -o $@ $<

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)

-include $(DEPS)
