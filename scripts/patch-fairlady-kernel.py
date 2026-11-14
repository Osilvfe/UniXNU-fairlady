#!/usr/bin/env python3
"""
Reproducible kernel patching script for OnePlus 15T (fairlady, SM8850).
Applies all systematic fixes to kernel.prelinked.macho:
1. Branding: OnePlus 13T -> OnePlus 15T
2. PRNG: bypass prng_random assertion
3. FIPS POST: bypass 4 power-on self-test failure points
4. CoreCrypto: early return KERN_SUCCESS in _corecrypto_kext_start
5. AMFI: bypass manifest checks and enforce platform code
6. Lock assertions: bypass 11 preemption assertions in lock_rw.c
7. TrustCache: link mut_rt_storage and bypass AMFI null deref
8. Security Policy: bypass exec MAC policy refusal (SIGKILL 9/8)
9. Hardware: bypass missing Apple PMGR hardware check in AMFI
10. Banner: inject hardware info banner on load_init_program交接
11. OSMetaClass: bypass duplicate class panic for IOBlockStorageDevice
12. SMMU: expand geometry limits for SM8850 (112 context banks, 1 MiB MMIO)
13. SMMU: take over bootloader pre-mapped UFS stream (SMR1/S2CR1)
14. Native Root: bypass verified block policy and publish block storage devices directly
15. Rootauth: bypass FSIOC_KERNEL_ROOTAUTH sealed volume check in bsd_init
16. Option B: SystemOS (Cryptex) auto-mount & DYLD_SHARED_CACHE_DIR injection
17. Non-PAN baseline: preserve PAN across exceptions with SCTLR.SPAN
18. PID1 cache syscalls: bounded event capture and replay before the existing panic
"""

import hashlib
import os
import sys
import struct
import subprocess
from pathlib import Path

