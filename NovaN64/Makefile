CXX = g++
CXXFLAGS = -std=c++20 -Wall -Wextra -O2 -I.

SRC = Core/Memory/Bus.cpp Core/CPU/R4300i.cpp Core/RCP/RSP.cpp Core/RCP/RDP.cpp Core/System/N64System.cpp main.cpp

all: NovaN64

NovaN64: $(SRC)
	$(CXX) $(CXXFLAGS) -o NovaN64 $(SRC)

demo: NovaN64
	./NovaN64 --demo

clean:
	rm -f NovaN64
