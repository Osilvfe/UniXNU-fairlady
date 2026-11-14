// SPDX-License-Identifier: MIT



// The system allocator: mimalloc reserved its arenas with large mmaps, and on iPadOS 27 the kernel stopped the render server and
// SpringBoard with an exception inside that mmap (unix_mmap_prim_aligned from mi_arena_reserve), so the shell resprung.

use metal2vulkan::metal::{PixelFormat, PrimitiveType, TextureUsage};
use metal2vulkan::pipeline::{ColorAttachmentDescriptor, RenderPipelineDescriptor, StageSource};
use metal2vulkan_runtime::{
    BlitOption, ClearColor, CommandBuffer, CommandBufferStatus, Device, DeviceOptions, HostMemory, LoadAction,
    Origin, PipelineOptions, RenderPassDescriptor, ResourceOptions, Size, StoreAction, TextureDescriptor,
};
use std::ffi::{c_char, c_void, CStr};
use std::path::PathBuf;
use std::ptr::NonNull;
use std::sync::{Condvar, Mutex};
use std::time::{Duration, Instant};

/// The runtime's own example library (validation/fixtures/public/examples/runtime_examples.ll), assembled to AIR at build time.
static FIXTURE_AIR: &[u8] = include_bytes!(env!("NMB_FIXTURE_AIR"));

unsafe extern "C" {
    /// libkern (libSystem): clean and invalidate the data cache over a range, from user space.
    fn sys_dcache_flush(start: *mut c_void, len: usize);
    /// The probe's writer for the HUD's error line, so a wait shows where it is while it lasts.
    fn fairlady_metal_publish(text: *const c_char);
}

/// Rewrites the HUD's error file with `text`, prefixed by the probe's sleep result: the kernel
/// re-reads it every poll, so progress is visible before the wait ends.
fn publish(text: &str) {
    if let Ok(line) = std::ffi::CString::new(text) {
        unsafe { fairlady_metal_publish(line.as_ptr()) };
    }
}

/// The newest stage record and the submission counts, from the runtime's own ring: the
/// stage the scheduler's thread last reached, how many submissions began and ended, and
/// how many reached the driver call's return (`SubmitStep` 3).
fn stage_digest() -> [u32; 5] {
    thread_local! {
        static RECORDS: std::cell::RefCell<Vec<metal2vulkan_runtime::stage_trace::StageRecord>> =
            std::cell::RefCell::new(vec![
                metal2vulkan_runtime::stage_trace::StageRecord::default();
                1 << 16
            ]);
    }
    RECORDS.with(|records| {
        let mut records = records.borrow_mut();
        let (count, _) = metal2vulkan_runtime::stage_trace::read(0, &mut records[..]);
        let (mut begin, mut end, mut drove) = (0u32, 0u32, 0u32);
        for record in &records[..count] {
            match record.stage {
                8 => begin += 1,
                9 => end += 1,
                16 if record.arg == 3 => drove += 1,
                _ => {}
            }
        }
        let last = records[..count].last();
        [
            last.map_or(0, |record| record.stage as u32),
            last.map_or(0, |record| record.arg as u32),
            begin,
            end,
            drove,
        ]
    })
}

/// Result of nmb_selftest; mirrors NativeMetalBridge.h.
#[repr(C)]
pub struct NmbSelftest {
    /// 0 when every step ran; otherwise the marker of the step that failed.
    pub stage: u32,
    pub compute_bad: u32,
    pub render_bad: u32,
    pub import_bad: u32,
    pub qc_functions: u32,
    pub qc_kernels_ok: u32,
    pub qc_kernels_failed: u32,
    pub qc_pairs_ok: u32,
    pub qc_pairs_failed: u32,
    pub reserved: u32,
    pub message: [u8; 96],
}

type Mark = Option<unsafe extern "C" fn(u32)>;

struct Run<'a> {
    out: &'a mut NmbSelftest,
    mark: Mark,
}

mod panic_record {
    include!(env!("NMB_PANIC_SOURCE"));
}

fn checkpoint(mark: Mark, stage: u32) {
    panic_record::checkpoint_stage(stage);
    if let Some(callback) = mark {
        unsafe { callback(stage) };
    }
}