def apply_patches(macho_path: str):
    path = Path(macho_path)
    if not path.is_file():
        print(f"Error: {macho_path} not found")
        sys.exit(1)

    data = bytearray(path.read_bytes())
    print(f"Loaded {macho_path} ({len(data)} bytes)")

    # Parse Mach-O 64 segments and symbol table dynamically
    offset = 32
    ncmds = struct.unpack_from("<I", data, 16)[0]
    segs = {}
    data_sections_end = 0
    symoff, nsyms, stroff, strsize = 0, 0, 0, 0
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<II", data, offset)
        if cmd == 0x19: # LC_SEGMENT_64
            segcmd, segsize, segname, vmaddr, vmsize, fileoff, filesize, maxprot, initprot, nsects, sflags = struct.unpack_from("<II16sQQQQIIII", data, offset)
            segname = segname.rstrip(b"\0").decode("latin1")
            segs[segname] = (vmaddr, vmsize, fileoff, filesize)
            if segname == "__DATA":
                for section_index in range(nsects):
                    section_address, section_size = struct.unpack_from("<QQ", data, offset + 72 + section_index * 80 + 32)
                    data_sections_end = max(data_sections_end, section_address + section_size)
        elif cmd == 0x2: # LC_SYMTAB
            symoff, nsyms, stroff, strsize = struct.unpack_from("<IIII", data, offset+8)
        offset += cmdsize

    text_vm, text_vmsz, text_off, text_fsz = segs["__TEXT_EXEC"]
    plk_vm, plk_vmsz, plk_off, plk_fsz = segs["__PLK_TEXT_EXEC"]
    dc_vm, dc_vmsz, dc_off, dc_fsz = segs["__DATA_CONST"]

    # Calculate shift relative to original ipad7 base (text_vm = 0xfffffff007244000)
    base_text_vm = 0xfffffff007244000
    text_shift = text_vm - base_text_vm

    # Resolve symbols
    strtab = data[stroff:stroff+strsize]
    symbols = {}
    for i in range(nsyms):
        n_strx, n_type, n_sect, n_desc, n_value = struct.unpack_from("<IBBHQ", data, symoff + i*16)
        if n_strx < len(strtab):
            name = strtab[n_strx:strtab.find(b"\x00", n_strx)].decode("latin1", errors="ignore")
            if name:
                symbols[name] = n_value

    def patch_foff(foff, old_bytes, new_bytes, name=""):
        cur = bytes(data[foff:foff+len(new_bytes)])
        if cur == new_bytes:
            print(f"  [ALREADY] offset 0x{foff:x} ({name})")
            return
        if isinstance(old_bytes, (list, tuple)):
            matched = any(bytes(data[foff:foff+len(cand)]) == cand for cand in old_bytes)
            assert matched, f"Mismatch at offset 0x{foff:x} ({name}): got {cur[:16].hex()}"
        else:
            cur_check = bytes(data[foff:foff+len(old_bytes)])
            assert cur_check == old_bytes, f"Mismatch at offset 0x{foff:x} ({name}): expected {old_bytes.hex()}, got {cur_check.hex()}"
        data[foff:foff+len(new_bytes)] = new_bytes
        print(f"  [OK] offset 0x{foff:x} ({name})")

    for function, size, expected in (
        ("_copyin", 116, "186bfab4e9b595f2f3ff0f2da0f2ec30eaece7067ad28b9d03fa2f85facc8748"),
        ("_copyout", 124, "e818f4af7be161a56d6a33c39c07caa072ee13462dd1f167e746e38c65fa2380"),
    ):
        function_offset = text_off + symbols[function] - text_vm
        actual = hashlib.sha256(data[function_offset:function_offset + size]).hexdigest()
        assert actual == expected, f"PAN compatibility requires the verified non-PAN copyio build: {function} changed"
    for address, original, replacement, register in (
        (0xfffffff007403378, "808aa6f2", "809aa6f2", "x0"),
        (0xfffffff007403390, "818aa6f2", "819aa6f2", "x1"),
    ):
        patch_foff(text_off + address - text_vm, bytes.fromhex(original), bytes.fromhex(replacement),
                   f"non-PAN build SCTLR.SPAN=1 ({register})")

    # 1. Branding: OnePlus 13T -> OnePlus 15T
    if b"OnePlus 13T" in data:
        count = data.count(b"OnePlus 13T")
        data = bytearray(bytes(data).replace(b"OnePlus 13T", b"OnePlus 15T"))
        print(f"  [OK] Replaced {count} occurrences of 'OnePlus 13T' -> 'OnePlus 15T'")
    else:
        print("  [ALREADY] Branding is already OnePlus 15T")

    # 2. PRNG assertion bypass (cbnz w8, ... -> safe branch)
    prng_foff = text_off + (0x3ce054 - 0x240000)
    patch_foff(prng_foff, bytes.fromhex("a8050035"), bytes.fromhex("c8040035"), "PRNG ready assert")

    # 3. FIPS POST bypass
    patch_foff(text_off + (0x96c700 - 0x240000), bytes.fromhex("ff0302d1fa6703a9"), bytes.fromhex("00008052c0035fd6"), "fipspost_post return 0")
    patch_foff(text_off + (0x9906fc - 0x240000), bytes.fromhex("c0530035"), bytes.fromhex("1f2003d5"), "fips cbnz nop 1")
    patch_foff(text_off + (0x99111c - 0x240000), bytes.fromhex("80020035"), bytes.fromhex("1f2003d5"), "fips cbnz nop 2")
    patch_foff(text_off + (0x991130 - 0x240000), bytes.fromhex("00020035"), bytes.fromhex("1f2003d5"), "fips cbnz nop 3")

    # 4. CoreCrypto kext start
    patch_foff(text_off + (0x99069c - 0x240000), bytes.fromhex("ff0306d1f44f16a9"), bytes.fromhex("00008052c0035fd6"), "corecrypto_kext_start return 0")

    # 5. AMFI manifest check bypass
    patch_foff(plk_off + (0xfffffff004a98620 - plk_vm), bytes.fromhex("000700b4"), bytes.fromhex("1f2003d5"), "AMFI manifest cbz -> nop")
    patch_foff(plk_off + (0xfffffff004aa20bc - plk_vm), bytes.fromhex("c1040054"), bytes.fromhex("1f2003d5"), "AMFI manifest b.ne -> nop")

    # 6. Lock_rw 11 assertions
    lock_offsets = [
        (0x55684, 0x14000007), (0x55ca0, 0x14000007), (0x55d8c, 0xd503201f),
        (0x55e78, 0x14000007), (0x55fb8, 0xd503201f), (0x567ac, 0x1400000d),
        (0x5694c, 0x1400000d), (0x56b3c, 0x1400000a), (0x56c88, 0x14000007),
        (0x56e24, 0x14000010), (0x56fc4, 0x1400000d),
    ]
    for rel_off, op in lock_offsets:
        foff = text_off + rel_off
        old_op = struct.unpack_from("<I", data, foff)[0]
        if old_op != op:
            struct.pack_into("<I", data, foff, op)
            print(f"  [OK] lock_rw offset 0x{foff:x}: 0x{old_op:08x} -> 0x{op:08x}")
        else:
            print(f"  [ALREADY] lock_rw offset 0x{foff:x}")

    # 7. TrustCache runtime storage & AMFI null deref
    tc_storage_va = symbols.get("_trust_cache_rt_storage", 0xfffffff0071b8780)
    tc_mut_va = symbols.get("_trust_cache_mut_rt_storage", 0xfffffff007b2ef50)
    tc_storage_foff = dc_off + (tc_storage_va - dc_vm) + 0x20

    cur_tc_ptr = struct.unpack_from("<Q", data, tc_storage_foff)[0]
    if cur_tc_ptr == tc_mut_va:
        print(f"  [ALREADY] offset 0x{tc_storage_foff:x} (trust_cache_rt_storage + 0x20)")
    else:
        assert cur_tc_ptr == 0, f"Mismatch at 0x{tc_storage_foff:x}: expected 0x0, got 0x{cur_tc_ptr:x}"
        struct.pack_into("<Q", data, tc_storage_foff, tc_mut_va)
        print(f"  [OK] offset 0x{tc_storage_foff:x} (trust_cache_rt_storage + 0x20): 0x0 -> 0x{tc_mut_va:x}")

    patch_foff(plk_off + (0xfffffff004abbe50 - plk_vm), bytes.fromhex("a81240f9000140f9"), bytes.fromhex("000080d21f2003d5"), "AMFI null deref return 0")

    # 8. Exec MAC policy refusal bypass
    patch_foff(text_off + 0x49ded8, bytes.fromhex("88de02b9"), bytes.fromhex("9fde02b9"), "exec str wzr killcode")
    patch_foff(text_off + 0x49c828, bytes.fromhex("bb070034"), bytes.fromhex("3d000014"), "exec bypass MAC REFUSED b")

    # 9. AMFI PMGR check bypass
    patch_foff(plk_off + (0xfffffff004aaeb38 - plk_vm), bytes.fromhex("200e00b4"), bytes.fromhex("0f000014"), "AMFI PMGR cbz -> b (bypass)")

    # 9B. AMFI "can't has cs_enforcement_disable" panic bypass
    patch_foff(plk_off + (0xfffffff004ab4f20 - plk_vm), bytes.fromhex("00040035"), bytes.fromhex("1f2003d5"), "AMFI cs_enforcement_disable cbnz -> nop")

    load_init_va = symbols.get("_load_init_program", 0xfffffff0076e93ac)
    stage_va = symbols.get("_boot_progress_stage", 0xfffffff0079aed28)
    fb_va = symbols.get("_framebuffer", 0xfffffff007bb7a90)
    stride_va = symbols.get("_stride", 0xfffffff007bb7aa0)
    height_va = symbols.get("_height", 0xfffffff007bb7a9c)
    abort_va = symbols.get("_boot_progress_user_abort", 0xfffffff0079b1940)
    crit_va = symbols.get("_boot_progress_critical_exit", 0xfffffff0079b1944)
    exit_va = symbols.get("_boot_progress_exit", 0xfffffff0079b1950)

    call_site_foff = text_off + 0x472f28
    call_site_va = text_vm + 0x472f28

    # Hook placed in text alignment padding
    hook_va = 0xfffffff0079b1960 if text_shift != 0 else 0xfffffff0079a2010
    hook_foff = text_off + (hook_va - text_vm)

    diff = (hook_va - call_site_va) >> 2
    bl_insn = struct.pack("<I", 0x94000000 | (diff & 0x03ffffff))

    patch_foff(call_site_foff, [bytes.fromhex("21a90094"), bl_insn], bl_insn, "bsd_init call graphics handoff hook")

    # Generate the official Apple Boot Logo span table with authentic organic almond leaf (REAL_LEAF)
    APPLE = [('M', 655, 372),
             ('C', 600, 352, 560, 340, 500, 342),
             ('C', 420, 345, 372, 420, 366, 520),
             ('C', 360, 625, 400, 730, 460, 800),
             ('C', 500, 845, 560, 848, 600, 834),
             ('C', 630, 824, 680, 824, 710, 834),
             ('C', 750, 848, 805, 845, 840, 800),
             ('C', 868, 762, 893, 712, 910, 666),
             ('C', 852, 640, 820, 584, 822, 524),
             ('C', 824, 472, 850, 434, 896, 408),
             ('C', 862, 370, 805, 346, 742, 350),
             ('C', 706, 353, 682, 362, 655, 372),
             ('Z',)]
    REAL_LEAF = [
        ('M', 645, 335),
        ('C', 645, 275, 690, 220, 755, 196),
        ('C', 755, 255, 710, 310, 645, 335),
        ('Z',)
    ]

    def flatten_path(path, steps=50):
        points, start, cur = [], None, None
        for seg in path:
            op = seg[0]
            if op == 'M': cur = start = seg[1:]; points.append(cur)
            elif op == 'L': cur = seg[1:]; points.append(cur)
            elif op == 'Z':
                if cur != start: points.append(start)
            elif op == 'C':
                ctrl = seg[1:]
                for i in range(1, steps + 1):
                    t, u = i / steps, 1 - i / steps
                    x = u**3 * cur[0] + 3 * u * u * t * ctrl[0] + 3 * u * t * t * ctrl[2] + t**3 * ctrl[4]
                    y = u**3 * cur[1] + 3 * u * u * t * ctrl[1] + 3 * u * t * t * ctrl[3] + t**3 * ctrl[5]
                    points.append((x, y))
                cur = ctrl[-2:]
        return points

    poly_apple = flatten_path(APPLE)
    poly_leaf = flatten_path(REAL_LEAF)

    def point_in_polygon(x, y, poly):
        inside = False
        n = len(poly)
        p1x, p1y = poly[0]
        for i in range(n + 1):
            p2x, p2y = poly[i % n]
            if y > min(p1y, p2y):
                if y <= max(p1y, p2y):
                    if x <= max(p1x, p2x):
                        if p1y != p2y:
                            xinters = (y - p1y) * (p2x - p1x) / (p2y - p1y) + p1x
                        if p1x == p2x or x <= xinters: inside = not inside
            p1x, p1y = p2x, p2y
        return inside

    LOGO_W, LOGO_H = 240, 284
    span_table = bytearray()
    for r in range(LOGO_H):
        y = 196.0 + (r + 0.5) * (645.4 / LOGO_H)
        row_spans = []
        in_span = False
        start_c = 0
        for c in range(LOGO_W):
            x = 365.4 + (c + 0.5) * (544.6 / LOGO_W)
            is_set = point_in_polygon(x, y, poly_apple) or point_in_polygon(x, y, poly_leaf)
            if is_set and not in_span:
                in_span = True
                start_c = c
            elif not is_set and in_span:
                in_span = False
                row_spans.append((start_c, c))
        if in_span:
            row_spans.append((start_c, LOGO_W))
        span_table.append(len(row_spans))
        for s0, s1 in row_spans:
            span_table.extend([s0, s1])

    span_byte_defs = ', '.join(f'0x{b:02x}' for b in span_table)

    asm = f'''
.text
.globl _start, hook_user_abort, hook_crit_exit, hook_exit
_start:
    stp x29, x30, [sp, #-32]!
    str x19, [sp, #16]
    mov x29, sp

    // 1. Execute original load_init_program(p)
    ldr x16, =0x{load_init_va:x}
    blr x16
    mov x19, x0

    // 2. Log handoff milestone messages to live console
    ldr x16, =0x{stage_va:x}
    adr x0, msg_launchd_ok
    blr x16

    nop

    // 4. Return original load_init_program status
    mov x0, x19
    ldr x19, [sp, #16]
    ldp x29, x30, [sp], #32
    ret

display_apple_boot_logo:
    stp x29, x30, [sp, #-48]!
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    mov x29, sp

    // Get framebuffer virtual address
    ldr x8, =0x{fb_va:x}
    ldr x19, [x8]
    cbz x19, logo_done

    ldr x9, =0x{stride_va:x}
    ldr w20, [x9]
    cbz w20, logo_done

    ldr x10, =0x{height_va:x}
    ldr w21, [x10]
    cbz w21, logo_done

    // Clear lower screen from Y = 1008 (Row 24) to height (preserving rows 0..23 active boot logs)
    mov w11, #1008
    mul w12, w11, w20
    lsl x12, x12, #2
    add x10, x19, x12

    sub w13, w21, w11
    mul w13, w13, w20
    lsl x13, x13, #2
clear_lower_loop:
    stp xzr, xzr, [x10], #16
    subs x13, x13, #16
    b.hi clear_lower_loop

    // Blit centered 240x284 Apple Logo in clean black canvas
    // Center X0 = (1216 - 240) / 2 = 488
    // Y0 = 1500 (leaving 492 px pure black space above logo, 856 px below)
    mov w11, #1500
    mov w12, #488
    mul w13, w11, w20
    add w13, w13, w12
    lsl x13, x13, #2
    add x21, x19, x13

    adr x22, logo_span_data
    mov w9, #284
    lsl x14, x20, #2
    mov w15, #-1

line_loop:
    ldrb w10, [x22], #1
    cbz w10, next_line

span_loop:
    ldrb w11, [x22], #1
    ldrb w12, [x22], #1
    sub w13, w12, w11
    cbz w13, span_next

    lsl x16, x11, #2
    add x16, x21, x16
pixel_loop:
    str w15, [x16], #4
    subs w13, w13, #1
    b.ne pixel_loop

span_next:
    subs w10, w10, #1
    b.ne span_loop

next_line:
    add x21, x21, x14
    subs w9, w9, #1
    b.ne line_loop

    dsb sy
    isb

logo_done:
    ldp x21, x22, [sp, #32]
    ldp x19, x20, [sp, #16]
    ldp x29, x30, [sp], #48
    ret

hook_user_abort:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    adr x0, msg_user_abort
    ldr x16, =0x{stage_va:x}
    blr x16
    ldp x29, x30, [sp], #16
    ret

hook_crit_exit:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    mov x0, x1
    ldr x16, =0x{stage_va:x}
    blr x16
    ldp x29, x30, [sp], #16
    ret

hook_exit:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    mov x0, x1
    ldr x16, =0x{stage_va:x}
    blr x16
    ldp x29, x30, [sp], #16
    ret

.align 2
msg_launchd_ok:
    .asciz "load_init_program returned; console monitor active"
.align 2
msg_user_abort:
    .asciz "[USER ABORT] exception in EL0 task"

.align 2
logo_span_data:
    .byte {span_byte_defs}
'''
    p = subprocess.run(['clang', '-target', 'aarch64-none-elf', '-c', '-x', 'assembler', '-', '-o', '/tmp/logo_hook.o'],
                       input=asm.encode(), capture_output=True)
    assert p.returncode == 0, f"Assembler error: {p.stderr}"

    nm_out = subprocess.check_output(['llvm-nm', '/tmp/logo_hook.o']).decode()
    sym_offsets = {}
    for line in nm_out.splitlines():
        parts = line.strip().split()
        if len(parts) >= 3:
            sym_offsets[parts[2]] = int(parts[0], 16)

    subprocess.run(['llvm-objcopy', '-O', 'binary', '/tmp/logo_hook.o', '/tmp/logo_hook.bin'])
    code_bytes = Path('/tmp/logo_hook.bin').read_bytes()

    CAVE_SIZE = 1696
    assert len(code_bytes) <= CAVE_SIZE, f"Injection size {len(code_bytes)} exceeds cave limit {CAVE_SIZE}"
    padded = code_bytes + bytes(CAVE_SIZE - len(code_bytes))
    data[hook_foff:hook_foff+CAVE_SIZE] = padded
    print(f"  [OK] Injected Apple Boot Logo graphics handoff payload at 0x{hook_va:x} (foff 0x{hook_foff:x}, {len(code_bytes)} bytes)")

    # Hook userland abort and exit stubs
    def make_b(from_va, to_va):
        diff = (to_va - from_va) >> 2
        return struct.pack("<I", 0x14000000 | (diff & 0x03ffffff))

    def patch_branch_stub(va, target_va, name):
        if not va: return
        foff = text_off + (va - text_vm)
        b_target = make_b(va, target_va)
        cur_insn = struct.unpack_from("<I", data, foff)[0]
        target_insn = struct.unpack("<I", b_target)[0]
        if cur_insn == target_insn:
            print(f"  [ALREADY] offset 0x{foff:x} ({name})")
        else:
            assert cur_insn == 0xd65f03c0 or (cur_insn >> 26) == 5, f"Unexpected insn at 0x{foff:x}: 0x{cur_insn:08x}"
            data[foff:foff+4] = b_target
            print(f"  [OK] offset 0x{foff:x} ({name}): 0x{cur_insn:08x} -> 0x{target_insn:08x}")

    patch_branch_stub(abort_va, hook_va + sym_offsets["hook_user_abort"], "boot_progress_user_abort hook")
    patch_branch_stub(crit_va, hook_va + sym_offsets["hook_crit_exit"], "boot_progress_critical_exit hook")
    patch_branch_stub(exit_va, hook_va + sym_offsets["hook_exit"], "boot_progress_exit hook")

    patch_foff(text_off + 0x762978, [bytes.fromhex("ff010e6b"), bytes.fromhex("bf590071")],
               bytes.fromhex("ff010e6b"), "putc_raw use full framebuffer height")

    # B) Make _boot_progress_process_stage output the real process name (p->p_name) instead of stage literal
    #    mov x0, x1 (p->p_name); b boot_progress_stage
    patch_foff(text_off + 0x765948, bytes.fromhex("e00302aa"), bytes.fromhex("e00301aa"), "boot_progress_process_stage log process name (mov x0, x1)")

    # C) Hook _exec_activate_image to log real-time process execution paths to live console
    # At 0xfffffff0076e7ddc (foff 0x6e3ddc), replace nop (1f2003d5) with bl _boot_progress_stage (d31b0b94).
    # [sp, #0x20] contains the executable path string allocated by _exec_save_path, loaded into x0 at 0xfffffff0076e7dd8.
    patch_foff(text_off + 0x49bddc, [bytes.fromhex("1f2003d5"), bytes.fromhex("d31b0b94")], bytes.fromhex("d31b0b94"), "_exec_activate_image live path logging (bl _boot_progress_stage)")

    # D) Early Boot Task Exit Status Guarantee (_exit syscall status 0)
    # launchd requires early boot tasks (fsck, mount-phase-1, data-protection, dirs_cleaner) to exit with status 0.
    # At 0xfffffff0076eea04 (foff 0x6eaa04), replace "lsl w1, w8, #8" (015d1853) with "mov w1, #0" (01008052).
    patch_foff(text_off + 0x4a2a04, [bytes.fromhex("015d1853"), bytes.fromhex("01008052")], bytes.fromhex("01008052"), "_exit syscall force status 0 for early boot (mov w1, #0)")

    # E) Universal Platform Binary Identification (_csproc_get_platform_binary)
    # launchd verifies csops(pid, CS_OPS_STATUS, &csflags, 4) & CS_PLATFORM_BINARY (0x04000000).
    # Force _csproc_get_platform_binary (0xfffffff0076ccd30, foff 0x6c8d30) to always return 1: "mov w0, #1; ret".
    patch_foff(text_off + 0x480d30, [bytes.fromhex("800100b408cc42f9"), bytes.fromhex("20008052c0035fd6")], bytes.fromhex("20008052c0035fd6"), "_csproc_get_platform_binary force return 1")

    # 11. OSMetaClass duplicate class bypass
    # When NativeUfs links IOBlockStorageDevice into __kernel__, IOStorageFamily.kext panics on duplicate class.
    # Bypass panic by branching to next class in kext.
    patch_foff(text_off + 0x5f2ee4, bytes.fromhex("000e0054"), bytes.fromhex("eeffff17"), "OSMetaClass duplicate class bypass")

    # 12. SMMU geometry limit expansion for SM8850 (fairlady, 112 context banks)
    # SM8850 has 112 context banks (DTS reg: 0x15000000 0x100000). Total pages needed = 128 (global) + 112 = 240.
    # The SM8550 code hardcoded 0xd0000 (832 KiB / 0xd0 pages) which triggers "unsupported SMMU geometry".
    # Expand mapPhys to 0x100000 (1 MiB) and page limit to 0x100 (256 pages).
    smmu_fn = symbols.get("__ZL16smmuBypassStreamtR11OSSharedPtrI11IOMemoryMapEPjyy")
    plan_fn = symbols.get("__ZL15planUfsSmmuBankIZL16smmuBypassStreamtR11OSSharedPtrI11IOMemoryMapEPjyyE3$_0E11UfsSmmuPlantyyT_j")
    if smmu_fn and plan_fn:
        patch_foff(text_off + (smmu_fn - text_vm) + 0x34, bytes.fromhex("a101a052"), bytes.fromhex("0102a052"), "smmuBypassStream map 0x100000")
        patch_foff(text_off + (plan_fn - text_vm) + 0xf0, bytes.fromhex("7f410371"), bytes.fromhex("7f010471"), "planUfsSmmuBank max 0x100 pages")
    else:
        # Fallback to direct text offsets if static symbols are stripped
        patch_foff(text_off + 0x756870, bytes.fromhex("a101a052"), bytes.fromhex("0102a052"), "smmuBypassStream map 0x100000 (direct)")
        patch_foff(text_off + 0x75b338, bytes.fromhex("7f410371"), bytes.fromhex("7f010471"), "planUfsSmmuBank max 0x100 pages (direct)")

    # Also update inspectContextBanks for completeness
    patch_foff(text_off + 0x757470, bytes.fromhex("a101a052"), bytes.fromhex("0102a052"), "inspectContextBanks map 0x100000")
    patch_foff(text_off + 0x757500, bytes.fromhex("7f410371"), bytes.fromhex("7f010471"), "inspectContextBanks max 0x100 pages")

    # 13. SM8850 SMMU UFS stream takeover (firmware handoff SMR1 / S2CR1)
    # On SM8850 (fairlady), firmware hands off pre-configured SMR1 (0x80000060) and S2CR1 (1).
    # When NativeUfs sees stream 0x60 mapped to bank 1 (!ourBank), it triggers "conflicting UFS stream mapping".
    # Fix: Allow taking over the firmware-provided SMR slot and re-pointing S2CR to our dedicated bypass bank (111).
    if plan_fn:
        plan_foff = text_off + (plan_fn - text_vm)
        patch_foff(plan_foff + 0x13c, bytes.fromhex("7f010072"), bytes.fromhex("df010071"), "planUfsSmmuBank retain matching slot (cmp w14, #0)")
        patch_foff(plan_foff + 0x1a0, bytes.fromhex("ad01032a"), bytes.fromhex("1f2003d5"), "planUfsSmmuBank bypass !ourBank conflict (nop)")
        patch_foff(plan_foff + 0x1a8, bytes.fromhex("2b008052"), bytes.fromhex("6b000052"), "planUfsSmmuBank reuse = ourBank (eor w11, w3, #1)")
    else:
        patch_foff(text_off + 0x75b384, bytes.fromhex("7f010072"), bytes.fromhex("df010071"), "planUfsSmmuBank retain matching slot (direct)")
        patch_foff(text_off + 0x75b3e8, bytes.fromhex("ad01032a"), bytes.fromhex("1f2003d5"), "planUfsSmmuBank bypass !ourBank conflict (direct)")
        patch_foff(text_off + 0x75b3f0, bytes.fromhex("2b008052"), bytes.fromhex("6b000052"), "planUfsSmmuBank reuse = ourBank (direct)")

    # 14. Native Root Unsigned Bring-Up & Direct Block Publication
    # When booted with native-ufs-root=1 without upstream private verified block keys:
    # A) Bypass ufsBuildRootPlan requirement for distinct OS and SystemOS windows
    # B) Bypass ufsPrepareRootWindows minimum window count check (count >= 1)
    # C) Replace the unverified discard path with a direct NativeUfsBlock::start publisher loop
    start_root_fn = symbols.get("__ZN9NativeUfs9startRootEP9IOService")
    prep_root_fn = symbols.get("__ZN12_GLOBAL__N_121ufsPrepareRootWindowsIZN9NativeUfs9startRootEP9IOServiceE10OperationsEENS_24UfsRootPublicationResultERT_j")

    if start_root_fn:
        sr_foff = text_off + (start_root_fn - text_vm)
        patch_foff(sr_foff + 0x27c, bytes.fromhex("88170051"), bytes.fromhex("18000014"), "startRoot bypass ufsBuildRootPlan (b 0x79a6640)")
    else:
        patch_foff(text_off + (0xfffffff0079a65e0 - text_vm), bytes.fromhex("88170051"), bytes.fromhex("18000014"), "startRoot bypass ufsBuildRootPlan (direct)")

    if prep_root_fn:
        pr_foff = text_off + (prep_root_fn - text_vm)
        patch_foff(pr_foff + 0x2c, bytes.fromhex("62000054"), bytes.fromhex("03000014"), "ufsPrepareRootWindows count >= 1 bypass (b 0x79a6cc4)")
        pub_loop_bytes = bytes.fromhex("f40740f995100090b5423291760240f9170080d2ff0214ebca000054a07a77f8e10316aa2df8ff97f7060091faffff171a0080528f000014")
        old_discard_bytes = bytes.fromhex("e8bcfff0086d0d91a80200f948008052a82e01b9f60740f9d40600d197100090f7423291f37a74f895100090b5c23291130200b4a86a7438")
        patch_foff(pr_foff + 0x1b8, old_discard_bytes, pub_loop_bytes, "ufsPrepareRootWindows direct block publisher loop")
    else:
        patch_foff(text_off + (0xfffffff0079a6cb8 - text_vm), bytes.fromhex("62000054"), bytes.fromhex("03000014"), "ufsPrepareRootWindows count >= 1 bypass (direct)")
        pub_loop_bytes = bytes.fromhex("f40740f995100090b5423291760240f9170080d2ff0214ebca000054a07a77f8e10316aa2df8ff97f7060091faffff171a0080528f000014")
        old_discard_bytes = bytes.fromhex("e8bcfff0086d0d91a80200f948008052a82e01b9f60740f9d40600d197100090f7423291f37a74f895100090b5c23291130200b4a86a7438")
        patch_foff(text_off + (0xfffffff0079a6e44 - text_vm), old_discard_bytes, pub_loop_bytes, "ufsPrepareRootWindows direct block publisher loop (direct)")

    # 15. Rootvp Authentication Bypass (FSIOC_KERNEL_ROOTAUTH bypass in bsd_init)
    # When mounting unsigned root volume, VNOP_IOCTL(rootvnode, FSIOC_KERNEL_ROOTAUTH) fails
    # with "rootvp not authenticated after mounting @bsd_init.c:1101".
    # Bypass this check so bsd_init accepts the mounted APFS root volume and proceeds to launchd.
    bsd_init_fn = symbols.get("_bsd_init")
    if bsd_init_fn:
        bi_foff = text_off + (bsd_init_fn - text_vm)
        patch_foff(bi_foff + 0xa84, bytes.fromhex("20010037"), bytes.fromhex("09000014"), "bsd_init bypass rootauth check (b 0x76bec68)")
        patch_foff(bi_foff + 0xaa4, bytes.fromhex("800b0035"), bytes.fromhex("1f2003d5"), "bsd_init nop rootauth cbnz panic")
    else:
        patch_foff(text_off + 0x472c44, bytes.fromhex("20010037"), bytes.fromhex("09000014"), "bsd_init bypass rootauth check (direct)")
        patch_foff(text_off + 0x472c64, bytes.fromhex("800b0035"), bytes.fromhex("1f2003d5"), "bsd_init nop rootauth cbnz panic (direct)")

    # 15B. Mandatory Access Control (MAC) Mount & Permission Bypass
    # When PID 1 or early kernel hooks invoke mount(), MAC framework policy hooks
    # (AMFI & Sandbox) deny mounting with EPERM (0x01) because userland entitlements
    # are not yet initialized.
    # Force MAC mount check routines to return 0 (success) and skip coveredvp permission checks.
    mac_mount_fn = symbols.get("_mac_mount_check_mount")
    mac_mount_late_fn = symbols.get("_mac_mount_check_mount_late")
    mac_remount_fn = symbols.get("_mac_mount_check_remount")
    mac_snapshot_fn = symbols.get("_mac_mount_check_snapshot_mount")
    mac_label_fn = symbols.get("_mac_mount_check_label_update")
    prep_coveredvp_fn = symbols.get("_prepare_coveredvp")

    ret0_bytes = bytes.fromhex("00008052c0035fd6")  # mov w0, #0; ret

    if mac_mount_fn:
        patch_foff(text_off + (mac_mount_fn - text_vm), [bytes.fromhex("fc6fbaa9fa6701a9"), ret0_bytes], ret0_bytes, "_mac_mount_check_mount bypass")
    else:
        patch_foff(text_off + 0x71a104, [bytes.fromhex("fc6fbaa9fa6701a9"), ret0_bytes], ret0_bytes, "_mac_mount_check_mount bypass (direct)")

    if mac_mount_late_fn:
        patch_foff(text_off + (mac_mount_late_fn - text_vm), [bytes.fromhex("f85fbca9f65701a9"), ret0_bytes], ret0_bytes, "_mac_mount_check_mount_late bypass")
    else:
        patch_foff(text_off + 0x71a2c4, [bytes.fromhex("f85fbca9f65701a9"), ret0_bytes], ret0_bytes, "_mac_mount_check_mount_late bypass (direct)")

    if mac_remount_fn:
        patch_foff(text_off + (mac_remount_fn - text_vm), [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_mount_check_remount bypass")
    else:
        patch_foff(text_off + 0x71aac0, [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_mount_check_remount bypass (direct)")

    if mac_snapshot_fn:
        patch_foff(text_off + (mac_snapshot_fn - text_vm), [bytes.fromhex("fc6fbaa9fa6701a9"), ret0_bytes], ret0_bytes, "_mac_mount_check_snapshot_mount bypass")
    else:
        patch_foff(text_off + 0x71a76c, [bytes.fromhex("fc6fbaa9fa6701a9"), ret0_bytes], ret0_bytes, "_mac_mount_check_snapshot_mount bypass (direct)")

    if mac_label_fn:
        patch_foff(text_off + (mac_label_fn - text_vm), [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_mount_check_label_update bypass")
    else:
        patch_foff(text_off + 0x71b2f8, [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_mount_check_label_update bypass (direct)")

    if prep_coveredvp_fn:
        b_skip_perm = bytes.fromhex("13000014")  # b #0xfffffff00748f884
        patch_foff(text_off + (prep_coveredvp_fn - text_vm) + 0x80, [bytes.fromhex("64020037"), b_skip_perm], b_skip_perm, "_prepare_coveredvp skip getattr & suser check")
    else:
        b_skip_perm = bytes.fromhex("13000014")
        patch_foff(text_off + 0x243838, [bytes.fromhex("64020037"), b_skip_perm], b_skip_perm, "_prepare_coveredvp skip getattr & suser check (direct)")

    # 15C. Mandatory Access Control (MAC) Vnode Open & Device Access Bypass
    # When _mount_common opens the underlying block device (e.g., /dev/disk3 or /dev/disk2),
    # MAC framework calls _mac_vnode_check_open which denies access (EPERM 0x01) without
    # disk-device-access entitlements.
    # Force _mac_vnode_check_open to return 0 and bypass device authorize checks.
    mac_vnode_open_fn = symbols.get("_mac_vnode_check_open")
    mac_vnode_ioctl_fn = symbols.get("_mac_vnode_check_ioctl")
    mac_vnode_read_fn = symbols.get("_mac_vnode_check_read")
    mac_vnode_write_fn = symbols.get("_mac_vnode_check_write")

    if mac_vnode_open_fn:
        patch_foff(text_off + (mac_vnode_open_fn - text_vm), [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_vnode_check_open bypass")
    else:
        patch_foff(text_off + 0x717230, [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_vnode_check_open bypass (direct)")

    if mac_vnode_ioctl_fn:
        patch_foff(text_off + (mac_vnode_ioctl_fn - text_vm), [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_vnode_check_ioctl bypass")
    else:
        patch_foff(text_off + 0x7167d8, [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_vnode_check_ioctl bypass (direct)")

    if mac_vnode_read_fn:
        patch_foff(text_off + (mac_vnode_read_fn - text_vm), [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_vnode_check_read bypass")
    else:
        patch_foff(text_off + 0x7173dc, [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_vnode_check_read bypass (direct)")

    if mac_vnode_write_fn:
        patch_foff(text_off + (mac_vnode_write_fn - text_vm), [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_vnode_check_write bypass")
    else:
        patch_foff(text_off + 0x719654, [bytes.fromhex("fa67bba9f85f01a9"), ret0_bytes], ret0_bytes, "_mac_vnode_check_write bypass (direct)")

    # In _mount_common: bypass _mac_vnode_check_open call site on block device
    # At 0xfffffff00748ea4c (foff 0x48aa4c): bl _mac_vnode_check_open (f9511394) -> mov w0, #0 (00008052)
    patch_foff(text_off + 0x242a4c, [bytes.fromhex("f9511394"), bytes.fromhex("00008052")], bytes.fromhex("00008052"), "_mount_common bypass devvp _mac_vnode_check_open")

    # In _mount_common: bypass device node authorization check
    # At 0xfffffff00748e4d4 (foff 0x48a4d4): cbz w0, #0xfffffff00748e504 (80010034) -> b #0xfffffff00748e504 (0c000014)
    patch_foff(text_off + 0x2424d4, [bytes.fromhex("80010034"), bytes.fromhex("0c000014")], bytes.fromhex("0c000014"), "_mount_common bypass devvp _vnode_authorize")

    # 16. Option B: SystemOS (Cryptex) Auto-Mount & DYLD_SHARED_CACHE_DIR Injection
    # When PID 1 (/sbin/launchd) boots, dyld in EL0 requires the shared cache (dyld_shared_cache_arm64).
    # On non-Apple hardware, Cryptex1 (SystemOS) is unmounted on the secondary slice.
    # Intercept load_init_program_at_path right before __mac_execve:
    # 1. Log root mount device (f_mntfromname) to know exact root BSD disk
    # 2. IOSleep(300) to allow IOKit workloop and AppleAPFS to probe Window 1 (SystemOS)
    # 3. Mount SystemOS container to "/" (MNT_UNION) or "/private/preboot"
    #    with ENOENT filtering so non-existent devices don't scroll the screen
    # 4. Update dyld_flags |= 8 and commpage_update_dyld_flags (cache discovery, not filesystem authorization)
    # 5. Inject DYLD_SHARED_CACHE_DIR and DYLD_FALLBACK_LIBRARY_PATH into PID 1 envp via copyout
    # 6. Call original ___mac_execve with the augmented envp

    # Restore pristine zero padding and ARM64 exception vectors at old cave (0xfffffff0073fd9a8)
    old_cave_va = 0xfffffff0073fd9a8
    old_cave_foff = text_off + (old_cave_va - text_vm)
    vec_foff = text_off + (0xfffffff0073fe000 - text_vm)
    # The pristine area was 1624 bytes of zero padding followed by 00040014 at 0x3fa000 (_ExceptionVectorsBase)
    data[old_cave_foff:vec_foff] = bytes(vec_foff - old_cave_foff)
    data[vec_foff:vec_foff+4] = bytes.fromhex("00040014")
    print(f"  [OK] Cleared bounded pre-vector padding and restored original vector branch at 0x{old_cave_va:x}")

    # Place new hook in the 5,712-byte zero cave at the end of __TEXT_EXEC
    mount_cave_va = 0xfffffff007a6e9c0
    mount_cave_foff = text_off + (mount_cave_va - text_vm)
    execve_site_va = 0xfffffff0076e9700
    execve_site_foff = text_off + (execve_site_va - text_vm)

    # The true syscall entry point of mount() in XNU (vfs_syscalls.c) is at 0xfffffff00748ebf0.
    mount_fn = 0xfffffff00748ebf0
    copyout_fn = symbols.get("_copyout", 0xfffffff0073f58d8)
    commpage_fn = symbols.get("_commpage_update_dyld_flags", 0xfffffff00740dd60)
    dyld_flags_va = symbols.get("_dyld_flags", 0xfffffff007b2d660)
    rootvnode_va = symbols.get("_rootvnode", 0xfffffff007b18ce8)
    execve_fn = symbols.get("___mac_execve", 0xfffffff0076e8ef8)
    stage_fn = symbols.get("_boot_progress_stage", 0xfffffff0079aed28)
    iosleep_fn = symbols.get("_IOSleep", 0xfffffff007899e74)
    context_fn = symbols["_vfs_context_current"]
    lookup_fn = symbols["_vnode_lookup"]
    vnode_put_fn = symbols["_vnode_put"]
    strncmp_fn = symbols["_strncmp"]
    copyinstr_fn = symbols["_copyinstr"]
    trace_state_va = 0xfffffff007bb9000
    data_vm, data_vmsz, data_off, data_fsz = segs["__DATA"]
    assert data_vm + data_fsz <= trace_state_va
    assert data_sections_end <= trace_state_va < trace_state_va + 704 <= data_vm + data_vmsz
    assert not any(trace_state_va <= address < trace_state_va + 704 for address in symbols.values())
    exec_trace_calls = [
        ("cloneproc", 0xfffffff0076e9014, "_cloneproc", "ef2b0094", "pointer"),
        ("activate", 0xfffffff0076e906c, "_exec_activate_image", "cefaff97", "status"),
        ("switch_task", 0xfffffff0076e90f4, "_proc_exec_switch_task", "5bfcff97", "pointer"),
        ("signature", 0xfffffff0076e91f4, "_process_signature", "65fdff97", "status"),
        ("load_machfile", 0xfffffff0076e4504, "_load_machfile", "0d340294", "status"),
        ("copyout_strings", 0xfffffff0076e4ab8, "_exec_copyout_strings", "8f1a0094", "status"),
    ]
    exec_trace_asm = ""
    for label, call_va, function, original, result_kind in exec_trace_calls:
        if result_kind == "pointer":
            result_strings = f"""
str_exec_{label}_null:
    .asciz "exec-stage {label} returned NULL"
str_exec_{label}_nonnull:
    .asciz "exec-stage {label} returned non-NULL"
"""
            result_asm = f"""
    adr x0, str_exec_{label}_nonnull
    cbnz x19, 1f
    adr x0, str_exec_{label}_null
1:
    ldr x16, ={stage_fn:#x}
    blr x16
"""
        else:
            result_strings = f"""
str_exec_{label}_return:
    .asciz "exec-stage {label}"
"""
            result_asm = f"""
    adr x0, str_exec_{label}_return
    mov w1, w19
    bl log_exec_result
"""
        detail_asm = ""
        if label == "switch_task":
            detail_asm = f"""
    ldr x0, [sp, #24]
    ldr x16, ={symbols['_task_is_active']:#x}
    blr x16
    mov w1, w0
    adr x0, str_switch_task_active
    bl log_exec_result
    ldr x16, ={symbols['_current_thread']:#x}
    blr x16
    ldr x16, ={symbols['_thread_is_active']:#x}
    blr x16
    mov w1, w0
    adr x0, str_switch_thread_active
    bl log_exec_result
    ldr x8, [sp]
    ldr w1, [x8, #0x458]
    adr x0, str_switch_proc_flags
    bl log_exec_result
"""
        exec_trace_asm += f"""
.align 2
trace_exec_{label}:
    sub sp, sp, #96
    stp x0, x1, [sp]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x19, x20, [sp, #64]
    stp x29, x30, [sp, #80]
    add x29, sp, #80
    adr x0, str_exec_{label}_begin
    ldr x16, ={stage_fn:#x}
    blr x16
{detail_asm}
    ldp x0, x1, [sp]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldr x16, ={symbols[function]:#x}
    blr x16
    mov x19, x0
{result_asm}
    mov x0, x19
    ldp x19, x20, [sp, #64]
    ldp x29, x30, [sp, #80]
    add sp, sp, #96
    ret
str_exec_{label}_begin:
    .asciz "exec-stage {label} begin"
{result_strings}
"""
    trace_calls = [
        ("coveredvp", 0xfffffff00748dc7c, "_prepare_coveredvp", "cf060094"),
        ("filesystem", 0xfffffff00748e1c0, "_VFS_MOUNT", "e5600094"),
        ("device_open", 0xfffffff00748ea60, "_VNOP_OPEN", "626b0094"),
        ("setmounting", 0xfffffff00748e87c, "_vfs_setmounting", "a7daff97"),
    ]
    trace_asm = ""
    for label, call_va, function, original in trace_calls:
        trace_asm += f"""
.align 2
trace_{label}:
    stp x29, x30, [sp, #-32]!
    str x19, [sp, #16]
    mov x29, sp
    ldr x16, ={symbols[function]:#x}
    blr x16
    mov w19, w0
    cbz w19, 1f
    mov w2, w19
    adr x0, str_trace_label
    adr x1, str_trace_{label}
    bl log_mount_result
1:
    mov w0, w19
    ldr x19, [sp, #16]
    ldp x29, x30, [sp], #32
    ret
str_trace_{label}:
    .asciz "{label}"
"""

    mount_asm = f"""
.text
.align 2
.globl hook_systemos_mount_and_execve

hook_systemos_mount_and_execve:
    sub sp, sp, #96
    stp x29, x30, [sp]
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    stp x23, x24, [sp, #48]
    stp x25, x26, [sp, #64]
    stp x27, x28, [sp, #80]
    add x29, sp, #0

    mov x19, x0    // p (proc_t)
    mov x20, x1    // args (&init_exec_args)
    mov x21, x2    // scratch_addr
    stp xzr, xzr, [x20, #16]

    adr x0, msg_mount_start
    ldr x16, ={stage_fn:#x}
    blr x16

    // 0. Log root mount device: rootvnode->v_mount->mnt_vfsstat.f_mntfromname
    mov x24, #0
    ldr x8, ={rootvnode_va:#x}
    ldr x0, [x8]
    cbz x0, 1f
    ldr x0, [x0, #0xd8]
    cbz x0, 1f
    add x0, x0, #0x4e4
    mov x24, x0
    ldr x16, ={stage_fn:#x}
    blr x16
1:

    // 1. IOSleep(1000) to allow AppleAPFS to probe Window 1
    mov w0, #1000
    ldr x16, ={iosleep_fn:#x}
    blr x16

    adr x26, str_existing_cache
    adr x0, str_cache_preboot
    bl probe_cache
    cbz w0, preboot_ready
    adr x0, str_cache_union
    bl probe_cache
    cbz w0, union_ready
    adr x0, str_cache_mnt1
    bl probe_cache
    cbz w0, mnt1_ready

    // 2. Candidate loop
    adr x25, cand_table
loop_dev:
    ldr w26, [x25], #4       // offset
    cbz w26, cand_fail
    ldr w27, [x25], #4       // len
    adr x0, cand_table
    add x26, x0, w26, sxtw   // dev_str pointer
    cbz x24, 5f
    mov x0, x26
    mov x1, x24
    sub w2, w27, #1
    ldr x16, ={strncmp_fn:#x}
    blr x16
    cbnz w0, 5f
    sub w8, w27, #1
    ldrb w8, [x24, w8, uxtw]
    cbz w8, loop_dev
    cmp w8, #115
    b.eq loop_dev
5:

    mov x0, x26              // dev_str
    mov w1, w27              // dev_str len
    mov w2, #0x01            // flags = MNT_RDONLY
    adr x3, str_preboot
    mov w4, #17
    bl try_one_mount
    cbz w0, preboot_ok

    cmp w0, #2
    b.eq 2f
    mov w2, w0
    mov x0, x26
    adr x1, str_preboot
    bl log_mount_result
2:
    // Target B: Try Union Mount onto "/" (flags = 0x21: MNT_RDONLY | MNT_UNION)
    mov x0, x26              // dev_str
    mov w1, w27              // dev_str len
    mov w2, #0x21            // flags = MNT_RDONLY | MNT_UNION
    adr x3, str_slash        // mountpoint "/"
    mov w4, #2               // mountpoint len
    bl try_one_mount
    cbz w0, union_ok

    cmp w0, #2
    b.eq 3f
    mov w2, w0
    mov x0, x26
    adr x1, str_slash
    bl log_mount_result
3:
    mov x0, x26              // dev_str
    mov w1, w27              // dev_str len
    mov w2, #0x01            // flags = MNT_RDONLY
    adr x3, str_mnt1
    mov w4, #6
    bl try_one_mount
    cbz w0, mnt1_ok

    cmp w0, #2
    b.eq 4f
    mov w2, w0
    mov x0, x26
    adr x1, str_mnt1
    bl log_mount_result
4:
    b loop_dev

mnt1_ok:
    adr x0, str_cache_mnt1
    bl probe_cache
    cbnz w0, cache_unavailable
mnt1_ready:
    mov x0, x26
    ldr x16, ={stage_fn:#x}
    blr x16
    adr x0, msg_mnt1_ok
    ldr x16, ={stage_fn:#x}
    blr x16
    adr x22, str_env1_mnt1
    adr x23, str_env2_mnt1
    mov x24, #str_env1_mnt1_end - str_env1_mnt1
    mov x28, #str_env2_mnt1_end - str_env2_mnt1
    b mount_success

preboot_ok:
    adr x0, str_cache_preboot
    bl probe_cache
    cbnz w0, cache_unavailable
preboot_ready:
    mov x0, x26
    ldr x16, ={stage_fn:#x}
    blr x16
    adr x0, msg_preboot_ok
    ldr x16, ={stage_fn:#x}
    blr x16
    adr x22, str_env1_preboot
    adr x23, str_env2_preboot
    mov x24, #str_env1_preboot_end - str_env1_preboot
    mov x28, #str_env2_preboot_end - str_env2_preboot
    b mount_success

union_ok:
    adr x0, str_cache_union
    bl probe_cache
    cbnz w0, cache_unavailable
union_ready:
    mov x0, x26
    ldr x16, ={stage_fn:#x}
    blr x16
    adr x0, msg_union_ok
    ldr x16, ={stage_fn:#x}
    blr x16
    adr x22, str_env1_union
    adr x23, str_env2_union
    mov x24, #str_env1_union_end - str_env1_union
    mov x28, #str_env2_union_end - str_env2_union
    b mount_success

cache_unavailable:
    mov w2, w0
    adr x0, str_cache_label
    adr x1, str_lookup_label
    bl log_mount_result
    b exec_original

cand_fail:
    adr x0, msg_all_fail
    ldr x16, ={stage_fn:#x}
    blr x16
    b exec_original

mount_success:
    // dyld_flags |= 8; commpage_update_dyld_flags(dyld_flags)
    ldr x8, ={dyld_flags_va:#x}
    ldr x0, [x8]
    orr x0, x0, #8
    str x0, [x8]
    ldr x16, ={commpage_fn:#x}
    blr x16

inject_env:
    // copyout DYLD_SHARED_CACHE_DIR from [x22]
    mov x0, x22
    add x1, x21, #0x400
    mov x2, x24
    ldr x16, ={copyout_fn:#x}
    blr x16
    cbnz w0, env_fail

    // copyout DYLD_FALLBACK_LIBRARY_PATH from [x23]
    mov x0, x23
    add x1, x21, #0x600
    mov x2, x28
    ldr x16, ={copyout_fn:#x}
    blr x16
    cbnz w0, env_fail

    // Vector [scratch+0x400, scratch+0x600, 0]
    sub sp, sp, #32
    add x8, x21, #0x400
    str x8, [sp]
    add x8, x21, #0x600
    str x8, [sp, #8]
    str xzr, [sp, #16]

    mov x0, sp
    add x1, x21, #0x500
    mov x2, #24
    ldr x16, ={copyout_fn:#x}
    blr x16
    add sp, sp, #32
    cbnz w0, env_fail

    // Set args->envp
    add x8, x21, #0x500
    str x8, [x20, #16]
    str xzr, [x20, #24]

    adr x0, msg_env_ok
    ldr x16, ={stage_fn:#x}
    blr x16
    b exec_original

env_fail:
    mov w2, w0
    adr x0, str_env_label
    adr x1, str_copyout_label
    bl log_mount_result

exec_original:
    ldr x8, ={trace_state_va:#x}
    stp xzr, xzr, [x8]
    stp xzr, xzr, [x8, #16]
    mov w9, #1
    str w9, [x8]
    ldr x0, [x20]
    bl log_init_exec_path
    mov x0, x19
    mov x1, x20
    ldr x16, ={execve_fn:#x}
    blr x16
    mov x22, x0
    adr x0, str_exec_return
    mov w1, w22
    bl log_exec_result
    mov x0, x22

    ldp x29, x30, [sp]
    ldp x19, x20, [sp, #16]
    ldp x21, x22, [sp, #32]
    ldp x23, x24, [sp, #48]
    ldp x25, x26, [sp, #64]
    ldp x27, x28, [sp, #80]
    add sp, sp, #96
    ret

log_init_exec_path:
    sub sp, sp, #176
    stp x29, x30, [sp, #160]
    add x29, sp, #160
    add x1, sp, #10
    mov x2, #128
    add x3, sp, #144
    ldr x16, ={copyinstr_fn:#x}
    blr x16
    cbnz w0, exec_path_failed
    mov x8, sp
    adr x9, str_exec_prefix
1:
    ldrb w10, [x9], #1
    cbz w10, 2f
    strb w10, [x8], #1
    b 1b
2:
    mov x0, sp
    ldr x16, ={stage_fn:#x}
    blr x16
    b exec_path_done
exec_path_failed:
    mov w1, w0
    adr x0, str_exec_path_failed
    bl log_exec_result
exec_path_done:
    ldp x29, x30, [sp, #160]
    add sp, sp, #176
    ret

log_exec_result:
    uxtw x1, w1
    mov w2, #28
    adr x3, str_exec_result_prefix
    b log_hex_value
log_trace_value:
    mov w2, #60
    adr x3, str_trace_value_prefix
log_hex_value:
    sub sp, sp, #112
    stp x29, x30, [sp, #96]
    add x29, sp, #96
    mov x8, sp
    mov x9, x0
    mov x12, x1
    mov w13, #60
1:
    ldrb w10, [x9], #1
    cbz w10, 2f
    strb w10, [x8], #1
    subs w13, w13, #1
    b.ne 1b
2:
    mov x9, x3
3:
    ldrb w10, [x9], #1
    cbz w10, 4f
    strb w10, [x8], #1
    b 3b
4:
    adr x9, hex_chars
    mov w13, w2
5:
    lsrv x10, x12, x13
    and w10, w10, #15
    ldrb w10, [x9, w10, uxtw]
    strb w10, [x8], #1
    subs w13, w13, #4
    b.ge 5b
    strb wzr, [x8]
    mov x0, sp
    ldr x16, ={stage_fn:#x}
    blr x16
    ldp x29, x30, [sp, #96]
    add sp, sp, #112
    ret

// try_one_mount(x0: dev_str, w1: dev_len, w2: flags, x3: mountpoint, w4: mountpoint_len) -> w0: errno
try_one_mount:
    sub sp, sp, #0x1b0
    stp x29, x30, [sp, #0x180]
    stp x22, x23, [sp, #0x190]
    stp x24, x25, [sp, #0x1a0]
    add x29, sp, #0x180

    mov x22, x0       // dev_str
    mov w23, w1       // dev_len
    mov w24, w2       // flags
    mov x25, x3       // mountpoint
    str w4, [sp, #0x178]

    // copyout("apfs", scratch + 0x100, 5)
    adr x0, str_apfs
    add x1, x21, #0x100
    mov x2, #5
    ldr x16, ={copyout_fn:#x}
    blr x16
    cbnz w0, mount_return

    // copyout(mountpoint, scratch + 0x120, mountpoint_len)
    mov x0, x25
    add x1, x21, #0x120
    ldr w2, [sp, #0x178]
    ldr x16, ={copyout_fn:#x}
    blr x16
    cbnz w0, mount_return

    // copyout(dev_str, scratch + 0x160, dev_len)
    mov x0, x22
    add x1, x21, #0x160
    uxtw x2, w23
    ldr x16, ={copyout_fn:#x}
    blr x16
    cbnz w0, mount_return

    // Zero mount_data (0x150 bytes) at [sp]
    mov x0, sp
    mov x1, #0x150
4:  stp xzr, xzr, [x0], #16
    subs x1, x1, #16
    b.gt 4b

    // mount_data[0:8] = spec (scratch + 0x160)
    add x8, x21, #0x160
    str x8, [sp]
    mov x8, #1
    str x8, [sp, #8]
    mov w8, #1
    strh w8, [sp, #16]
    // anonymous_owner = 99 (auth_mode, uid, gid)
    mov w8, #99
    str w8, [sp, #0x144]
    str w8, [sp, #0x148]

    // copyout(mount_data, scratch + 0x200, 0x150)
    mov x0, sp
    add x1, x21, #0x200
    mov x2, #0x150
    ldr x16, ={copyout_fn:#x}
    blr x16
    cbnz w0, mount_return

    // Prepare struct mount_args at [sp, #0x150]
    add x8, x21, #0x100
    str x8, [sp, #0x150]    // type
    add x8, x21, #0x120
    str x8, [sp, #0x158]    // path
    str w24, [sp, #0x160]   // flags
    str wzr, [sp, #0x164]
    add x8, x21, #0x200
    str x8, [sp, #0x168]    // data

    // mount(p, &request, &retval)
    mov x0, x19             // proc_t p
    add x1, sp, #0x150      // &request
    add x2, sp, #0x170      // &retval
    ldr x16, ={mount_fn:#x}
    blr x16

mount_return:
    ldp x24, x25, [sp, #0x1a0]
    ldp x22, x23, [sp, #0x190]
    ldp x29, x30, [sp, #0x180]
    add sp, sp, #0x1b0
    ret

log_mount_result:
    sub sp, sp, #96
    stp x29, x30, [sp, #80]
    mov x29, sp

    mov x8, sp
    mov x9, x0
    mov w12, w2
1:
    ldrb w10, [x9], #1
    cbz w10, 2f
    strb w10, [x8], #1
    b 1b
2:
    mov w10, #32
    strb w10, [x8], #1
    mov x9, x1
3:
    ldrb w10, [x9], #1
    cbz w10, 4f
    strb w10, [x8], #1
    b 3b
4:
    adr x9, str_prefix_err
5:
    ldrb w10, [x9], #1
    cbz w10, 6f
    strb w10, [x8], #1
    b 5b
6:
    mov x11, x8
    adr x8, hex_chars
    and w9, w12, #0xf
    lsr w10, w12, #4
    and w10, w10, #0xf
    ldrb w9, [x8, w9, uxtw]
    ldrb w10, [x8, w10, uxtw]
    strb w10, [x11]
    strb w9, [x11, #1]
    strb wzr, [x11, #2]

    mov x0, sp
    ldr x16, ={stage_fn:#x}
    blr x16

    ldp x29, x30, [sp, #80]
    add sp, sp, #96
    ret

probe_cache:
    sub sp, sp, #48
    stp x29, x30, [sp, #16]
    stp x19, x20, [sp, #32]
    add x29, sp, #16
    mov x19, x0
    str xzr, [sp]
    ldr x16, ={context_fn:#x}
    blr x16
    mov x3, x0
    mov x0, x19
    mov w1, #0
    mov x2, sp
    ldr x16, ={lookup_fn:#x}
    blr x16
    cbnz w0, probe_return
    ldr x0, [sp]
    cbz x0, probe_invalid
    ldr x16, ={vnode_put_fn:#x}
    blr x16
    mov w0, #0
    b probe_return
probe_invalid:
    mov w0, #22
probe_return:
    ldp x19, x20, [sp, #32]
    ldp x29, x30, [sp, #16]
    add sp, sp, #48
    ret

{trace_asm}
{exec_trace_asm}

.align 2
trace_device_busy:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    adr x0, msg_device_busy
    ldr x16, ={stage_fn:#x}
    blr x16
    ldp x29, x30, [sp], #16
    mov w28, #16
    ret

trace_user_claim:
    ldr x8, ={trace_state_va:#x}
    ldr w9, [x8]
    cbz w9, claim_denied
    add x8, x8, x0
1:
    ldxr w9, [x8]
    cmp w9, w1
    b.hs claim_denied
    add w9, w9, #1
    stxr w10, w9, [x8]
    cbnz w10, 1b
    mov w0, #1
    ret
claim_denied:
    clrex
    mov w0, #0
    ret

trace_user_return:
    sub sp, sp, #96
    stp x0, x1, [sp]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x19, x20, [sp, #64]
    stp x29, x30, [sp, #80]
    add x29, sp, #80
    mov w0, #4
    mov w1, #4
    bl trace_user_claim
    mov w19, w0
    cbz w19, user_return_call
    adr x0, str_user_return_pc
    ldr x1, [x21, #0x108]
    bl log_trace_value
user_return_call:
    ldp x0, x1, [sp]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldr x16, ={symbols['_recount_enter_user']:#x}
    blr x16
    mov x20, x0
    cbz w19, user_return_done
    adr x0, str_user_recount_done
    ldr x16, ={stage_fn:#x}
    blr x16
user_return_done:
    mov x0, x20
    ldp x19, x20, [sp, #64]
    ldp x29, x30, [sp, #80]
    add sp, sp, #96
    ret

trace_user_restore:
    sub sp, sp, #176
    stp x0, x1, [sp]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    str x18, [sp, #144]
    mrs x8, nzcv
    str x8, [sp, #152]
    stp x29, x30, [sp, #160]
    add x29, sp, #160
    mov w0, #24
    mov w1, #4
    bl trace_user_claim
    cbz w0, user_restore_done
    adr x0, str_user_restore_pc
    ldr x1, [x21, #0x108]
    bl log_trace_value
    adr x0, str_user_restore_cpsr
    ldr w1, [x21, #0x110]
    bl log_trace_value
    adr x0, str_user_restore_sp
    ldr x1, [x21, #0x100]
    bl log_trace_value
    adr x0, str_user_restore_sctlr
    mrs x1, sctlr_el1
    bl log_trace_value
user_restore_done:
    ldp x0, x1, [sp]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldr x18, [sp, #152]
    msr nzcv, x18
    ldr x18, [sp, #144]
    ldp x29, x30, [sp, #160]
    add sp, sp, #176
user_restore_resume:
    .word 0x14000000 | (((0xfffffff0073ff900 - {mount_cave_va:#x} - (. - hook_systemos_mount_and_execve)) >> 2) & 0x03ffffff)

trace_user_bootstrap:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    mov w0, #20
    mov w1, #4
    bl trace_user_claim
    cbz w0, user_bootstrap_done
    adr x0, str_user_bootstrap
    ldr x16, ={stage_fn:#x}
    blr x16
user_bootstrap_done:
    ldp x29, x30, [sp], #16
    ldr x16, ={symbols['_dtrace_thread_bootstrap']:#x}
    br x16

trace_user_exception:
    stp x29, x30, [sp, #-32]!
    str x20, [sp, #16]
    mov x29, sp
    ldr w8, [x19]
    cmp w8, #21
    b.ne user_exception_done
    ldr w8, [x19, #0x110]
    tst w8, #15
    b.eq user_exception_el0
    ldr x8, ={trace_state_va:#x}
    ldr w8, [x8, #4]
    cbz w8, user_exception_done
    mov w20, #1
    mov w0, #28
    mov w1, #4
    b user_exception_claim
user_exception_el0:
    mov w20, #0
    mov w0, #8
    mov w1, #4
    lsr w8, w24, #26
    cmp w8, #21
    b.ne user_exception_claim
    mov w0, #12
    mov w1, #12
user_exception_claim:
    bl trace_user_claim
    cbz w0, user_exception_done
    adr x0, str_user_esr
    cbz w20, 1f
    adr x0, str_kernel_esr
1:
    uxtw x1, w24
    bl log_trace_value
    adr x0, str_user_pc
    cbz w20, 1f
    adr x0, str_kernel_pc
1:
    ldr x1, [x19, #0x108]
    bl log_trace_value
    cbnz w20, user_exception_far
    lsr w8, w24, #26
    cmp w8, #21
    b.ne user_exception_far
    adr x0, str_user_svc
    ldr x1, [x19, #0x88]
    b user_exception_value
user_exception_far:
    adr x0, str_user_far
    cbz w20, 1f
    adr x0, str_kernel_far
1:
    mov x1, x25
user_exception_value:
    bl log_trace_value
    cbz w20, user_exception_done
    ldr x8, ={trace_state_va:#x}
    ldr w8, [x8, #28]
    cmp w8, #1
    b.ne user_exception_done
    adr x0, str_kernel_cpsr
    ldr w1, [x19, #0x110]
    bl log_trace_value
    adr x0, str_kernel_lr
    ldr x1, [x19, #0xf8]
    bl log_trace_value
    adr x0, str_kernel_x0
    ldr x1, [x19, #8]
    bl log_trace_value
    adr x0, str_kernel_x2
    ldr x1, [x19, #0x18]
    bl log_trace_value
user_exception_done:
    ldr x20, [sp, #16]
    ldp x29, x30, [sp], #32
    ldr x16, ={symbols['_current_thread']:#x}
    br x16

trace_kernel_fast_fault:
    adr x17, str_kernel_fast_fault
    ldr x16, ={symbols['_arm_fast_fault']:#x}
    b trace_kernel_fault_result
trace_kernel_vm_fault:
    adr x17, str_kernel_vm_fault
    ldr x16, ={symbols['_vm_fault$XNU_INTERNAL']:#x}
trace_kernel_fault_result:
    stp x29, x30, [sp, #-32]!
    stp x19, x20, [sp, #16]
    mov x29, sp
    mov x20, x17
    blr x16
    mov x19, x0
    ldr x8, ={trace_state_va:#x}
    ldr w8, [x8, #28]
    cbz w8, kernel_fault_result_done
    mov w0, #16
    mov w1, #8
    bl trace_user_claim
    cbz w0, kernel_fault_result_done
    mov x0, x20
    mov w1, w19
    bl log_exec_result
kernel_fault_result_done:
    mov x0, x19
    ldp x19, x20, [sp, #16]
    ldp x29, x30, [sp], #32
    ret

.align 2
cand_table:
    .word dev_disk3s1 - cand_table, 13
    .word dev_disk2s1 - cand_table, 13
    .word dev_disk4s1 - cand_table, 13
    .word dev_disk3 - cand_table, 11
    .word dev_disk2 - cand_table, 11
    .word dev_disk1 - cand_table, 11
    .word dev_disk4 - cand_table, 11
    .word dev_disk1s1 - cand_table, 13
    .word 0, 0

hex_chars:
    .ascii "0123456789abcdef"
str_prefix_err:
    .asciz " err=0x"
str_env_label:
    .asciz "env"
str_copyout_label:
    .asciz "copyout"
str_trace_label:
    .asciz "mount-stage"
str_existing_cache:
    .asciz "existing dyld cache reused"
str_cache_label:
    .asciz "cache-missing"
str_lookup_label:
    .asciz "vnode_lookup"
str_exec_prefix:
    .asciz "PID1 exec "
str_exec_return:
    .asciz "PID1 __mac_execve"
str_exec_path_failed:
    .asciz "PID1 path copyinstr"
str_exec_result_prefix:
    .asciz " ret=0x"
str_trace_value_prefix:
    .asciz "=0x"
str_user_return_pc:
    .asciz "EL0 recount begin PC"
str_user_recount_done:
    .asciz "EL0 recount done"
str_user_restore_pc:
    .asciz "EL0 restore PC"
str_user_restore_cpsr:
    .asciz "EL0 restore CPSR"
str_user_restore_sp:
    .asciz "EL0 restore SP"
str_user_restore_sctlr:
    .asciz "EL0 restore SCTLR"
str_kernel_esr:
    .asciz "EL1 sync ESR"
str_kernel_pc:
    .asciz "EL1 sync PC"
str_kernel_far:
    .asciz "EL1 sync FAR"
str_kernel_cpsr:
    .asciz "EL1 saved CPSR"
str_kernel_lr:
    .asciz "EL1 saved LR"
str_kernel_x0:
    .asciz "EL1 saved x0"
str_kernel_x2:
    .asciz "EL1 saved x2"
str_kernel_fast_fault:
    .asciz "EL1 fast_fault"
str_kernel_vm_fault:
    .asciz "EL1 vm_fault"
str_user_esr:
    .asciz "EL0 sync ESR"
str_user_pc:
    .asciz "EL0 sync PC"
str_user_svc:
    .asciz "EL0 SVC x16"
str_user_far:
    .asciz "EL0 sync FAR"
str_user_bootstrap:
    .asciz "thread-bootstrap checkpoint"
str_switch_task_active:
    .asciz "switch new_task active"
str_switch_thread_active:
    .asciz "switch current_thread active"
str_switch_proc_flags:
    .asciz "switch old_p_lflag"

str_apfs:
    .asciz "apfs"
str_mnt1:
    .asciz "/mnt1"
str_slash:
    .asciz "/"
str_preboot:
    .asciz "/private/preboot"

dev_disk1s1:
    .asciz "/dev/disk1s1"
dev_disk3s1:
    .asciz "/dev/disk3s1"
dev_disk2s1:
    .asciz "/dev/disk2s1"
dev_disk4s1:
    .asciz "/dev/disk4s1"
dev_disk1:
    .asciz "/dev/disk1"
dev_disk3:
    .asciz "/dev/disk3"
dev_disk2:
    .asciz "/dev/disk2"
dev_disk4:
    .asciz "/dev/disk4"

str_env1_mnt1:
    .asciz "DYLD_SHARED_CACHE_DIR=/mnt1/System/Library/Caches/com.apple.dyld"
str_env1_mnt1_end:
str_env2_mnt1:
    .asciz "DYLD_FALLBACK_LIBRARY_PATH=/mnt1/usr/lib"
str_env2_mnt1_end:

str_env1_preboot:
    .asciz "DYLD_SHARED_CACHE_DIR=/private/preboot/System/Library/Caches/com.apple.dyld"
str_env1_preboot_end:
str_env2_preboot:
    .asciz "DYLD_FALLBACK_LIBRARY_PATH=/private/preboot/usr/lib"
str_env2_preboot_end:

str_env1_union:
    .asciz "DYLD_SHARED_CACHE_DIR=/System/Library/Caches/com.apple.dyld"
str_env1_union_end:
str_env2_union:
    .asciz "DYLD_FALLBACK_LIBRARY_PATH=/usr/lib"
str_env2_union_end:

str_cache_preboot:
    .asciz "/private/preboot/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64"
str_cache_union:
    .asciz "/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64"
str_cache_mnt1:
    .asciz "/mnt1/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64"

msg_mount_start:
    .asciz "SystemOS Run 36: cache trace; mode=1"
msg_mnt1_ok:
    .asciz "SystemOS cache verified at /mnt1"
msg_preboot_ok:
    .asciz "SystemOS cache verified at /private/preboot"
msg_union_ok:
    .asciz "SystemOS cache verified at /"
msg_all_fail:
    .asciz "SystemOS mount failed; dyld env not injected"
msg_env_ok:
    .asciz "DYLD_SHARED_CACHE_DIR injected into PID 1"
msg_device_busy:
    .asciz "mount-stage device-vcount>=2 EBUSY"

"""

    p_asm = subprocess.run(['clang', '-target', 'aarch64-none-elf', '-c', '-x', 'assembler', '-', '-o', '/tmp/mount_hook.o'],
                           input=mount_asm.encode(), capture_output=True)
    assert p_asm.returncode == 0, f"Mount hook assembler error: {p_asm.stderr}"
    subprocess.run(['llvm-objcopy', '-O', 'binary', '/tmp/mount_hook.o', '/tmp/mount_hook.bin'], check=True)
    mount_hook_bytes = Path('/tmp/mount_hook.bin').read_bytes()

    MOUNT_CAVE_SIZE = 5712
    assert len(mount_hook_bytes) <= MOUNT_CAVE_SIZE, f"Mount hook size {len(mount_hook_bytes)} exceeds cave {MOUNT_CAVE_SIZE}"
    data[mount_cave_foff:mount_cave_foff+MOUNT_CAVE_SIZE] = mount_hook_bytes + bytes(MOUNT_CAVE_SIZE - len(mount_hook_bytes))
    print(f"  [OK] Injected SystemOS auto-mount and envp hook at 0x{mount_cave_va:x} (foff 0x{mount_cave_foff:x}, {len(mount_hook_bytes)} bytes)")

    object_symbols = subprocess.check_output(['llvm-nm', '--defined-only', '/tmp/mount_hook.o'], text=True)
    hook_labels = {
        fields[2]: int(fields[0], 16)
        for line in object_symbols.splitlines()
        if len(fields := line.split()) == 3
    }
    previous_trace_branches = {
        "coveredvp": "9c841794", "filesystem": "5d831794",
        "device_open": "47811794", "setmounting": "d2811794",
        "device_busy": "87811794",
    }
    run29_trace_branches = {
        "coveredvp": "dc841794", "filesystem": "9d831794",
        "device_open": "87811794", "setmounting": "12821794",
        "device_busy": "2c831794", "cloneproc": "3e180e94",
        "activate": "63180e94", "switch_task": "79180e94",
        "signature": "76180e94", "load_machfile": "eb2b0e94",
        "copyout_strings": "bb2a0e94",
    }
    run30_trace_branches = {
        "coveredvp": "e6841794", "filesystem": "a7831794",
        "device_open": "91811794", "setmounting": "1c821794",
        "device_busy": "36831794", "cloneproc": "48180e94",
        "activate": "6d180e94", "switch_task": "83180e94",
        "signature": "80180e94", "load_machfile": "f52b0e94",
        "copyout_strings": "c52a0e94",
        "trace_console_scroll": "5a030314", "trace_user_return": "c7bf1994",
        "trace_user_exception": "51cd0194",
    }
    run31_trace_branches = {
        "coveredvp": "e7841794", "filesystem": "a8831794",
        "device_open": "92811794", "setmounting": "1d821794",
        "device_busy": "ed821794", "cloneproc": "49180e94",
        "activate": "69180e94", "switch_task": "6d180e94",
        "signature": "75180e94", "load_machfile": "d72b0e94",
        "copyout_strings": "922a0e94",
        "trace_user_return": "84bf1994", "trace_user_exception": "1acd0194",
        "trace_user_bootstrap": "b8bf1994",
    }
    run32_trace_branches = {
        **run31_trace_branches,
        "trace_user_return": "55bf1994", "trace_user_exception": "ebcc0194",
        "trace_user_bootstrap": "89bf1994",
    }
    run33_trace_branches = {
        "coveredvp": "e8841794", "filesystem": "a9831794",
        "device_open": "93811794", "setmounting": "1e821794",
        "device_busy": "ee821794", "cloneproc": "4a180e94",
        "activate": "6a180e94", "switch_task": "6e180e94",
        "signature": "76180e94", "load_machfile": "d82b0e94",
        "copyout_strings": "932a0e94", "trace_user_return": "56bf1994",
        "trace_user_exception": "27cd0194", "trace_user_bootstrap": "c5bf1994",
        "trace_user_restore": "64bf1914",
    }
    run34_trace_branches = {
        "coveredvp": "e7841794", "filesystem": "a8831794",
        "device_open": "92811794", "setmounting": "1d821794",
        "device_busy": "ed821794", "cloneproc": "49180e94",
        "activate": "69180e94", "switch_task": "6d180e94",
        "signature": "75180e94", "load_machfile": "d72b0e94",
        "copyout_strings": "922a0e94", "trace_user_return": "55bf1994",
        "trace_user_exception": "23cd0194", "trace_user_bootstrap": "c1bf1994",
        "trace_user_restore": "63bf1914", "trace_kernel_fast_fault": "1fcc0194",
        "trace_kernel_vm_fault": "16cc0194",
    }
    for label, call_va, function, original in [*trace_calls, ("device_busy", 0xfffffff00748e9f0, None, "1c028052")]:
        target_va = mount_cave_va + hook_labels[f"trace_{label}"]
        delta = target_va - call_va
        assert delta % 4 == 0 and -(1 << 27) <= delta < (1 << 27)
        branch = struct.pack("<I", 0x94000000 | ((delta >> 2) & 0x03ffffff))
        patch_foff(text_off + call_va - text_vm,
                   [bytes.fromhex(original), bytes.fromhex(previous_trace_branches[label]),
                    bytes.fromhex(run29_trace_branches[label]), bytes.fromhex(run30_trace_branches[label]),
                    bytes.fromhex(run31_trace_branches[label]), bytes.fromhex(run32_trace_branches[label]),
                    bytes.fromhex(run33_trace_branches[label]), bytes.fromhex(run34_trace_branches[label]), branch],
                   branch, f"mount-stage trace {label}")

    for label, call_va, function, original, result_kind in exec_trace_calls:
        target_va = mount_cave_va + hook_labels[f"trace_exec_{label}"]
        delta = target_va - call_va
        assert delta % 4 == 0 and -(1 << 27) <= delta < (1 << 27)
        branch = struct.pack("<I", 0x94000000 | ((delta >> 2) & 0x03ffffff))
        patch_foff(text_off + call_va - text_vm,
                   [bytes.fromhex(original), bytes.fromhex(run29_trace_branches[label]),
                    bytes.fromhex(run30_trace_branches[label]), bytes.fromhex(run31_trace_branches[label]),
                    bytes.fromhex(run32_trace_branches[label]), bytes.fromhex(run33_trace_branches[label]),
                    bytes.fromhex(run34_trace_branches[label]), branch], branch,
                   f"exec-stage trace {label}")

    for call_va, label, original, link in (
        (0xfffffff0073ff8ac, "trace_user_return", "81d1fa97", True),
        (0xfffffff0079fc2dc, "trace_user_exception", "0c23e897", True),
        (0xfffffff0073ff834, "trace_user_bootstrap", "a68cfb97", True),
        (0xfffffff0073ff8f4, "trace_user_restore", "03000014", False),
    ):
        target_va = mount_cave_va + hook_labels[label]
        delta = target_va - call_va
        assert delta % 4 == 0 and -(1 << 27) <= delta < (1 << 27)
        branch = struct.pack("<I", (0x94000000 if link else 0x14000000) | ((delta >> 2) & 0x03ffffff))
        accepted = [bytes.fromhex(original), branch]
        if label in run30_trace_branches:
            accepted.append(bytes.fromhex(run30_trace_branches[label]))
        if label in run31_trace_branches:
            accepted.append(bytes.fromhex(run31_trace_branches[label]))
        if label in run32_trace_branches:
            accepted.append(bytes.fromhex(run32_trace_branches[label]))
        if label in run33_trace_branches:
            accepted.append(bytes.fromhex(run33_trace_branches[label]))
        if label in run34_trace_branches:
            accepted.append(bytes.fromhex(run34_trace_branches[label]))
        patch_foff(text_off + call_va - text_vm, accepted, branch, label)

    for address, label, original in (
        (0xfffffff0079fc800, "trace_kernel_fast_fault", "4fb2e797"),
        (0xfffffff0079fc830, "trace_kernel_vm_fault", "9f2de597"),
    ):
        patch_foff(text_off + address - text_vm, [bytes.fromhex(original), bytes.fromhex(run34_trace_branches[label])],
                   bytes.fromhex(original), f"retire PAN result trace {label}")

    cache_definitions = {
        "cache_state": trace_state_va,
        "cache_copyinstr": copyinstr_fn,
        "cache_proc_pid": symbols["_proc_pid"],
        "cache_stage": stage_fn,
        "cache_unix_syscall": symbols["_unix_syscall"],
        "cache_panic_original": 0xfffffff0076f1410,
    }
    cache_asm = "\n".join(f".set {name}, {value:#x}" for name, value in cache_definitions.items()) + "\n"
    cache_asm += Path(__file__).with_name("fairlady-cache-trace.S").read_text()
    subprocess.run(['clang', '-target', 'aarch64-none-elf', '-c', '-x', 'assembler', '-', '-o', '/tmp/cache_hook.o'],
                   input=cache_asm.encode(), check=True)
    subprocess.run(['llvm-objcopy', '-O', 'binary', '/tmp/cache_hook.o', '/tmp/cache_hook.bin'], check=True)
    cache_bytes = Path('/tmp/cache_hook.bin').read_bytes()
    assert len(cache_bytes) <= vec_foff - old_cave_foff == 1624
    data[old_cave_foff:old_cave_foff + len(cache_bytes)] = cache_bytes
    print(f"  [OK] Cache syscall trace in bounded pre-vector padding: {len(cache_bytes)} / 1624 bytes")
    cache_symbols = subprocess.check_output(['llvm-nm', '--defined-only', '/tmp/cache_hook.o'], text=True)
    cache_labels = {
        fields[2]: int(fields[0], 16)
        for line in cache_symbols.splitlines()
        if len(fields := line.split()) == 3
    }
    for address, label, original in (
        (0xfffffff0079fc5f0, "trace_cache_syscall", "b2eff897"),
        (0xfffffff007a22cd4, "trace_cache_panic", "cf39f397"),
    ):
        delta = old_cave_va + cache_labels[label] - address
        assert delta % 4 == 0 and -(1 << 27) <= delta < (1 << 27)
        branch = struct.pack("<I", 0x94000000 | ((delta >> 2) & 0x03ffffff))
        patch_foff(text_off + address - text_vm, [bytes.fromhex(original), branch], branch, label)

    patch_foff(text_off + stage_fn - text_vm,
               [bytes.fromhex("f657bda9"), bytes.fromhex("29020314")],
               bytes.fromhex("f657bda9"), "restore native boot_progress_stage entry")
    patch_foff(text_off + 0xfffffff0079ae980 - text_vm,
               [bytes.fromhex("8d008052"), bytes.fromhex("5a030314"), bytes.fromhex("11030314")],
               bytes.fromhex("8d008052"), "restore native console wrap instruction")

    # Hook the execve call site in load_init_program_at_path
    diff = (mount_cave_va - (execve_site_va + 12)) >> 2
    bl_insn = struct.pack("<I", 0x94000000 | (diff & 0x03ffffff))
    new_call_bytes = bytes.fromhex("e20315aae1e30091e00313aa") + bl_insn
    old_call_bytes_orig = bytes.fromhex("ffff04a9e1e30091e00313aafbfdff97")
    old_call_bytes_buggy = bytes.fromhex("e20315aae10e0091e00313aa") + bl_insn
    old_call_bytes_prev = bytes.fromhex("e20315aae1e30091e00313aaa750f497")
    patch_foff(execve_site_foff, [old_call_bytes_orig, old_call_bytes_buggy, old_call_bytes_prev, new_call_bytes], new_call_bytes, "load_init_program hook SystemOS mount & envp injection")
    path.write_bytes(data)
    print(f"\nAll patches successfully applied to {macho_path}!")

if __name__ == "__main__":
    target = sys.argv[1] if len(sys.argv) > 1 else "/home/osilvfe/Documents/dev/UEFI/UniXNU-fairlady/out/fairlady/kernel/kernel.prelinked.macho"
    apply_patches(target)
