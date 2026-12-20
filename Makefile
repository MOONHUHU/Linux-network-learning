# Compiler
CXX = g++

# Compiler flags
CXXFLAGS = -std=c++17 -Wall -Wextra

# Default target
.PHONY: all blocking nonblocking reactor clean

all: blocking nonblocking reactor

# Blocking Echo Server
blocking: echo_server

echo_server: blocking_echo_server.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

# Non-blocking Echo Server
nonblocking: nonblocking_echo_server

nonblocking_echo_server: nonblocking_echo_server.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

# Reactor Echo Server
reactor: reactor_echo_server

reactor_echo_server: Reactor_nonblocking_echo_server.cpp
	$(CXX) $(CXXFLAGS) $< -o $@

# Clean generated executable files
clean:
	rm -f blocking_echo_server nonblocking_echo_server reactor_echo_server