impl Run<'_> {
    fn step(&mut self, marker: u32) {
        if let Some(mark) = self.mark {
            // SAFETY: the caller's callback, valid for the call.
            unsafe { mark(marker) };
        }
    }
    fn fail(&mut self, marker: u32, why: impl std::fmt::Display) -> u32 {
        self.out.stage = marker;
        // A panic on any thread, not only this one, explains a wait that can
        // never be signalled: the completing thread died before it could. It
        // comes first because the HUD shows only the line's head.
        let text = match panic_record::summary() {
            Some(panic) => format!("{panic} | {why}"),
            None => format!("{why}"),
        };
        let n = text.len().min(self.out.message.len() - 1);
        self.out.message[..n].copy_from_slice(&text.as_bytes()[..n]);
        self.out.message[n] = 0;
        marker
    }
}

const WAIT: Duration = Duration::from_secs(10);

fn finish(command_buffer: &CommandBuffer, mark: Mark, base: u32) -> Result<(), String> {
    checkpoint(mark, base);
    command_buffer.commit().map_err(|e| format!("commit: {e:?}"))?;
    checkpoint(mark, base + 1);
    command_buffer.wait_until_completed_for(WAIT).map_err(|_| "no completion in 10 s".to_string())?;
    checkpoint(mark, base + 2);
    match command_buffer.status() {
        CommandBufferStatus::Completed => Ok(()),
        status => Err(format!("{status:?} {:?}", command_buffer.error())),
    }
}

/// Blocks the calling thread for `budget` without burning CPU and without
/// `nanosleep`: `thread::sleep` ends in `__semwait_signal` here, whose Mach
/// semaphore wait fails with EINVAL, which the standard library turns into a
/// panic. A condition variable never calls that path. Returns whether it really
/// blocked; a platform that returns at once is reported once, and the caller
/// then polls without any waiting rather than spinning into the CPU limit.
fn block_wait(budget: Duration) -> bool {
    static LOCK: Mutex<()> = Mutex::new(());
    static CHANGED: Condvar = Condvar::new();
    let start = Instant::now();
    let guard = LOCK.lock().unwrap_or_else(|poisoned| poisoned.into_inner());
    let (_guard, _timeout) = CHANGED
        .wait_timeout(guard, budget)
        .unwrap_or_else(|poisoned| poisoned.into_inner());
    drop(_guard);
    start.elapsed() >= budget / 2
}

/// Waits for the compute command buffer by reading its status once per second.
/// The tick markers tell a hang apart from a crash inside completion tracking:
/// `0x65b0` is the first poll after `commit`, `0x65bb` the sixteenth.
fn finish_compute(command_buffer: &CommandBuffer, mark: Mark, base: u32) -> Result<(), String> {
    checkpoint(mark, base);
    command_buffer.commit().map_err(|e| format!("commit: {e:?}"))?;
    checkpoint(mark, base + 1);
    publish(&format!("C{} committed", command_buffer.status().raw()));
    let mut blocked = true;
    for tick in 0..16u32 {
        checkpoint(mark, 0x65b0 + tick);
        match command_buffer.status() {
            CommandBufferStatus::Completed => {
                checkpoint(mark, base + 2);
                command_buffer.wait_until_completed_for(WAIT).map_err(|_| "completion not observable".to_string())?;
                return Ok(());
            }
            CommandBufferStatus::Error => {
                return Err(format!("{:?} {:?}", CommandBufferStatus::Error, command_buffer.error()));
            }
            _ => {}
        }
        checkpoint(mark, 0x65bc);
        let counts = command_buffer.device().work_counts();
        let digest = stage_digest();
        publish(&format!("C{} O={}/{}/{} S={} t={} ST={}/{} SB={}/{}/{}",
            command_buffer.status().raw(), counts.commits_handed_off, counts.commits_taken_in,
            counts.scheduler_passes, counts.command_buffers_submitted, tick + 1,
            digest[0], digest[1], digest[2], digest[3], digest[4]));
        if blocked {
            blocked = block_wait(Duration::from_millis(1000));
            if tick == 0 {
                checkpoint(mark, if blocked { 0x65bd } else { 0x65be });
            }
        }
    }
    let status = command_buffer.status();
    // The counts say where the completion stopped: whether a waiter armed and
    // polled the timeline or a fence, whether a wake was missed, and how many
    // turns it made. The driver's own fence waits come from the C probe.
    let counts = command_buffer.device().work_counts();
    Err(format!("C{} O={}/{}/{} S={} {:?}",
        status.raw(), counts.commits_handed_off, counts.commits_taken_in,
        counts.scheduler_passes, counts.command_buffers_submitted, command_buffer.error()))
}

