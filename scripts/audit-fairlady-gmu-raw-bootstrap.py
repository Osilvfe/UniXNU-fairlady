import argparse
import importlib.util
import json
from pathlib import Path
import struct

from unicorn import Uc, UC_ARCH_ARM, UC_HOOK_CODE, UC_HOOK_MEM_WRITE, UC_MODE_MCLASS, UC_MODE_THUMB
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP


DEVICE = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    'first_fetch', Path(__file__).with_name('audit-fairlady-cp-first-fetch.py'))
FIRST_FETCH = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(FIRST_FETCH)

MMIO = 0x44000000
GLOBAL = 0x32c790
RING_GLOBAL = 0x32b3e0
SCRATCH_DESCRIPTOR = 0x60010000
RING_DESCRIPTOR = 0x60011000
SYNTHETIC_RB_CONTROL = 0x204


def expected_trace(scratch, ring, ring_index):
    rptr = scratch + 4 * ring_index
    wptr = scratch + 0x18 + 4 * ring_index
    return [
        [0x194, 0x33f6ffc2], [0x1c8, 7],
        [0x2010, rptr & 0xffffffff], [0x2014, rptr >> 32],
        [0x2020, wptr & 0xffffffff], [0x2024, wptr >> 32],
        [0x2008, SYNTHETIC_RB_CONTROL],
        [0x2000, ring & 0xffffffff], [0x2004, ring >> 32], [0x2054, 1],
    ]


def emulate_bootstrap(image, scratch, ring, ring_index=0):
    FIRST_FETCH.audit(image)
    if not 0 <= ring_index < 6:
        raise ValueError('Synthetic ring index outside the scratch layout')
    if (not 0 < ring < 1 << 49 or ring & 4095 or not 0 < scratch < (1 << 49) - 0x100 or
            scratch & 3):
        raise ValueError('Expected aligned 49-bit wire addresses')
    machine = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    machine.mem_map(0, 0x20000)
    machine.mem_write(0x4000, FIRST_FETCH.code_segment(image))
    machine.mem_map(0x32b000, 0x3000)
    machine.mem_map(0x10000000, 0x10000)
    machine.mem_map(SCRATCH_DESCRIPTOR, 0x2000)
    machine.mem_map(MMIO, 0x10000)
    machine.mem_write(GLOBAL + 0x19, bytes([ring_index]))
    machine.mem_write(GLOBAL + 0x20, struct.pack('<I', SCRATCH_DESCRIPTOR))
    machine.mem_write(SCRATCH_DESCRIPTOR, struct.pack('<Q', scratch))
    slot = RING_GLOBAL + ring_index * 840
    machine.mem_write(slot + 0x2e8, struct.pack('<I', RING_DESCRIPTOR))
    machine.mem_write(RING_DESCRIPTOR, struct.pack('<Q', ring))
    machine.reg_write(UC_ARM_REG_SP, 0x1000fff0)
    machine.reg_write(UC_ARM_REG_LR, 0x1ffff)
    trace, calls, stopped = [], [], []
    instructions = 0

    def write(emulator, access, address, size, value, unused):
        if MMIO <= address < MMIO + 0x10000:
            if size != 4:
                raise ValueError('Unexpected MMIO width in pinned bootstrap')
            trace.append([address - MMIO, value])

    def instruction(emulator, address, size, unused):
        nonlocal instructions
        instructions += 1
        if address in (0x2aa8, 0xbc38):
            calls.append(address)
            emulator.reg_write(UC_ARM_REG_R0, 1 if address == 0x2aa8 else SYNTHETIC_RB_CONTROL)
            emulator.reg_write(UC_ARM_REG_PC, emulator.reg_read(UC_ARM_REG_LR))
        elif address == 0x8d9a:
            stopped.append(address)
            emulator.emu_stop()

    machine.hook_add(UC_HOOK_CODE, instruction)
    machine.hook_add(UC_HOOK_MEM_WRITE, write)
    machine.emu_start(0x8ce9, 0x1fffe, count=1000)
    if stopped != [0x8d9a] or calls != [0x2aa8, 0xbc38]:
        raise ValueError('Pinned first-bootstrap path did not reach the bounded stop')
    if trace != expected_trace(scratch, ring, ring_index):
        raise ValueError('Pinned bootstrap differs from the independent address contract')
    return dict(scratch_wire=hex(scratch), ring_wire=hex(ring), ring_index=ring_index,
                instructions=instructions, writes=[[hex(offset), hex(value)] for offset, value in trace],
                stop_pc='0x8d9a', high_address_words_preserved=True)


def audit(image):
    fixtures = [
        (0x80000000, 0x81000000, 0),
        (0x1ff8001000000, 0x1ff8001200000, 0),
        (0x1ff80fffffff0, 0x1ff8100000000, 0),
    ]
    fixtures += [(0x1ff8001400000, 0x1ff8001600000, index) for index in range(6)]
    return dict(
        firmware_sha256=FIRST_FETCH.FIRMWARE_SHA256,
        emulator='Unicorn ARM Thumb/M-class; pinned firmware instructions 0x8ce8..0x8d96',
        fixtures=[emulate_bootstrap(image, *fixture) for fixture in fixtures],
        synthetic_inputs=dict(firmware_globals='zeroed except the supplied ring index and descriptor pointers',
                              feature_query_0x2aa8='stubbed return 1; alternate interrupt-mask feature absent',
                              ring_control_0xbc38='stubbed return 0x204; ring-size computation not validated'),
        observed_contract='High words from both descriptors and carry from scratch offsets reach the CP registers before SQE enable',
        scope='Only a synthetic first-bootstrap slice, not firmware START, RAW dispatch or a GPU emulator',
        excluded=['GPU/SMMU transactions', 'SID and VMID selection', 'physical DDR/XPU permissions',
                  'CPU cache attributes', 'interrupt delivery', 'SQE execution', 'CP_ME_INIT', 'ZAP/PAS'],
        mmio_is_emulated=True, firmware_modified=False, phone_operated=False,
        new_boot_built=False, production_fix_found=False, crash_root_cause_proven=False,
        gpu_execution_qualified=False)


def main():
    parser = argparse.ArgumentParser(description='Execute the pinned GMU bootstrap address-programming slice offline')
    parser.add_argument('--firmware', type=Path,
                        default=DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_gmu.bin')
    parser.add_argument('--output', type=Path)
    arguments = parser.parse_args()
    encoded = json.dumps(audit(arguments.firmware.read_bytes()), indent=2) + '\n'
    if arguments.output:
        with arguments.output.open('x') as stream:
            stream.write(encoded)
    print(encoded, end='')


if __name__ == '__main__':
    main()
