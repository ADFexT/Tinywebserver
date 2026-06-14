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

SERVER_OBJS = $(SERVER_SRCS:.cpp=.o)
SERVER_DEPS = $(SERVER_SRCS:.cpp=.d)

.PHONY: all server client clean

all: server client

server: $(SERVER_OBJS)
	$(CXX) -o $@ $^ $(LDFLAGS)

client: test_client/client.cpp
	$(CXX) $(CXXFLAGS) -o $@ $< -pthread

# 编译规则 + 自动生成头文件依赖
%.o: %.cpp
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

-include $(SERVER_DEPS)

clean:
	rm -f server client src/*.o src/*.d
