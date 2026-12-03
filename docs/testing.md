# Test Layers And Coverage

See also [Testing Strategy](testing_strategy.md) for the CI gates and evidence
levels.

WiBox Media uses several test layers because a host runner cannot honestly
reproduce the GK7102S analog front end, GADI drivers or MTD flash behavior.
Coverage numbers are regression gates, not a claim that hardware behavior is
perfect.

## Host layers

1. Pure C tests exercise state machines, parsers, range handling and concurrent
   call-session sequencing.
2. Integration tests use real local sockets for MQTT, RTSP and Prometheus while
   replacing only the remote broker or physical device boundary.
3. Hardware-contract tests replace UART, watchdog, GADI and MTD syscalls and
   verify exact frames, ioctl order, limits and failure handling.
4. Image and boot-contract tests inspect the generated cramfs and production
   scripts.
5. Device smoke tests remain necessary for analog audio, real camera content,
   Sofia warmup and actual watchdog/MTD behavior.

## Coverage gate

Run:

```bash
make coverage
```

The coverage runner uses GCC `gcov` line and branch instrumentation. Each listed
production module has its own minimum, so a well-covered small module cannot
hide a regression in another module. The per-module line and branch floors are
the `TARGETS` table in `tests/code_coverage.py`, which covers the daemon's state
machines and parsers as well as `firmware_update.c` and the video worker.

These are floors, not targets. New host-testable modules are added as their
hardware boundaries are isolated. CI fails when coverage drops below a floor.

## Evidence rules

- A mocked test may prove orchestration, command bytes and failure recovery.
- It may not claim that an analog signal, camera sensor or kernel driver works.
- A source-text assertion is acceptable only for packaging or boot-script
  invariants, never as a substitute for runtime behavior.
- Every OpenSpec scenario must map to an automated host test, an image contract
  or an explicitly named device smoke test. The traceability validator rejects
  missing mappings.
