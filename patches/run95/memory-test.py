import hashlib
import json
from pathlib import Path
import runpy
import struct

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X0, UC_ARM64_REG_X29, UC_ARM64_REG_SP, UC_ARM64_REG_PC, UC_ARM64_REG_LR


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run95'
LOADER = DEVICE.parent / 'Mu-Silicium/Build/fairladyPkg/RELEASE_CLANGPDB/AARCH64/DarwinBoot.efi'
LOADER_SHA256 = '74d7ff2781bdfd051adeed13512315233619e9ba0d0ac1d898497ac5124535ed'
WINDOW = 4 * 1024**3
BASE = 0xa00000000
STACK = 0x3008000
FRAME = 0x300c000


def machine_for(loader):
    machine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    machine.mem_map(0, 0x10000)
    machine.mem_map(0x2000000, 0x40000)
    machine.mem_map(0x3000000, 0x10000)
    pe_offset = struct.unpack_from('<I', loader, 0x3c)[0]
    count = struct.unpack_from('<H', loader, pe_offset + 6)[0]
    optional_size = struct.unpack_from('<H', loader, pe_offset + 20)[0]
    for index in range(count):
        virtual_size, address, size, offset = struct.unpack_from('<4I', loader, pe_offset + 24 + optional_size + index * 40 + 8)
        assert address + max(size, virtual_size) < 0x10000
        machine.mem_write(address, loader[offset:offset + size])
    machine.reg_write(UC_ARM64_REG_SP, STACK)
    machine.reg_write(UC_ARM64_REG_X29, FRAME)
    return machine


def put64(machine, address, value):
    machine.mem_write(address, struct.pack('<Q', value))


def get64(machine, address):
    return struct.unpack('<Q', machine.mem_read(address, 8))[0]


