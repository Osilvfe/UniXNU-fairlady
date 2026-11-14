mod upstream { include!(env!("NMB_CORE_SOURCE")); }
pub use upstream::air_slice;
static FIXTURE_AIR: &[u8] = include_bytes!(env!("NMB_FIXTURE_AIR"));

use metal2vulkan::metal::{PixelFormat, PrimitiveType, TextureUsage};
use metal2vulkan::pipeline::{ColorAttachmentDescriptor, RenderPipelineDescriptor, StageSource};
use metal2vulkan_runtime::{ClearColor, CommandBufferStatus, Device, DeviceOptions, HostMemory,
    LoadAction, PipelineOptions, RenderPassDescriptor, ResourceOptions, StoreAction, TextureDescriptor};
use std::ffi::{c_char, c_void, CStr};
use std::path::PathBuf;
use std::ptr::NonNull;
use std::time::Duration;

#[unsafe(no_mangle)]
pub unsafe extern "C" fn nmb_fairlady_surface(loader: *const c_char, address: *mut c_void,
    bytes: usize, width: u32, height: u32, row: u32, mark: Option<unsafe extern "C" fn(u32)>) -> u32
{
    if loader.is_null() || address.is_null() || address as usize % 4096 != 0 || width != 64 || height != 64 ||
        row != 256 || bytes < row as usize * height as usize {
        return 0x6510;
    }
    let checkpoint = |stage| { if let Some(callback) = mark { unsafe { callback(stage) }; } };
    let execute = || -> Result<u32, String> {
        if let Some(callback) = mark { unsafe { callback(0x6511) }; }
        let mut options = DeviceOptions::default();
        options.loader = Some(PathBuf::from(unsafe { CStr::from_ptr(loader) }.to_string_lossy().into_owned()));
        let device = Device::system_default_with(&options).map_err(|error| format!("{error:?}"))?;
        checkpoint(0x65e0);
        let library = metal2vulkan::library::Library::from_air(include_bytes!(env!("NMB_FIXTURE_AIR")))
            .map_err(|error| format!("{error:?}"))?;
        let library = device.new_library_with_compile_library(library);
        checkpoint(0x65e1);
        let vertex = library.new_function_with_name("colored_vertex").map_err(|error| format!("{error:?}"))?;
        let fragment = library.new_function_with_name("colored_fragment").map_err(|error| format!("{error:?}"))?;
        let mut descriptor = RenderPipelineDescriptor::new(StageSource::Function(vertex.function_descriptor()));
        descriptor.fragment = Some(StageSource::Function(fragment.function_descriptor()));
        descriptor.color_attachments[0] = Some(ColorAttachmentDescriptor::new(PixelFormat::BGRA8Unorm));
        checkpoint(0x65e2);
        let pipeline = device.new_render_pipeline_state(&descriptor, &PipelineOptions::default())
            .map_err(|error| format!("{error:?}"))?;
        checkpoint(0x65e3);
        let memory = unsafe { HostMemory::new(NonNull::new_unchecked(address as *mut u8)) };
        checkpoint(0x65e4);
        let buffer = unsafe { device.new_buffer_with_bytes_no_copy(memory, bytes as u64, ResourceOptions::shared(), None) }
            .map_err(|error| format!("{error:?}"))?;
        let mut texture = TextureDescriptor::texture_2d(PixelFormat::BGRA8Unorm, width.into(), height.into(), false);
        texture.usage = TextureUsage::RENDER_TARGET | TextureUsage::SHADER_READ;
        texture.resource_options = ResourceOptions::shared();
        checkpoint(0x65e5);
        let target = buffer.new_texture(&texture, 0, row.into()).map_err(|error| format!("{error:?}"))?;
        let positions: [[f32; 2]; 6] = [[-1.0, 1.0], [0.0, 1.0], [-1.0, 0.0], [0.0, 1.0], [0.0, 0.0], [-1.0, 0.0]];
        let positions: Vec<u8> = positions.iter().flatten().flat_map(|value| value.to_le_bytes()).collect();
        let colors: Vec<u8> = (0..6).flat_map(|_| [1.0f32, 0.2, 0.0, 1.0]).flat_map(|value| value.to_le_bytes()).collect();
        checkpoint(0x65e6);
        let positions = device.new_buffer_with_bytes(&positions, ResourceOptions::shared()).map_err(|error| format!("{error:?}"))?;
        checkpoint(0x65e7);
        let colors = device.new_buffer_with_bytes(&colors, ResourceOptions::shared()).map_err(|error| format!("{error:?}"))?;
        let mut pass = RenderPassDescriptor::new();
        pass.color_attachments[0].texture = Some(target);
        pass.color_attachments[0].load_action = LoadAction::Clear;
        pass.color_attachments[0].store_action = StoreAction::Store;
        pass.color_attachments[0].clear_color = ClearColor::new(0.0, 0.0, 1.0, 1.0);
        if let Some(callback) = mark { unsafe { callback(0x6513) }; }
        checkpoint(0x65e8);
        let queue = device.new_command_queue().map_err(|error| format!("{error:?}"))?;
        checkpoint(0x65e9);
        let command = queue.command_buffer().map_err(|error| format!("{error:?}"))?;
        checkpoint(0x65ea);
        let mut encoder = command.render_command_encoder(&pass).map_err(|error| format!("{error:?}"))?;
        encoder.set_render_pipeline_state(&pipeline).map_err(|error| format!("{error:?}"))?;
        encoder.set_vertex_buffer(Some(&positions), 0, 0).map_err(|error| format!("{error:?}"))?;
        encoder.set_vertex_buffer(Some(&colors), 0, 1).map_err(|error| format!("{error:?}"))?;
        encoder.draw_primitives(PrimitiveType::Triangle, 0, 6, 1, 0).map_err(|error| format!("{error:?}"))?;
        encoder.end_encoding().map_err(|error| format!("{error:?}"))?;
        checkpoint(0x65eb);
        command.commit().map_err(|error| format!("{error:?}"))?;
        checkpoint(0x65ec);
        command.wait_until_completed_for(Duration::from_secs(10)).map_err(|error| format!("{error:?}"))?;
        checkpoint(0x65ed);
        if command.status() != CommandBufferStatus::Completed { return Err("surface GPU command did not complete".into()); }
        let pixels = unsafe { std::slice::from_raw_parts(address as *const u32, width as usize * height as usize) };
        let bad = pixels.iter().enumerate().filter(|(index, pixel)| {
            let expected = if (index % width as usize) < 32 && (index / width as usize) < 32 { 0xffff3300 } else { 0xff0000ff };
            **pixel != expected
        }).count();
        Ok(bad as u32)
    };
    match std::panic::catch_unwind(std::panic::AssertUnwindSafe(execute)) {
        Ok(Ok(0)) => { if let Some(callback) = mark { unsafe { callback(0x651f) }; } 0 }
        Ok(Ok(bad)) => { eprintln!("IOSurface Metal pixels wrong: {bad}/4096"); 0x651d }
        Ok(Err(error)) => { eprintln!("IOSurface Metal: {error}"); 0x651e }
        Err(_) => 0x65fe,
    }
}
