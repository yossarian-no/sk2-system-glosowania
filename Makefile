server: server.cpp
	g++ -std=c++17 -Wall -Wextra -o server server.cpp

clean:
	rm -f server
