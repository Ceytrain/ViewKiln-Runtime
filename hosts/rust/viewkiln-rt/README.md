# `viewkiln-rt` — Rust Embassy / `no_std` Runtime Binding

Thin, zero-`malloc` Rust crate wrapping ViewKiln's frozen C99 engine (`core/runtime/sources.json`).

## Features
- `default = ["hmr"]`: includes live HMR transport receiver.
- `--no-default-features`: strips `vk_hmr.c` to **0 bytes** in production builds while keeping Flash/OTA `reload` intact.
- **4-Port Traits**: `DisplayPort`, `TransportPort`, `StoragePort`, and declarative `CapabilityEntry` with compile-time `const fn hash_name()` (zero magic numbers).

## Verify Locally
```bash
cargo test --manifest-path core/runtime/hosts/rust/viewkiln-rt/Cargo.toml
cargo test --manifest-path core/runtime/hosts/rust/viewkiln-rt/Cargo.toml --no-default-features
```