/// What the runtime's stage ring last recorded (`WorkCounts`' companion trace): the newest
/// record's stage and argument, how many submissions began and ended, and how many reached
/// the driver call's return (`SubmitStep` 3). The probe reads this after a timeout to see
/// where the scheduler's thread stopped: before its submission, inside the driver's call,
/// or after it.
///
/// # Safety
/// `out` points at five writable `u32`s.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nmb_stage_digest(out: *mut u32) -> u32 {
    if out.is_null() {
        return 0;
    }
    let digest = stage_digest();
    let out = unsafe { std::slice::from_raw_parts_mut(out, 5) };
    out.copy_from_slice(&digest);
    1
}

fn open(loader: &CStr, cache: &CStr) -> Result<Device, String> {
    let mut options = DeviceOptions::default();
    options.loader = Some(PathBuf::from(loader.to_string_lossy().into_owned()));
    options.shader_cache = metal2vulkan_runtime::ShaderCacheOptions::in_directory(cache.to_string_lossy().into_owned());
    let device = Device::system_default_with(&options).map_err(|e| format!("device: {e:?}"))?;
    publish("device ready");
    Ok(device)
}

fn compute(device: &Device, library: &metal2vulkan_runtime::Library, mark: Mark) -> Result<u32, String> {
    const COUNT: usize = 1000;
    checkpoint(mark, 0x65a0);
    let function = library.new_function_with_name("scale_and_offset").map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, 0x65a1);
    let state = device
        .new_compute_pipeline_state_with_function(&function, &PipelineOptions::default())
        .map_err(|e| format!("pipeline: {e:?}"))?;
    let input: Vec<u8> = (0..COUNT).flat_map(|i| (i as f32).to_le_bytes()).collect();
    checkpoint(mark, 0x65a2);
    let input = device.new_buffer_with_bytes(&input, ResourceOptions::shared()).map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, 0x65a3);
    let output = device.new_buffer((COUNT * 4) as u64, ResourceOptions::shared()).map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, 0x65a4);
    let scale = device.new_buffer_with_bytes(&2.0f32.to_le_bytes(), ResourceOptions::shared()).map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, 0x65a5);
    let queue = device.new_command_queue().map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, 0x65a6);
    let command_buffer = queue.command_buffer().map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, 0x65a7);
    let mut encoder = command_buffer.compute_command_encoder().map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, 0x65a8);
    encoder.set_compute_pipeline_state(&state).map_err(|e| format!("{e:?}"))?;
    encoder.set_buffer(Some(&input), 0, 0).map_err(|e| format!("{e:?}"))?;
    encoder.set_buffer(Some(&output), 0, 1).map_err(|e| format!("{e:?}"))?;
    encoder.set_buffer(Some(&scale), 0, 2).map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, 0x65a9);
    encoder.dispatch_threads(Size::new(COUNT as u64, 1, 1), Size::new(64, 1, 1)).map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, 0x65aa);
    encoder.end_encoding().map_err(|e| format!("{e:?}"))?;
    finish_compute(&command_buffer, mark, 0x65ab)?;
    checkpoint(mark, 0x65ae);
    let contents = output.contents().ok_or("no contents")?;
    // SAFETY: the buffer holds COUNT floats and no command buffer writes it now.
    let values = unsafe { std::slice::from_raw_parts(contents.as_ptr() as *const f32, COUNT) };
    let bad = values.iter().enumerate().filter(|(i, v)| **v != 3.0 * *i as f32).count() as u32;
    checkpoint(mark, 0x65af);
    Ok(bad)
}

