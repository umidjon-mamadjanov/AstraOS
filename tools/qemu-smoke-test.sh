#!/usr/bin/env bash
set -euo pipefail

ISO_PATH="${1:-build/astraos.iso}"
LOG_PATH="build/qemu-smoke-test.log"

if ! command -v qemu-system-x86_64 >/dev/null 2>&1; then
    echo "qemu-system-x86_64 is required." >&2
    exit 2
fi

set +e
timeout 15s qemu-system-x86_64 -M q35 -m 512M -cdrom "$ISO_PATH" \
    -display none -serial stdio -monitor none -no-reboot -no-shutdown \
    >"$LOG_PATH" 2>&1
QEMU_STATUS=$?
set -e

cat "$LOG_PATH"

# The prototype intentionally halts, so timeout is expected.
if [[ "$QEMU_STATUS" -ne 124 && "$QEMU_STATUS" -ne 0 ]]; then
    echo "QEMU exited unexpectedly: $QEMU_STATUS" >&2
    exit "$QEMU_STATUS"
fi

if ! grep -q "\[OK\] AstraOS kernel reached main entry" "$LOG_PATH"; then
    echo "Kernel boot marker was not found in the serial log." >&2
    exit 1
fi

if ! grep -q "\\[GDT\\] Kernel GDT loaded" "$LOG_PATH"; then
    echo "GDT initialization marker was not found in the serial log." >&2
    exit 1
fi

if ! grep -q "\\[IDT\\] 256 interrupt gates installed; legacy PIC masked" "$LOG_PATH"; then
    echo "IDT initialization marker was not found in the serial log." >&2
    exit 1
fi

if ! grep -Fq "[EXCEPTION] Breakpoint (#BP), vector 3" "$LOG_PATH"; then
    echo "INT3 breakpoint exception was not dispatched correctly." >&2
    exit 1
fi

if ! grep -q "\\[TEST\\] INT3 handler returned to kernel" "$LOG_PATH"; then
    echo "Kernel did not resume after the INT3 handler." >&2
    exit 1
fi

if ! grep -Fq "[PAGE_FAULT] #PF received, vector 14" "$LOG_PATH"; then
    echo "Page Fault handler was not invoked." >&2
    exit 1
fi

if ! grep -Fq "[PAGE_FAULT] CR2 matches the deliberate test address" "$LOG_PATH"; then
    echo "CR2 did not contain the expected fault address." >&2
    exit 1
fi

if ! grep -Fq "[PAGE_FAULT] Cause: page not present" "$LOG_PATH"; then
    echo "Page Fault error code was not decoded as not-present." >&2
    exit 1
fi

echo "AstraOS QEMU smoke test passed."
