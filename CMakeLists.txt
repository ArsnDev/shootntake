cmake_minimum_required(VERSION 3.20)

project(shootntake LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(server
    server/main.cpp
    server/EpollServer.cpp
    server/RingBuffer/RingBuffer.cpp
    server/Session/Session.cpp
    server/WebSocket/WebSocketHandshake.cpp
    server/WebSocket/WebSocketFrameCodec.cpp
    server/Game/Protocol/GameProtocol.cpp
    server/Game/World/World.cpp
)

find_package(OpenSSL REQUIRED)

target_link_libraries(server PRIVATE OpenSSL::Crypto)