/// Draws the fixture's top-left-quarter quad into `target` (cleared blue) and returns the encoded command buffer's result.
fn draw_quad(device: &Device, library: &metal2vulkan_runtime::Library, target: &metal2vulkan_runtime::Texture,
             readback: Option<(&metal2vulkan_runtime::Buffer, u64, u64)>, mark: Mark, base: u32) -> Result<(), String> {
    checkpoint(mark, base + 0);
    let vertex = library.new_function_with_name("colored_vertex").map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, base + 1);
    let fragment = library.new_function_with_name("colored_fragment").map_err(|e| format!("{e:?}"))?;
    let mut descriptor = RenderPipelineDescriptor::new(StageSource::Function(vertex.function_descriptor()));
    descriptor.fragment = Some(StageSource::Function(fragment.function_descriptor()));
    descriptor.color_attachments[0] = Some(ColorAttachmentDescriptor::new(PixelFormat::RGBA8Unorm));
    checkpoint(mark, base + 2);
    let state = device.new_render_pipeline_state(&descriptor, &PipelineOptions::default()).map_err(|e| format!("pipeline: {e:?}"))?;
    let positions: [[f32; 2]; 6] = [[-1.0, 1.0], [0.0, 1.0], [-1.0, 0.0], [0.0, 1.0], [0.0, 0.0], [-1.0, 0.0]];
    let positions: Vec<u8> = positions.iter().flatten().flat_map(|v| v.to_le_bytes()).collect();
    let colors: Vec<u8> = (0..6).flat_map(|_| [1.0f32, 0.2, 0.0, 1.0]).flat_map(|v| v.to_le_bytes()).collect();
    checkpoint(mark, base + 3);
    let positions = device.new_buffer_with_bytes(&positions, ResourceOptions::shared()).map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, base + 4);
    let colors = device.new_buffer_with_bytes(&colors, ResourceOptions::shared()).map_err(|e| format!("{e:?}"))?;
    let mut pass = RenderPassDescriptor::new();
    let color = &mut pass.color_attachments[0];
    color.texture = Some(target.clone());
    color.load_action = LoadAction::Clear;
    color.store_action = StoreAction::Store;
    color.clear_color = ClearColor::new(0.0, 0.0, 1.0, 1.0);
    checkpoint(mark, base + 5);
    let queue = device.new_command_queue().map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, base + 6);
    let command_buffer = queue.command_buffer().map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, base + 7);
    let mut encoder = command_buffer.render_command_encoder(&pass).map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, base + 8);
    encoder.set_render_pipeline_state(&state).map_err(|e| format!("{e:?}"))?;
    encoder.set_vertex_buffer(Some(&positions), 0, 0).map_err(|e| format!("{e:?}"))?;
    encoder.set_vertex_buffer(Some(&colors), 0, 1).map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, base + 9);
    encoder.draw_primitives(PrimitiveType::Triangle, 0, 6, 1, 0).map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, base + 10);
    encoder.end_encoding().map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, base + 11);
    if let Some((buffer, row, side)) = readback {
        let mut blit = command_buffer.blit_command_encoder().map_err(|e| format!("{e:?}"))?;
        blit.copy_from_texture_to_buffer(target, 0, 0, Origin::new(0, 0, 0), Size::new(side, side, 1), buffer, 0, row,
                                         row * side, BlitOption::None).map_err(|e| format!("{e:?}"))?;
        blit.end_encoding().map_err(|e| format!("{e:?}"))?;
    }
    finish(&command_buffer, mark, base + 12)
}

/// Texels off the expected picture: the top-left quarter drawn (255, 51, 0, 255), the rest cleared blue.
fn wrong_texels(bytes: &[u8], row: usize, side: usize) -> u32 {
    let mut bad = 0;
    for y in 0..side {
        for x in 0..side {
            let at = y * row + x * 4;
            let inside = x < side / 2 && y < side / 2;
            let expected: [u8; 4] = if inside { [255, 51, 0, 255] } else { [0, 0, 255, 255] };
            if bytes[at..at + 4] != expected {
                bad += 1;
            }
        }
    }
    bad
}

fn render(device: &Device, library: &metal2vulkan_runtime::Library, mark: Mark) -> Result<u32, String> {
    const SIDE: u64 = 8;
    let mut texture = TextureDescriptor::texture_2d(PixelFormat::RGBA8Unorm, SIDE, SIDE, false);
    texture.usage = TextureUsage::RENDER_TARGET;
    texture.resource_options = ResourceOptions::private();
    checkpoint(mark, 0x6580);
    let target = device.new_texture(&texture).map_err(|e| format!("{e:?}"))?;
    checkpoint(mark, 0x6581);
    let readback = device.new_buffer(SIDE * 4 * SIDE, ResourceOptions::shared()).map_err(|e| format!("{e:?}"))?;
    draw_quad(device, library, &target, Some((&readback, SIDE * 4, SIDE)), mark, 0x65c0)?;
    checkpoint(mark, 0x6582);
    let contents = readback.contents().ok_or("no contents")?;
    // SAFETY: SIDE rows of SIDE * 4 bytes, no longer written.
    let bytes = unsafe { std::slice::from_raw_parts(contents.as_ptr(), (SIDE * 4 * SIDE) as usize) };
    Ok(wrong_texels(bytes, (SIDE * 4) as usize, SIDE as usize))
}

