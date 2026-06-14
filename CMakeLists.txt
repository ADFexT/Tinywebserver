cmake_minimum_required(VERSION 3.14)
project(ReactorWebServer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Threads REQUIRED)
find_package(PkgConfig QUIET)

set(SERVER_SOURCES
    src/main.cpp
    src/ConnectionReceiver.cpp
    src/ConnectionProcessor.cpp
    src/HttpParser.cpp
    src/HttpResponse.cpp
    src/StaticFileService.cpp
    src/MimeType.cpp
    src/LogQueue.cpp
    src/AccessLogger.cpp
    src/ErrorLogger.cpp
    src/MySqlPool.cpp
    src/DbWriter.cpp
    src/ServerConfig.cpp
)

add_executable(server ${SERVER_SOURCES})
target_include_directories(server PRIVATE ${CMAKE_SOURCE_DIR}/include)

target_link_libraries(server PRIVATE Threads::Threads)

# MySQL client
find_path(MYSQL_INCLUDE_DIR mysql/mysql.h
    PATHS /usr/include /usr/local/include /usr/include/mysql)
find_library(MYSQL_CLIENT_LIB NAMES mysqlclient mariadb
    PATHS /usr/lib /usr/local/lib /usr/lib/x86_64-linux-gnu /usr/lib64)

if(MYSQL_INCLUDE_DIR AND MYSQL_CLIENT_LIB)
    target_include_directories(server PRIVATE ${MYSQL_INCLUDE_DIR})
    target_link_libraries(server PRIVATE ${MYSQL_CLIENT_LIB})
else()
    message(FATAL_ERROR "libmysqlclient not found. Install libmysqlclient-dev (Debian/Ubuntu) or mariadb-connector-c-devel (RHEL).")
endif()

# Echo test client (optional)
add_executable(client test_client/client.cpp)
target_link_libraries(client PRIVATE Threads::Threads)
