CXX      = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -pthread -Iinclude
LDFLAGS  = -pthread -lmysqlclient

SERVER_SRCS = \
	src/main.cpp \
	src/ConnectionReceiver.cpp \
	src/ConnectionProcessor.cpp \
	src/HttpParser.cpp \
	src/HttpResponse.cpp \
	src/StaticFileService.cpp \
	src/MimeType.cpp \
	src/LogQueue.cpp \
	src/AccessLogger.cpp \
	src/ErrorLogger.cpp \
	src/MySqlPool.cpp \
	src/DbWriter.cpp \
	src/ServerConfig.cpp

.PHONY: all server client clean

all: server client

server: $(SERVER_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

client: test_client/client.cpp
	$(CXX) $(CXXFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f server client