/// The IOSurface path without an IOSurface: page-aligned host pages imported without a copy (the kernel pins them, Turnip maps
/// them into the GPU), a linear render target over them, CPU caches cleaned before and invalidated after the GPU's use.
fn import(device: &Device, library: &metal2vulkan_runtime::Library, mark: Mark) -> Result<u32, String> {
    const SIDE: u64 = 64;
    const ROW: u64 = 256;
    let bytes = (ROW * SIDE) as usize;
    // SAFETY: an anonymous private mapping of whole pages, unmapped below after every GPU use completed.
    checkpoint(mark, 0x6590);
    let pages = unsafe {
        libc::mmap(std::ptr::null_mut(), bytes, libc::PROT_READ | libc::PROT_WRITE, libc::MAP_PRIVATE | libc::MAP_ANON, -1, 0)
    };
    if pages == libc::MAP_FAILED {
        return Err("mmap".into());
    }
    let result = (|| {
        // SAFETY: the pages were just mapped; nothing else uses them.
        unsafe { std::ptr::write_bytes(pages as *mut u8, 0x5a, bytes) };
        // SAFETY: the mapping is writable, page aligned and outlives the buffer (dropped before the unmap).
        checkpoint(mark, 0x6591);
        let memory = unsafe { HostMemory::new(NonNull::new(pages as *mut u8).ok_or("null")?) };
        // SAFETY: as above, for `bytes` bytes.
        checkpoint(mark, 0x6592);
        let buffer = unsafe { device.new_buffer_with_bytes_no_copy(memory, bytes as u64, ResourceOptions::shared(), None) }
            .map_err(|e| format!("no-copy buffer: {e:?}"))?;
        let mut texture = TextureDescriptor::texture_2d(PixelFormat::RGBA8Unorm, SIDE, SIDE, false);
        texture.usage = TextureUsage::RENDER_TARGET | TextureUsage::SHADER_READ;
        texture.resource_options = ResourceOptions::shared();
        checkpoint(mark, 0x6593);
        let target = buffer.new_texture(&texture, 0, ROW).map_err(|e| format!("texture over pages: {e:?}"))?;
        // SAFETY: the range is this mapping.
        unsafe { sys_dcache_flush(pages, bytes) };
        checkpoint(mark, 0x6594);
        draw_quad(device, library, &target, None, mark, 0x65d0)?;
        checkpoint(mark, 0x6595);
        // SAFETY: the GPU finished writing; drop any line the CPU fetched meanwhile.
        unsafe { sys_dcache_flush(pages, bytes) };
        // SAFETY: the pages hold `bytes` bytes and no command buffer writes them now.
        let view = unsafe { std::slice::from_raw_parts(pages as *const u8, bytes) };
        let bad = wrong_texels(view, ROW as usize, SIDE as usize);
        drop(target);
        drop(buffer);
        Ok(bad)
    })();
    // SAFETY: the buffer and texture over the pages are gone.
    unsafe { libc::munmap(pages, bytes) };
    result
}

/// The AIR slice of a universal metallib (a fat container, big endian, of an AIR64 metallib and an Apple-GPU binary, as the target's
/// frameworks ship them), as Metal itself picks it; a thin metallib is returned as it is.
pub fn air_slice(bytes: &[u8]) -> Option<&[u8]> {
    const AIR64: u32 = 0x0100_0017;
    let word = |at: usize| bytes.get(at..at + 4).map(|w| u32::from_be_bytes([w[0], w[1], w[2], w[3]]));
    if word(0)? != 0xcafe_babe {
        return Some(bytes);
    }
    let count = word(4)? as usize;
    for i in 0..count.min(16) {
        let at = 8 + 20 * i;
        if word(at)? == AIR64 {
            let (offset, size) = (word(at + 8)? as usize, word(at + 12)? as usize);
            return bytes.get(offset..offset.checked_add(size)?);
        }
    }
    None
}

