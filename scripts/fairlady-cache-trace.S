.text
.align 2
.globl trace_cache_syscall
.globl trace_cache_panic

trace_cache_syscall:
    sub sp, sp, #272
    stp x0, x1, [sp]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x19, x20, [sp, #64]
    stp x21, x22, [sp, #80]
    stp x23, x24, [sp, #96]
    stp x29, x30, [sp, #112]
    add x29, sp, #112
    mov x19, x0
    mov x20, xzr
    mov x23, xzr
    ldr x8, =cache_state
    ldr w8, [x8]
    cbz w8, cache_call_original
    cbz x2, cache_call_original
    mov x0, x2
    ldr x16, =cache_proc_pid
    blr x16
    cmp w0, #1
    b.ne cache_call_original
    ldr x8, =cache_state
    ldr w9, [x8, #16]
    cbnz w9, cache_dispatch
    mov w9, #-1
    str w9, [x8, #32]
cache_dispatch:
    ldr w21, [x19, #0x88]
    cmp w21, #6
    b.eq cache_close
    cmp w21, #399
    b.eq cache_close
    cmp w21, #5
    b.eq cache_open_path
    cmp w21, #398
    b.eq cache_open_path
    cmp w21, #463
    b.eq cache_openat_path
    cmp w21, #218
    b.eq cache_openat_path
    cmp w21, #92
    b.eq cache_signature
    cmp w21, #339
    b.eq cache_fstat
    cmp w21, #153
    b.eq cache_pread
    cmp w21, #197
    b.eq cache_mmap
    cmp w21, #294
    b.eq cache_check
    cmp w21, #536
    b.ne cache_call_original
    adr x20, cache_map_label
    b cache_call_original
cache_check:
    adr x20, cache_check_label
    b cache_call_original
cache_signature:
    ldr w8, [x19, #0x10]
    cmp w8, #97
    b.ne cache_call_original
    adr x20, cache_signature_label
    b cache_call_original
cache_close:
    ldr w9, [x19, #8]
    ldr x8, =cache_state
    ldr w10, [x8, #32]
    cmp w9, w10
    b.ne cache_call_original
    mov w9, #-1
    str w9, [x8, #32]
    b cache_call_original
cache_fstat:
    adr x24, cache_fstat_label
    b cache_match_fd
cache_pread:
    adr x24, cache_pread_label
cache_match_fd:
    ldr w9, [x19, #8]
    b cache_match_descriptor
cache_mmap:
    adr x24, cache_mmap_label
    ldr w9, [x19, #0x28]
cache_match_descriptor:
    ldr x8, =cache_state
    ldr w8, [x8, #32]
    tbnz w8, #31, cache_call_original
    cmp w8, w9
    b.ne cache_call_original
    mov x20, x24
    b cache_call_original
cache_open_path:
    ldr x0, [x19, #8]
    b cache_copy_path
cache_openat_path:
    ldr x0, [x19, #0x10]
cache_copy_path:
    add x1, sp, #128
    mov x2, #128
    add x3, sp, #256
    str xzr, [x3]
    ldr x16, =cache_copyinstr
    blr x16
    cbnz w0, cache_call_original
    add x9, sp, #128
cache_find_name:
    ldrb w8, [x9], #1
    cbz w8, cache_call_original
    cmp w8, #100
    b.ne cache_find_name
    ldrb w8, [x9]
    cmp w8, #121
    b.ne cache_find_name
    ldrb w8, [x9, #1]
    cmp w8, #108
    b.ne cache_find_name
    ldrb w8, [x9, #2]
    cmp w8, #100
    b.ne cache_find_name
    add x23, sp, #128
    adr x20, cache_open_label
    cmp w21, #5
    b.eq cache_call_original
    cmp w21, #398
    b.eq cache_call_original
    adr x20, cache_openat_label
cache_call_original:
    ldp x0, x1, [sp]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldr x16, =cache_unix_syscall
    blr x16
    mov x22, x0
    cbz x20, cache_syscall_done
    mov x0, x20
    mov x1, x23
    ldr x2, [x19, #8]
    ldr w3, [x19, #0x110]
    ubfx w3, w3, #29, #1
    cbz x23, cache_append
    cbnz w3, cache_append
    ldr x8, =cache_state
    str w2, [x8, #32]
cache_append:
    bl cache_record
cache_syscall_done:
    mov x0, x22
    ldp x19, x20, [sp, #64]
    ldp x21, x22, [sp, #80]
    ldp x23, x24, [sp, #96]
    ldp x29, x30, [sp, #112]
    add sp, sp, #272
    ret

cache_record:
    sub sp, sp, #64
    stp x19, x20, [sp]
    stp x21, x22, [sp, #16]
    stp x23, x24, [sp, #32]
    stp x29, x30, [sp, #48]
    add x29, sp, #48
    mov x19, x0
    mov x20, x1
    mov x21, x2
    mov w22, w3
    ldr x8, =cache_state + 16
cache_reserve:
    ldxr w9, [x8]
    cmp w9, #128
    b.hs cache_record_full
    add w10, w9, #1
    stxr w11, w10, [x8]
    cbnz w11, cache_reserve
    and w9, w9, #7
    mov w10, #80
    ldr x23, =cache_state + 64
    madd x23, x9, x10, x23
    mov x0, x23
    mov x1, x19
    mov w2, #20
    bl cache_copy_text
    cbz x20, cache_record_result
    mov x1, x20
    mov w2, #32
    bl cache_copy_text
cache_record_result:
    adr x1, cache_result_label
    mov w2, #8
    bl cache_copy_text
    adr x8, cache_hex
    mov w9, #60
cache_result_hex:
    lsr x10, x21, x9
    and w10, w10, #15
    ldrb w10, [x8, x10]
    strb w10, [x0], #1
    subs w9, w9, #4
    b.ge cache_result_hex
    mov w8, #32
    strb w8, [x0], #1
    mov w8, #67
    strb w8, [x0], #1
    mov w8, #61
    strb w8, [x0], #1
    add w8, w22, #48
    strb w8, [x0], #1
    strb wzr, [x0]
    dmb ish
    mov x0, x23
    ldr x16, =cache_stage
    blr x16
    b cache_record_done
cache_record_full:
    clrex
cache_record_done:
    ldp x19, x20, [sp]
    ldp x21, x22, [sp, #16]
    ldp x23, x24, [sp, #32]
    ldp x29, x30, [sp, #48]
    add sp, sp, #64
    ret

cache_copy_text:
    cbz w2, cache_copy_done
    ldrb w8, [x1], #1
    cbz w8, cache_copy_done
    strb w8, [x0], #1
    sub w2, w2, #1
    b cache_copy_text
cache_copy_done:
    ret

trace_cache_panic:
    sub sp, sp, #96
    stp x0, x1, [sp]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x19, x20, [sp, #64]
    stp x29, x30, [sp, #80]
    add x29, sp, #80
    ldr x8, =cache_state
    ldr w9, [x8]
    cbz w9, cache_panic_empty
    ldr w20, [x8, #16]
    cbz w20, cache_panic_empty
    mov w9, #128
    cmp w20, w9
    csel w20, w20, w9, lo
    sub w19, w20, #8
    cmp w20, #8
    csel w19, w19, wzr, hi
cache_panic_replay:
    and w8, w19, #7
    mov w9, #80
    ldr x0, =cache_state + 64
    madd x0, x8, x9, x0
    ldrb w8, [x0]
    cbz w8, cache_panic_next
    ldr x16, =cache_stage
    blr x16
cache_panic_next:
    add w19, w19, #1
    cmp w19, w20
    b.lo cache_panic_replay
    b cache_panic_done
cache_panic_empty:
    adr x0, cache_empty_label
    ldr x16, =cache_stage
    blr x16
cache_panic_done:
    ldp x0, x1, [sp]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x19, x20, [sp, #64]
    ldp x29, x30, [sp, #80]
    add sp, sp, #96
    ldr x16, =cache_panic_original
    br x16

cache_open_label:
    .asciz "cache open "
cache_openat_label:
    .asciz "cache openat "
cache_signature_label:
    .asciz "cache signature"
cache_fstat_label:
    .asciz "cache fstat"
cache_pread_label:
    .asciz "cache pread"
cache_mmap_label:
    .asciz "cache mmap"
cache_check_label:
    .asciz "cache check"
cache_map_label:
    .asciz "cache map"
cache_result_label:
    .asciz " ret=0x"
cache_empty_label:
    .asciz "cache trace empty"
cache_hex:
    .ascii "0123456789abcdef"
