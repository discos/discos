#!/bin/bash
# Run from the DISCOS checkout with ACE available (or set ACE_ROOT).
set -eu
cd "$(dirname "$0")"
protocol=../../../Libraries/DiscosBackendProtocol
build=$(mktemp -d)
trap 'rm -f "$build/test" "$build/state" "$build/dmed"; rmdir "$build"' EXIT
"${CXX:-g++}" -std=c++14 -Wall -Wextra -I../include BackendStateTest.cpp -o "$build/state"
"$build/state"
ace_flags=()
if [ -n "${ACE_ROOT:-}" ]; then
    ace_flags=(-isystem "$ACE_ROOT" -L"$ACE_ROOT/lib")
fi
"${CXX:-g++}" -std=c++14 -Wall -Wextra -pthread -I../include -I"$protocol/include" \
    "${ace_flags[@]}" CommandChannelTest.cpp ../src/CommandChannel.cpp \
    "$protocol/src/command.cpp" "$protocol/src/protocol.cpp" -lACE -o "$build/test"
"$build/test"
"${CXX:-g++}" -std=c++14 -Wall -Wextra -pthread -I../include \
    "${ace_flags[@]}" DMedClientTest.cpp ../src/DMedClient.cpp -lACE -o "$build/dmed"
"$build/dmed"