/// Translates the target's own QuartzCore library: every kernel into a compute pipeline, and the vertex/fragment pairs named
/// alike into render pipelines over a BGRA8 attachment. Counts only; refusals (function constants, tile functions) are expected.
fn quartzcore(run: &mut Run, device: &Device, bytes: &[u8]) -> Result<(), String> {
    let bytes = air_slice(bytes).ok_or("QC library: no AIR64 slice")?;
    let library = device.new_library_with_data(bytes).map_err(|e| format!("QC library: {e:?}"))?;
    let names = library.function_names();
    let list = std::env::var_os("NMB_LIST").is_some();
    run.out.qc_functions = names.len() as u32;
    let mut vertices = Vec::new();
    let mut fragments = Vec::new();
    for name in &names {
        let Ok(function) = library.new_function_with_name(name) else { continue };
        if list {
            eprintln!("fn {name} {:?}", function.function_type());
        }
        match function.function_type() {
            Ok(metal2vulkan::metal::FunctionType::Kernel) => {
                match device.new_compute_pipeline_state_with_function(&function, &PipelineOptions::default()) {
                    Ok(_) => run.out.qc_kernels_ok += 1,
                    Err(e) => {
                        run.out.qc_kernels_failed += 1;
                        if list {
                            eprintln!("kernel {name}: {e:?}");
                        }
                    }
                }
            }
            Ok(metal2vulkan::metal::FunctionType::Vertex) => vertices.push((function, name.clone())),
            Ok(metal2vulkan::metal::FunctionType::Fragment) => fragments.push((function, name.clone())),
            _ => {}
        }
    }
    // The library's own pairs: `<name>_vert_<precision>` with `<name>_frag_<precision>`.
    for (vertex, vname) in &vertices {
        let Some(fname) = [vname.replace("_vert_", "_frag_"), vname.replacen("_vert", "_frag", 1)]
            .into_iter()
            .find(|candidate| fragments.iter().any(|(_, n)| n == candidate))
        else {
            continue;
        };
        let fragment = &fragments.iter().find(|(_, n)| *n == fname).unwrap().0;
        let mut descriptor = RenderPipelineDescriptor::new(StageSource::Function(vertex.function_descriptor()));
        descriptor.fragment = Some(StageSource::Function(fragment.function_descriptor()));
        descriptor.color_attachments[0] = Some(ColorAttachmentDescriptor::new(PixelFormat::BGRA8Unorm));
        match device.new_render_pipeline_state(&descriptor, &PipelineOptions::default()) {
            Ok(_) => run.out.qc_pairs_ok += 1,
            Err(e) => {
                run.out.qc_pairs_failed += 1;
                if list {
                    eprintln!("pair {vname} {fname}: {e:?}");
                }
            }
        }
    }
    Ok(())
}

fn selftest(run: &mut Run, loader: &CStr, cache: &CStr, qc: &[u8]) -> u32 {
    run.step(0x6501);
    let device = match open(loader, cache) {
        Ok(device) => device,
        Err(why) => return run.fail(0x6501, why),
    };
    run.step(0x6502);
    let library = match metal2vulkan::library::Library::from_air(FIXTURE_AIR) {
        Ok(library) => device.new_library_with_compile_library(library),
        Err(why) => return run.fail(0x6502, format!("{why:?}")),
    };
    run.step(0x6503);
    match compute(&device, &library, run.mark) {
        Ok(bad) => run.out.compute_bad = bad,
        Err(why) => return run.fail(0x6503, why),
    }
    run.step(0x6504);
    match render(&device, &library, run.mark) {
        Ok(bad) => run.out.render_bad = bad,
        Err(why) => return run.fail(0x6504, why),
    }
    run.step(0x6505);
    match import(&device, &library, run.mark) {
        Ok(bad) => run.out.import_bad = bad,
        Err(why) => return run.fail(0x6505, why),
    }
    if !qc.is_empty() {
        run.step(0x6506);
        if let Err(why) = quartzcore(run, &device, qc) {
            return run.fail(0x6506, why);
        }
    }
    run.step(0x650f);
    0
}

/// Runs the self-test; returns 0 or the marker of the failed step (also in out->stage, with out->message).
///
/// # Safety
/// `loader` and `cache` are C strings; `qc` points at `qc_len` bytes (or is null with 0); `out` is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn nmb_selftest(loader: *const c_char, cache: *const c_char, qc: *const u8, qc_len: usize, mark: Mark,
                                      out: *mut NmbSelftest) -> u32 {
    if loader.is_null() || cache.is_null() || out.is_null() {
        return 0x65ff;
    }
    // SAFETY: the caller's contract.
    let out = unsafe { &mut *out };
    // SAFETY: as above.
    let (loader, cache) = unsafe { (CStr::from_ptr(loader), CStr::from_ptr(cache)) };
    let qc: &[u8] = if qc.is_null() || qc_len == 0 { &[] } else { unsafe { std::slice::from_raw_parts(qc, qc_len) } };
    // SAFETY: plain integers and bytes.
    *out = unsafe { std::mem::zeroed() };
    panic_record::install();
    let mut run = Run { out, mark };
    match std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| selftest(&mut run, loader, cache, qc))) {
        Ok(code) => code,
        Err(_) => run.fail(0x65fe, panic_record::text()),
    }
}
