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

if ! grep -Fq "[PMM] Bitmap allocator initialized (4 GiB address limit)" "$LOG_PATH"; then
    echo "PMM initialization marker was not found." >&2
    exit 1
fi

if ! grep -Fq "[PMM] Allocated 3 pages, reused 1, freed all 3" "$LOG_PATH"; then
    echo "PMM allocation/reuse test failed." >&2
    exit 1
fi

if ! grep -Fq "[PMM] Double-free protection passed" "$LOG_PATH"; then
    echo "PMM double-free protection test failed." >&2
    exit 1
fi

if ! grep -Fq "[PMM] Free-page accounting invariant passed" "$LOG_PATH"; then
    echo "PMM free-page accounting test failed." >&2
    exit 1
fi

if ! grep -Fq "[VMM] Existing Limine page tables attached via HHDM" "$LOG_PATH"; then
    echo "VMM did not attach to the bootloader page tables." >&2
    exit 1
fi

if ! grep -Fq "[VMM] Virtual region allocation, reuse and bounds tests passed" "$LOG_PATH"; then
    echo "VMM virtual region allocator tests failed." >&2
    exit 1
fi

if ! grep -Fq "[VMM] Integrated physical/virtual allocation and free passed" "$LOG_PATH"; then
    echo "Integrated VMM allocation/free test failed." >&2
    exit 1
fi

if ! grep -Fq "[VMM] Owned-region protection and reuse passed" "$LOG_PATH"; then
    echo "VMM ownership protection/reuse test failed." >&2
    exit 1
fi

if ! grep -Fq "[VMM] Invalid address/flag validation passed" "$LOG_PATH"; then
    echo "VMM invalid-input validation failed." >&2
    exit 1
fi

for marker in \
    "[HEAP] kmalloc alignment and coalescing passed" \
    "[HEAP] kcalloc zeroing and overflow checks passed" \
    "[HEAP] krealloc growth and data preservation passed" \
    "[HEAP] kfree release and PMM accounting passed"; do
    if ! grep -Fq "$marker" "$LOG_PATH"; then
        echo "Kernel heap test failed: $marker" >&2
        exit 1
    fi
done

if ! grep -Fq "[VMM] 4-level page mapping and unmapping passed" "$LOG_PATH"; then
    echo "VMM map/unmap test failed." >&2
    exit 1
fi

if ! grep -Fq "[VMM] Duplicate mapping protection passed" "$LOG_PATH"; then
    echo "VMM duplicate-mapping protection test failed." >&2
    exit 1
fi

echo "AstraOS QEMU smoke test passed."
