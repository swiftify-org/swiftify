/*
 * Swiftify, a spotify player for desktop
 * Copyright (C) 2026  shred0s
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

//! windows thread priority and power-throttling helpers for audio playback.
//!
//! cpal 0.16's wasapi backend tries to boost its render thread with
//! `SetThreadPriority(HANDLE(GetCurrentThreadId() as isize), ...)` (a thread
//! id instead of a handle), which silently fails and leaves the callback
//! thread at normal priority. registering the callback thread with mmcss
//! ("Pro Audio") and opting both audio threads out of ecoqos keeps playback
//! from stuttering under heavy load or while minimized.

use std::{ffi::c_void, ptr, sync::OnceLock};

const THREAD_PRIORITY_HIGHEST: i32 = 2;
const THREAD_PRIORITY_TIME_CRITICAL: i32 = 15;

// THREAD_INFORMATION_CLASS::ThreadPowerThrottling (processthreadsapi.h)
const THREAD_POWER_THROTTLING: i32 = 3;
const THREAD_POWER_THROTTLING_CURRENT_VERSION: u32 = 1;
const THREAD_POWER_THROTTLING_EXECUTION_SPEED: u32 = 0x1;

// AVRT_PRIORITY::AVRT_PRIORITY_HIGH (avrt.h)
const AVRT_PRIORITY_HIGH: i32 = 1;

const KERNEL32_DLL: [u16; 13] = [
    b'k' as u16,
    b'e' as u16,
    b'r' as u16,
    b'n' as u16,
    b'e' as u16,
    b'l' as u16,
    b'3' as u16,
    b'2' as u16,
    b'.' as u16,
    b'd' as u16,
    b'l' as u16,
    b'l' as u16,
    0,
];

const AVRT_DLL: [u16; 9] = [
    b'a' as u16,
    b'v' as u16,
    b'r' as u16,
    b't' as u16,
    b'.' as u16,
    b'd' as u16,
    b'l' as u16,
    b'l' as u16,
    0,
];

const PRO_AUDIO: [u16; 10] = [
    b'P' as u16,
    b'r' as u16,
    b'o' as u16,
    b' ' as u16,
    b'A' as u16,
    b'u' as u16,
    b'd' as u16,
    b'i' as u16,
    b'o' as u16,
    0,
];

#[repr(C)]
struct ThreadPowerThrottlingState {
    version: u32,
    control_mask: u32,
    state_mask: u32,
}

#[link(name = "kernel32")]
unsafe extern "system" {
    fn GetCurrentThread() -> *mut c_void;
    fn SetThreadPriority(thread: *mut c_void, priority: i32) -> i32;
    fn GetModuleHandleW(module_name: *const u16) -> *mut c_void;
    fn LoadLibraryW(lib_file_name: *const u16) -> *mut c_void;
    fn FreeLibrary(lib_module: *mut c_void) -> i32;
    fn GetProcAddress(module: *mut c_void, proc_name: *const u8) -> *const c_void;
}

type SetThreadInformationFn = unsafe extern "system" fn(
    thread: *mut c_void,
    information_class: i32,
    information: *const c_void,
    information_size: u32,
) -> i32;

type AvSetMmThreadCharacteristicsWFn =
    unsafe extern "system" fn(task_name: *const u16, task_index: *mut u32) -> *mut c_void;

type AvSetMmThreadPriorityFn =
    unsafe extern "system" fn(avrt_handle: *mut c_void, priority: i32) -> i32;

type AvRevertMmThreadCharacteristicsFn = unsafe extern "system" fn(avrt_handle: *mut c_void) -> i32;

struct Avrt {
    set_characteristics: AvSetMmThreadCharacteristicsWFn,
    set_priority: Option<AvSetMmThreadPriorityFn>,
    revert: AvRevertMmThreadCharacteristicsFn,
}

fn avrt() -> Option<&'static Avrt> {
    static AVRT: OnceLock<Option<Avrt>> = OnceLock::new();
    AVRT.get_or_init(|| {
        // SAFETY: `AVRT_DLL` is a NUL-terminated UTF-16 DLL name. The loaded
        // module stays resident for the life of the process so the cached
        // function pointers remain valid.
        let module = unsafe { LoadLibraryW(AVRT_DLL.as_ptr()) };
        if module.is_null() {
            return None;
        }
        // SAFETY: `module` is a valid module handle and each proc name is NUL-terminated ASCII.
        let set_characteristics =
            unsafe { GetProcAddress(module, b"AvSetMmThreadCharacteristicsW\0".as_ptr()) };
        let set_priority = unsafe { GetProcAddress(module, b"AvSetMmThreadPriority\0".as_ptr()) };
        let revert =
            unsafe { GetProcAddress(module, b"AvRevertMmThreadCharacteristics\0".as_ptr()) };
        if set_characteristics.is_null() || revert.is_null() {
            // SAFETY: `module` was returned by `LoadLibraryW` above and is not kept.
            unsafe {
                FreeLibrary(module);
            }
            return None;
        }
        // SAFETY: the non-null symbols match the Win32 `avrt.dll` signatures above.
        unsafe {
            Some(Avrt {
                set_characteristics: std::mem::transmute::<
                    *const c_void,
                    AvSetMmThreadCharacteristicsWFn,
                >(set_characteristics),
                set_priority: (!set_priority.is_null()).then(|| {
                    std::mem::transmute::<*const c_void, AvSetMmThreadPriorityFn>(set_priority)
                }),
                revert: std::mem::transmute::<*const c_void, AvRevertMmThreadCharacteristicsFn>(
                    revert,
                ),
            })
        }
    })
    .as_ref()
}

fn set_thread_information() -> Option<SetThreadInformationFn> {
    static FN: OnceLock<Option<SetThreadInformationFn>> = OnceLock::new();
    *FN.get_or_init(|| {
        // SAFETY: `KERNEL32_DLL` is a NUL-terminated UTF-16 name; `kernel32.dll`
        // is loaded for the entire lifetime of the process.
        let module = unsafe { GetModuleHandleW(KERNEL32_DLL.as_ptr()) };
        if module.is_null() {
            return None;
        }
        // SAFETY: `module` is a valid handle and the symbol name is NUL-terminated ASCII.
        let symbol = unsafe { GetProcAddress(module, b"SetThreadInformation\0".as_ptr()) };
        if symbol.is_null() {
            return None;
        }
        // SAFETY: the non-null symbol matches Win32 `SetThreadInformation`.
        Some(unsafe { std::mem::transmute::<*const c_void, SetThreadInformationFn>(symbol) })
    })
}

fn disable_thread_power_throttling() {
    let Some(set_thread_information) = set_thread_information() else {
        return;
    };
    let state = ThreadPowerThrottlingState {
        version: THREAD_POWER_THROTTLING_CURRENT_VERSION,
        control_mask: THREAD_POWER_THROTTLING_EXECUTION_SPEED,
        state_mask: 0,
    };
    // SAFETY: `state` matches Win32 `THREAD_POWER_THROTTLING_STATE` for `ThreadPowerThrottling`.
    unsafe {
        set_thread_information(
            GetCurrentThread(),
            THREAD_POWER_THROTTLING,
            ptr::from_ref(&state).cast::<c_void>(),
            std::mem::size_of::<ThreadPowerThrottlingState>() as u32,
        );
    }
}

/// keeps the calling thread registered with windows mmcss until the stream's
/// callback closure is dropped on the same thread as the stream stops.
pub(crate) struct OutputPriorityGuard {
    mmcss: Option<*mut c_void>,
}

// SAFETY: created lazily inside the WASAPI output callback on `cpal_wasapi_out`
// (starting as `None` in the outer closure when moved to that thread) and
// dropped on that same thread before it exits.
unsafe impl Send for OutputPriorityGuard {}

impl Drop for OutputPriorityGuard {
    fn drop(&mut self) {
        if let Some(handle) = self.mmcss.take()
            && let Some(avrt) = avrt()
        {
            // SAFETY: `handle` was returned by `AvSetMmThreadCharacteristicsW` on this thread.
            unsafe {
                (avrt.revert)(handle);
            }
        }
    }
}

/// promotes the current WASAPI render thread via MMCSS ("Pro Audio"), falling
/// back to `THREAD_PRIORITY_TIME_CRITICAL` if `avrt.dll` is unavailable.
pub(crate) fn promote_output_thread() -> OutputPriorityGuard {
    disable_thread_power_throttling();

    if let Some(avrt) = avrt() {
        let mut task_index: u32 = 0;
        // SAFETY: `PRO_AUDIO` is NUL-terminated UTF-16 and `task_index` is writable.
        let handle = unsafe { (avrt.set_characteristics)(PRO_AUDIO.as_ptr(), &mut task_index) };
        if !handle.is_null() {
            if let Some(set_priority) = avrt.set_priority {
                // SAFETY: `handle` is a live MMCSS task handle for the calling thread.
                unsafe {
                    set_priority(handle, AVRT_PRIORITY_HIGH);
                }
            }
            return OutputPriorityGuard {
                mmcss: Some(handle),
            };
        }
    }

    // SAFETY: changes only the calling thread's own priority.
    unsafe {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    }
    OutputPriorityGuard { mmcss: None }
}

/// raises the librespot decoder/DSP thread above normal workloads and opts it
/// out of EcoQoS throttling so it can keep the output queue fed under load.
pub(crate) fn promote_decoder_thread() {
    disable_thread_power_throttling();
    // SAFETY: changes only the calling thread's own priority.
    unsafe {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    }
}
