# With Cygwin, use build.sh instead.
# Build with MSYS2 UCRT64:  mingw32-make        (app)
#                           mingw32-make test   (parser tests)
CXX      := g++
RC       := windres
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wpedantic -DUNICODE -D_UNICODE \
            -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -MMD -MP
LDFLAGS  := -static -municode -mwindows
LDLIBS   := -lcomdlg32 -lcomctl32 -ldwmapi -luxtheme -lshell32 -lgdi32 -lole32

BUILD := build
CORE  := $(BUILD)/markdown.o $(BUILD)/stats.o
APP   := $(BUILD)/main.o $(BUILD)/editor.o $(BUILD)/files.o $(BUILD)/darkmode.o $(BUILD)/printing.o $(BUILD)/winmd.res.o

vpath %.cpp src/core src/app tests

.PHONY: all test run clean

all: $(BUILD)/winmd.exe

$(BUILD)/winmd.exe: $(APP) $(CORE)
	$(CXX) $(LDFLAGS) $^ -o $@ $(LDLIBS)

$(BUILD)/test_core.exe: $(BUILD)/test_core.o $(CORE)
	$(CXX) -static $^ -o $@

$(BUILD)/%.o: %.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/winmd.res.o: res/winmd.rc res/winmd.ico src/app/resource.h | $(BUILD)
	$(RC) $< -o $@

$(BUILD):
	mkdir $(BUILD)

test: $(BUILD)/test_core.exe
	./$(BUILD)/test_core.exe

run: all
	./$(BUILD)/winmd.exe

clean:
	rm -rf $(BUILD)

-include $(wildcard $(BUILD)/*.d)
