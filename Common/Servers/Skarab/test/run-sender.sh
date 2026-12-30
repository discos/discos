#!/bin/bash
set -eu
cd "$(dirname "$0")"
protocol=../../../Libraries/DiscosBackendProtocol
build=$(mktemp -d)
stubs=(SkarabImpl.h acsThread.h BackendsDefinitionsC.h IRA LogFilter.h Definitions.h)
cleanup_sender_test() {
    for stub in "${stubs[@]}"; do rm -f "$build/$stub"; done
    rm -f "$build/sender"
    rmdir "$build"
}
trap cleanup_sender_test EXIT
for stub in "${stubs[@]}"; do touch "$build/$stub"; done
ace_flags=()
if [ -n "${ACE_ROOT:-}" ]; then
    ace_flags=(-isystem "$ACE_ROOT" -L"$ACE_ROOT/lib")
fi
"${CXX:-g++}" -std=c++14 -Wall -Wextra -pthread -I"$build" -I../include -I"$protocol/include" \
    "${ace_flags[@]}" SenderThreadTest.cpp ../src/CommandChannel.cpp \
    "$protocol/src/command.cpp" "$protocol/src/protocol.cpp" -lACE -o "$build/sender"
"$build/sender"
