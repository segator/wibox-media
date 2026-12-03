# Tasks

## 1. Specify the Build Environment

- [x] 1.1 Define a build image reproducible from public inputs.
- [x] 1.2 Define the ELF/ABI contract for cross-built runtime binaries.

## 2. Build Image

- [x] 2.1 Add `build-image/` with the pinned toolchain, PJSIP and headers.
- [x] 2.2 Add the image workflow publishing to `ghcr.io/<owner>/wibox-build`.
- [x] 2.3 Default the firmware workflow to the owner's image.

## 3. Verification

- [x] 3.1 Add `make verify-abi` and run it in the firmware workflow.
- [x] 3.2 Run `make test`, `make build`, `make verify-image` in CI on the image.
- [x] 3.3 Compare the built daemon's ELF characteristics with v0.18.1.
- [ ] 3.4 Validate the daemon on a WiBox with `make deploy-runtime` (needs explicit approval).
