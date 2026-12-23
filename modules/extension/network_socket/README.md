# network_socket

The module holds one TCP connection, one listening socket and the wait on many of them, the one place
the distributed layer meets the operating system's socket interface. It is an internal module: its
headers reach the modules that name it and the tests, and are never installed. It is built with the
distributed layer, under `SR_ENABLE_DISTRIBUTED`, and every name it declares is in
`SushiRuntime::Distributed`.

It depends on `core`, `transport` and `log`, and on `ws2_32` on Windows.

## Public entry points

| Header | Holds |
| --- | --- |
| `socket.hpp` | `Socket`, one connection that moves whole byte ranges, and `K_WAIT_FOREVER` |
| `listener.hpp` | `Listener`, a listening socket that hands out its connections |
| `socket_wait.hpp` | `wait_any_readable()` |
| `socket_result.hpp` | `SocketResult` and `SocketStatus`, how a call ended; `describe()` and `describe_os_error()`, the words for it |
| `socket_option.hpp` | `SocketOptionSetter`, `set_socket_option()` |
| `native_socket_handle.hpp` | `NativeSocketHandle`, `K_INVALID_SOCKET_HANDLE` |
| `network_socket_log_category.hpp` | `K_NETWORK_SOCKET_LOG_CATEGORY`, the module's category, `sushiruntime.network_socket` |

## The two platforms

Winsock and the POSIX sockets share most of their calls: `connect`, `recv`, `send`, `bind`, `accept` and
`getaddrinfo` have the same names and the same meaning, and the module writes each of them once.
`source/socket_platform.hpp` declares the rest. `socket_platform_windows.cpp` and
`socket_platform_posix.cpp` define it, and each compiles to nothing on the other platform.

| What differs | Windows | POSIX |
| --- | --- | --- |
| The start of the service | `WSAStartup`, once for the process | none |
| A new socket | non-blocking | non-blocking and closed on `exec`; macOS also gets `SO_NOSIGPIPE` |
| The port of a listener | `SO_EXCLUSIVEADDRUSE` | `SO_REUSEADDR` |
| A wait on one socket | `select`, which reports a refused connect on every version of Windows 10 | `poll` |
| A wait on many | `WSAPoll` | `poll`, begun again after a signal |
| What an error means | the codes of `WSAGetLastError()` | the codes of `errno` |

The types and flags that only have other names, such as `SOCKET` and `int`, get one name in
`socket_api_windows.hpp` and `socket_api_posix.hpp`.

## socket_wait.hpp

`wait_any_readable()` waits until one of many sockets has something to read, a listener has a connection
to take, or a socket has ended, and says for each whether the next call on it returns at once. The
sockets are named by `native_handle()`, so a list may mix connections and a listener. The master's
accept thread waits this way on its listener and on every connection that has proved nothing yet.

## What the module logs

A connection, connected or accepted, asks the OS for `TCP_NODELAY` once. When the OS refuses, the
module logs one `WARN` with the peer (the listener's address for an accepted connection, since the
accept call does not read the peer's) and the OS error, and the connection goes on with Nagle's
delay. The line is written once per connection by construction. Every other failure is returned
as a `SocketResult` and logged by whoever holds it.

`Socket::connect()` and `Listener::accept()` take the setter of that option as a last parameter, a
`SocketOptionSetter`. It receives the socket, the level, the option and the value, and returns 0 or
the OS error. The default is `set_socket_option()`, which calls `setsockopt`, so a caller that passes
nothing meets the system; a test passes a setter that returns an error and reads the `WARN`.
