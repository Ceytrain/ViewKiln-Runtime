//! ViewKiln `no_std` Rust / Embassy Runtime Binding (`viewkiln-rt`)
//!
//! Thin, zero-`malloc` Rust facade over the frozen ViewKiln C99 engine.
//! Designed for Embassy (`esp-hal`, `embassy-stm32`, `embassy-rp`, `embassy-nrf`)
//! and bare-metal `no_std` targets.
//!
//! - **Single source of truth**: `build.rs` compiles `core/runtime/sources.json`.
//! - **Zero-byte HMR stripping**: compile with `--no-default-features` to strip
//!   `vk_hmr.c` to 0 bytes while keeping Flash partition / OTA `reload` intact.

#![cfg_attr(not(any(test, feature = "std")), no_std)]

use core::ffi::{c_char, c_void};

/// Port 1: Display hardware abstraction for Embassy / bare-metal drivers.
pub trait DisplayPort {
    fn width(&self) -> i32;
    fn height(&self) -> i32;
    /// RGB565 framebuffer (or tile buffer) backing the draw target.
    fn framebuffer_mut(&mut self) -> &mut [u16];
    /// Flush a dirty rectangle to the physical panel (DMA / SPI / RGB).
    fn flush_region(&mut self, x: i32, y: i32, w: i32, h: i32);
}

/// Port 2: Transport stream abstraction (USB-CDC, UART, Wi-Fi TCP, BLE).
pub trait TransportPort {
    fn read(&mut self, dst: &mut [u8]) -> usize;
    fn write(&mut self, src: &[u8]);
}

/// Port 3: Persistent storage abstraction (Flash partition, LittleFS, SD).
pub trait StoragePort {
    fn load(&mut self, dst: &mut [u8]) -> Option<usize>;
    fn save(&mut self, src: &[u8]) -> bool;
}

/// Port 4: Declarative hardware capability entry (zero magic numbers).
pub struct CapabilityEntry {
    pub name: &'static str,
    pub description: &'static str,
    pub handler: fn(value: i32),
}

/// Compile-time FNV-1a 32-bit hash matching `vk_app_hash_name()` and `vk-compiler`.
pub const fn hash_name(name: &str) -> u32 {
    let bytes = name.as_bytes();
    let mut h: u32 = 0x811c_9dc5;
    let mut i = 0;
    while i < bytes.len() {
        h ^= bytes[i] as u32;
        h = h.wrapping_mul(0x0100_0193);
        i += 1;
    }
    h
}

/// Dispatch a received signal ID against a declarative capability table.
pub fn dispatch_capability(caps: &[CapabilityEntry], signal_id: u32, value: i32) -> bool {
    for cap in caps {
        if hash_name(cap.name) == signal_id {
            (cap.handler)(value);
            return true;
        }
    }
    false
}

/// Raw C99 ABI declarations from `viewkiln/workspace/vk_app.h`.
pub mod ffi {
    use super::*;

    extern "C" {
        pub fn vk_app_measure_ram(vkp: *const u8, vkp_size: u32) -> usize;
        pub fn vk_app_hash_name(name: *const c_char) -> u32;
        pub fn vk_app_current_screen_uid(app: *const c_void) -> u32;
        pub fn vk_app_set_progress(app: *mut c_void, uid: u32, percent: i32) -> bool;
    }
}

/// Measure exact zero-heap RAM workspace bytes needed for a `.vkp` bundle.
pub fn measure_ram(vkp_bundle: &[u8]) -> usize {
    if vkp_bundle.is_empty() {
        return 0;
    }
    unsafe { ffi::vk_app_measure_ram(vkp_bundle.as_ptr(), vkp_bundle.len() as u32) }
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::sync::atomic::{AtomicI32, Ordering};

    static LAST_VAL: AtomicI32 = AtomicI32::new(0);

    fn on_wifi(v: i32) {
        LAST_VAL.store(v, Ordering::SeqCst);
    }

    #[test]
    fn hash_name_matches_c_engine_and_compiler() {
        assert_eq!(hash_name("theme.toggle"), 1731285120u32);
        assert_eq!(hash_name("device.wifi"), 917033578u32);
        let c_hash = unsafe { ffi::vk_app_hash_name(b"theme.toggle\0".as_ptr() as *const c_char) };
        assert_eq!(c_hash, hash_name("theme.toggle"));
    }

    #[test]
    fn dispatches_declarative_capabilities_without_magic_numbers() {
        let caps = [CapabilityEntry {
            name: "device.wifi",
            description: "Toggle Wi-Fi radio",
            handler: on_wifi,
        }];
        assert!(dispatch_capability(&caps, hash_name("device.wifi"), 1));
        assert_eq!(LAST_VAL.load(Ordering::SeqCst), 1);
        assert!(!dispatch_capability(&caps, hash_name("unknown.cap"), 1));
    }

    #[test]
    fn measure_ram_rejects_invalid_blob_safely() {
        assert_eq!(measure_ram(b"NOT_A_VKP"), 0);
    }
}
