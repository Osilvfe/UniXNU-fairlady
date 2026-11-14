import ast
import hashlib
import json
from pathlib import Path
import re


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent


def main(output=None):
    output = output or DEVICE / 'out/current/run159/build/fairlady/gpu/GpuRegisterProfile.h'
    register_source = (PATCHES / 'reference/gen8_reg.h').read_text()
    common = (PATCHES / 'reference/adreno_gen8.c').read_text()
    cores = (PATCHES / 'reference/adreno-gpulist.h').read_text()
    joined = (register_source + '\n' + common).replace('\\\n', '')
    macros = dict(re.findall(r'^#define\s+([A-Z_0-9]+)\s+([^\n]+)', joined, re.M))
    names = {'PIPE_NONE': 0, 'PIPE_BR': 1, 'PIPE_BV': 2, 'PIPE_LPAC': 3,
             'PIPE_AQE0': 4, 'PIPE_AQE1': 5, 'PIPE_DDE_BR': 6, 'PIPE_DDE_BV': 7}

    def evaluate(expression):
        expression = re.sub(r'\b(0x[0-9a-fA-F]+|\d+)[uUlL]+\b', r'\1', expression.strip())
        def visit(node):
            if isinstance(node, ast.Constant) and type(node.value) is int:
                return node.value
            if isinstance(node, ast.Name):
                if node.id not in names:
                    names[node.id] = evaluate(macros[node.id])
                return names[node.id]
            if isinstance(node, ast.Call) and isinstance(node.func, ast.Name) and node.func.id == 'BIT' and len(node.args) == 1:
                return 1 << visit(node.args[0])
            if isinstance(node, ast.BinOp):
                first, second = visit(node.left), visit(node.right)
                if isinstance(node.op, ast.BitOr): return first | second
                if isinstance(node.op, ast.Add): return first + second
                if isinstance(node.op, ast.Sub): return first - second
                if isinstance(node.op, ast.LShift): return first << second
            raise ValueError(ast.dump(node))
        return visit(ast.parse(expression, mode='eval').body)

    def rows(text, marker):
        body = text.split(marker + '[] = {', 1)[1].split('\n};', 1)[0]
        body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
        return [row.split(',') for row in re.findall(r'\{([^{}]+)\}', body) if row.strip() != '0']

    writes = []
    def emit(name, value, pipe=0):
        register = evaluate(name)
        assert 0 <= register <= 0x27fff and 0 <= value <= 0xffffffff
        writes.append((register, value, pipe))

    emit('GEN8_RBBM_PERFCTR_GPU_BUSY_MASKED', 0xffffffff)
    for name in ('GEN8_UCHE_CCHE_GC_GMEM_RANGE_MIN', 'GEN8_SP_HLSQ_GC_GMEM_RANGE_MIN'):
        emit(name + '_LO', 64 * 1024**2); emit(name + '_HI', 0)
    for name in ('GEN8_UCHE_TRAP_BASE', 'GEN8_UCHE_WRITE_THRU_BASE',
                 'GEN8_UCHE_CCHE_TRAP_BASE', 'GEN8_UCHE_CCHE_WRITE_THRU_BASE'):
        emit(name + '_LO', 0xfffff000); emit(name + '_HI', 0x1ffff)
    emit('GEN8_GMUCX_POWER_COUNTER_SELECT_XOCLK_1', 4)
    for pipe in (2, 1): emit('GEN8_GRAS_NC_MODE_CNTL', 3 << 5, pipe)
    emit('GEN8_RB_CCU_NC_MODE_CNTL', 0x46, 1)
    emit('GEN8_RB_CMP_NC_MODE_CNTL', 0x28040, 1)
    emit('GEN8_SP_NC_MODE_CNTL', 0x26)
    emit('GEN8_TPL1_NC_MODE_CNTL', 6)
    for name, value in rows(common, 'gen8_0_0_bicubic_regs'):
        emit(name.strip(), evaluate(value))
    emit('GEN8_UCHE_CLIENT_PF', 0x81)
    noncontext = rows(cores, 'gen8_2_0_nonctxt_regs')
    for pipe in (0, 1, 2, 4, 5, 6, 7):
        for name, value, pipelines in noncontext:
            if name.strip() != 'GEN8_RB_GC_GMEM_PROTECT' and evaluate(pipelines) & (1 << pipe):
                emit(name.strip(), evaluate(value), pipe)
    emit('GEN8_RBBM_INTERFACE_HANG_INT_CNTL', 0x40cfffff)
    emit('GEN8_RBBM_SLICE_INTERFACE_HANG_INT_CNTL', 1 << 30)
    emit('GEN8_GMUAO_GPU_CX_BUSY_MASK', 0xff000000)
    emit('GEN8_GMUCX_POWER_COUNTER_SELECT_XOCLK_0', 0x20)
    emit('GEN8_GMUCX_POWER_COUNTER_ENABLE', 1)
    for pipe in (1, 2): emit('GEN8_CP_PROTECT_CNTL_PIPE', 0xffff000b, pipe)
    protected = rows(cores, 'gen8_2_0_protected_regs')
    protection = {}
    for name, first, last, noaccess in protected:
        first, last, noaccess = evaluate(first), evaluate(last), evaluate(noaccess)
        assert last >= first and last - first <= 0x1fff
        last_protect = first | ((last - first) << 18) | (noaccess << 31)
        protection[evaluate(name.strip())] = last_protect
    protect_base = evaluate('GEN8_CP_PROTECT_REG_GLOBAL')
    assert len(protection) == 54 and max(protection) == protect_base + 63
    for slot in range(64): emit('GEN8_CP_PROTECT_REG_GLOBAL + %d' % slot, protection.get(protect_base + slot, 0))
    for pipe in (1, 2): emit('GEN8_CP_PROTECT_REG_PIPE + 15', last_protect, pipe)
    for pipe in (1, 2, 4, 5, 6, 7):
        emit('GEN8_CP_APRIV_CNTL_PIPE', 0x6f if pipe == 1 else 0xf, pipe)
        emit('GEN8_CP_INTERRUPT_STATUS_MASK_PIPE', evaluate('CP_SW_FAULT_STATUS_MASK_PIPE'), pipe)
        emit('GEN8_CP_HW_FAULT_STATUS_MASK_PIPE', evaluate('CP_HW_FAULT_STATUS_MASK_PIPE'), pipe)
    emit('GEN8_CP_INTERRUPT_STATUS_MASK_GLOBAL', evaluate('CP_INTERRUPT_STATUS_MASK_GLOBAL'))
    emit('GEN8_RBBM_INT_0_MASK', 0)
    emit('GEN8_RBBM_SECVID_TSB_CNTL', 0)
    emit('GEN8_RBBM_SECVID_TSB_TRUSTED_BASE_LO', 0xf0000000)
    emit('GEN8_RBBM_SECVID_TSB_TRUSTED_BASE_HI', 0)
    emit('GEN8_RBBM_SECVID_TSB_TRUSTED_SIZE', 0x10000000)
    assert evaluate('GEN8_CP_APERTURE_CNTL_HOST') == 0x81c
    header = '#pragma once\nstruct FairladyGpuRegisterWrite { unsigned word, value, pipe; };\n'
    header += 'static const FairladyGpuRegisterWrite fairladyGpuRegisters[] = {\n'
    header += ''.join('    {0x%x, 0x%x, %d},\n' % values for values in writes) + '};\n'
    header += 'static constexpr unsigned fairladyGpuGmemProtect = 0x%x;\n' % evaluate('GEN8_RB_GC_GMEM_PROTECT')
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(header)
    report = dict(profile='Gen8.2.1, low32, three slices, HBB16, UBWC6, MAL32; AQE0 ucode enabled, AQE0/1 pipe masks configured; LPAC/AQE1 ucode/preemption/LLCC/HWCG disabled',
                  noncontext_rows=len(noncontext), protection_spans=len(protected), writes=len(writes),
                  protection_slots_initialized=64, unused_protection_slots_cleared=64 - len(protection),
                  source_revision='d447f713d6403f707a2910383495f4ada98cfa4d',
                  gpu_shared_service_va_base='0x80000000', gpu_bootstrap_va_base='0x100000', gpu_data_va_outside_secure_window=True,
                  native32_secure_window=['0xf0000000', '0x100000000'],
                  gmem_protect_deferred_until_authenticated_unsecure=True,
                  gpu_irq_delivery_enabled=False, gpu_fault_status_still_polled=True,
                  sources_sha256={name: hashlib.sha256((PATCHES / 'reference' / name).read_bytes()).hexdigest()
                                  for name in ('gen8_reg.h', 'adreno_gen8.c', 'adreno-gpulist.h')},
                  generated_sha256=hashlib.sha256(header.encode()).hexdigest(), hardware_tested=False)
    target = DEVICE / 'out/current/run159/analysis/gpu-register-profile.json'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