def allocate_with_firmware(loader, descriptors, kernel_base, refuse=False):
    machine = machine_for(loader)
    memory_map = 0x2000000
    for index, (kind, base, size) in enumerate(descriptors):
        assert size % 4096 == 0
        machine.mem_write(memory_map + index * 40, struct.pack('<II4Q', kind, 0, base, 0, size // 4096, 0))
    machine.reg_write(UC_ARM64_REG_X0 + 24, memory_map)
    machine.reg_write(UC_ARM64_REG_X0 + 27, 0x5000)
    machine.reg_write(UC_ARM64_REG_X0 + 28, 0x8000000000000021)
    put64(machine, FRAME - 0x70, len(descriptors) * 40)
    put64(machine, FRAME - 0x80, 40)
    put64(machine, STACK + 0x78, WINDOW)
    put64(machine, STACK + 0xf18, kernel_base)
    put64(machine, 0x5f18, 0x2008000)
    put64(machine, 0x2008028, 0x7000)
    calls = []
    outcome = []

    def intercept(emulator, address, size, unused):
        if address == 0x7000:
            arguments = [emulator.reg_read(UC_ARM64_REG_X0 + index) for index in range(4)]
            candidate = get64(emulator, arguments[3])
            assert arguments[:3] == [2, 1, WINDOW // 4096]
            assert (candidate - kernel_base) % (2 * 1024**2) == 0
            assert any(kind == 7 and base <= candidate < base + length for kind, base, length in descriptors)
            calls.append(candidate)
            emulator.reg_write(UC_ARM64_REG_X0, 0x8000000000000009 if refuse else 0)
            emulator.reg_write(UC_ARM64_REG_PC, emulator.reg_read(UC_ARM64_REG_LR))
        elif address in (0x201c, 0x25a8):
            outcome.append(address == 0x25a8)
            emulator.emu_stop()

    machine.hook_add(UC_HOOK_CODE, intercept)
    machine.emu_start(0x1ed0, 0xffff, count=1000000)
    assert len(outcome) == 1
    return dict(allocated=outcome[0], allocate_calls=calls)


def packed_layout_with_firmware(loader, blob):
    machine = machine_for(loader)
    machine.mem_write(0x2000000, blob)
    machine.reg_write(UC_ARM64_REG_X0 + 20, len(blob))
    machine.reg_write(UC_ARM64_REG_X0 + 23, 0x2000000)
    outcome = []

    def intercept(emulator, address, size, unused):
        if address in (0x149c, 0x129c):
            outcome.append(address == 0x129c)
            emulator.emu_stop()

    machine.hook_add(UC_HOOK_CODE, intercept)
    machine.emu_start(0x1430, 0xffff, count=1000000)
    assert len(outcome) == 1
    if outcome[0]:
        assert machine.reg_read(UC_ARM64_REG_X0 + 20) == 1024**3
        assert machine.reg_read(UC_ARM64_REG_X0 + 25) == 0
    return outcome[0]


def main():
    loader = LOADER.read_bytes()
    assert hashlib.sha256(loader).hexdigest() == LOADER_SHA256
    firmware = LOADER.parents[1] / 'FV/SILICIUM_UEFI.fd'
    assert hashlib.sha256(firmware.read_bytes()).hexdigest() == 'a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b'
    parser = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-owned-memory.py'))
    tree = (CURRENT / 'image/kernel.macho.adt').read_bytes()
    result = parser['parse_with_firmware'](loader, tree)
    assert result['accepted'] and result['consumed'] == len(tree)
    assert result['requested_window'] == WINDOW and result['keep_packed']
    assert tree[result['ramdisk_offset']:result['ramdisk_offset'] + 16] == bytes(16)
    generator = runpy.run_path(str(DEVICE / 'scripts/make-fairlady-adt.py'))
    seed = generator['chosen_properties'](tree)['random-seed']
    packer = runpy.run_path(str(DEVICE / 'patches/run92/build-image.py'))
    for invalid in (0x8000000, WINDOW + 1, 0x200200000):
        bad = packer['ipad_tree'](seed, invalid, True)
        assert not parser['parse_with_firmware'](loader, bad)['accepted']
    metadata = json.loads((CURRENT / 'image/boot.json').read_text())
    kernel_base = metadata['darwinboot_load_layout']['base']
    cases = [
        ([(7, BASE, 8 * 1024**3)], False, True),
        ([(7, BASE, 3 * 1024**3), (7, BASE + 3 * 1024**3, 3 * 1024**3)], False, True),
        ([(7, BASE, 3 * 1024**3), (7, BASE + 4 * 1024**3, 3 * 1024**3)], False, False),
        ([(6, BASE, 8 * 1024**3)], False, False),
        ([(7, BASE, 512 * 1024**2)], False, False),
        ([(7, BASE, 8 * 1024**3)], True, False),
    ]
    allocations = []
    for descriptors, refuse, expected in cases:
        allocation = allocate_with_firmware(loader, descriptors, kernel_base, refuse)
        assert allocation['allocated'] is expected
        if not expected and not refuse:
            assert not allocation['allocate_calls']
        allocations.append(allocation)
    machine = machine_for(loader)
    args = 0x2000000
    put64(machine, STACK + 0x48, args)
    put64(machine, STACK + 0x58, BASE)
    put64(machine, STACK + 0x78, WINDOW)
    put64(machine, STACK + 0x98, BASE + 160 * 1024**2)
    put64(machine, STACK + 0xf18, kernel_base)
    machine.emu_start(0x222c, 0x2260, count=100)
    assert get64(machine, args + 0x18) == get64(machine, args + 0x478) == WINDOW
    assert get64(machine, args + 0x10) == BASE
    blob = (CURRENT / 'build/fairlady/data/ram-data.img').read_bytes()
    assert packed_layout_with_firmware(loader, blob)
    bad_layouts = [blob[:-1], blob + b'\0']
    for offset, value in ((8, struct.pack('<I', 2)), (12, struct.pack('<I', 16384)),
                          (16, bytes(8)), (24, struct.pack('<Q', 65537)), (32, struct.pack('<Q', 1))):
        bad = bytearray(blob)
        bad[offset:offset + len(value)] = value
        bad_layouts.append(bytes(bad))
    assert all(not packed_layout_with_firmware(loader, bad) for bad in bad_layouts)
    report = dict(loader_sha256=LOADER_SHA256, actual_arm64_adt_parser=result,
                  actual_allocator_instruction_cases=allocations,
                  actual_boot_args_both_memory_sizes_4gib=True,
                  actual_packed_layout_validated=True, invalid_packed_layouts_refused=len(bad_layouts),
                  uefi_service_calls_emulated=True, actual_uefi_allocation_observed=False,
                  hardware_tested=False)
    (CURRENT / 'analysis/memory-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: pinned firmware ARM64 parser, packed layout, allocator and both memory handoff fields')


if __name__ == '__main__':
    main()
