CXX      = g++
CXXFLAGS = -Wall -O2

all: vmtrace short-loop

vmtrace: main.cpp
	$(CXX) $(CXXFLAGS) -o vmtrace main.cpp

short-loop: short-loop.asm
	nasm -f elf64 short-loop.asm -o short-loop.o
	ld -o short-loop short-loop.o

clean:
	rm -f vmtrace short-loop short-loop.o

.PHONY: all clean
