CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -O2

shell: shell.cpp
	$(CXX) $(CXXFLAGS) shell.cpp -o shell

run: shell
	./shell

test: shell
	bash tests.sh

clean:
	rm -f shell

.PHONY: run test clean