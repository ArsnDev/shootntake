# Shoot N Take

C++20, epoll, WebSocket 기반의 실시간 멀티플레이 브라우저 게임 서버입니다.

브라우저 클라이언트는 WebSocket으로 서버에 연결하고, 서버는 입력을 처리한 뒤 월드 상태를 모든 클라이언트에 동기화합니다.

## Features

- Linux epoll 기반 non-blocking I/O
- 클라이언트별 Session, RX/TX RingBuffer 관리
- WebSocket HTTP Upgrade 및 frame 파싱
- Binary 게임 프로토콜
- 서버 tick 기반 WASD 이동
- Server Authority 판정

## Architecture

```text
Browser Canvas
↕ WebSocket
EpollServer
↕
Session (RX/TX RingBuffer)
↕
GameProtocol
↕
World
```

## Protocol

Client -> Server

```text
InputState
[0x01][inputFlags]

Shoot
[0x02][targetX 2B][targetY 2B]
```

Server -> Client

```text
PlayerAssigned
[0x80][playerId 4B]

WorldSnapshot
[0x81][playerCount 2B][players...]

Player
[playerId 4B][x 2B][y2B][alive 1B]
```

## Build

Requirements
- Linux
- C++ 20 compiler
- CMake
- Ninja
- OpenSSL development package

```bash
cmake -S . -B build -G Ninja
cmake --build build
```

Run

```bash
./build/server
```

Controls
- WASD: 이동
- Canvas 클릭: 사거리 안의 위치로 발사

Current Implementation
- 현재는 실시간 이동, snapshot 동기화, 클릭 기반 hitscan 공격, 즉시 리스폰까지 구현되어있습니다.