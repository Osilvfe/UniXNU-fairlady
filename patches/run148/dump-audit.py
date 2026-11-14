from collections import Counter
import hashlib
import json
import math
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
CAPTURE = DEVICE / 'out/crash/run143-20261104-1857/recovered'
ANALYSIS = DEVICE / 'out/current/run148/analysis'
MANIFEST_SHA256 = '15e451a9174dae021854269205e26a7c73c330227562f64aa9c57c09aef991d7'


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def main():
    manifest_raw = (CAPTURE / 'downloaded.json').read_bytes()
    assert digest(manifest_raw) == MANIFEST_SHA256
    manifest = json.loads(manifest_raw)
    regions = json.loads((CAPTURE / 'regions.json').read_text())
    assert len(manifest) == len(regions) == 67
    assert [{key: value for key, value in entry.items() if key != 'sha256'}
            for entry in manifest] == regions
    assert len({entry['name'] for entry in manifest}) == len(manifest)
    selected = {'md_TZ_DIAG.BIN', 'md_TZ_OCIMEM.BIN', 'md_TZ_DDR.BIN',
                'md_HYP_DIAG.BIN', 'md_MDMP_LOG.BIN', 'md_UEFI_LOG.BIN',
                'md_CPUCP_RASLOG.BIN', 'md_CPUCP_LOGBUF.BIN'}
    metadata = []
    total = 0
    for entry in manifest:
        name = entry['name']
        assert Path(name).name == name and name not in ('.', '..')
        path = CAPTURE / name
        assert path.is_file() and not path.is_symlink()
        raw = path.read_bytes()
        assert len(raw) == entry['bytes'] and digest(raw) == entry['sha256'], name
        total += len(raw)
        if name in selected:
            entropy = -sum((count / len(raw)) * math.log2(count / len(raw))
                           for count in Counter(raw).values())
            metadata.append(dict(name=name, bytes=len(raw), sha256=digest(raw),
                                 entropy_bits_per_byte=round(entropy, 4),
                                 zero_bytes=raw.count(0)))
    assert total == 16034188
    iv = (CAPTURE / 'md_encr_iv.BIN').read_bytes()
    mac = (CAPTURE / 'md_encr_mac.BIN').read_bytes()
    assert len(iv) == 267 * 16 and len(mac) == 267 * 32
    iv_slots = {index for index in range(267) if any(iv[index * 16:(index + 1) * 16])}
    mac_slots = {index for index in range(267) if any(mac[index * 32:(index + 1) * 32])}
    assert iv_slots == mac_slots and len(iv_slots) == 30
    assert (CAPTURE / 'md_TZ_AES_KEY.BIN').stat().st_size == 256
    events = json.loads((CAPTURE / 'capture-events.json').read_text())
    saved = next(index for index, event in enumerate(events) if event['event'] == 'all-regions-saved')
    reset = next(index for index, event in enumerate(events) if event['event'] == 'final-reset-response')
    assert saved < reset and events[reset]['command'] == 8
    integrity = json.loads((CAPTURE.parent / 'integrity-validation.json').read_text())
    assert integrity['downloaded_manifest_sha256'] == MANIFEST_SHA256
    assert integrity['all_region_files_fsynced'] and integrity['all_sha256_verified']
    assert any(entry['name'] == 'md_TZ_DIAG.BIN' and entry['entropy_bits_per_byte'] > 7.9
               for entry in metadata)
    report = dict(capture_directory=str(CAPTURE.relative_to(DEVICE)),
                  manifest_sha256=MANIFEST_SHA256, region_count=len(manifest), total_bytes=total,
                  all_files_reopened_and_hashes_verified=True,
                  capture_report_records_fsync_before_reset=True,
                  reset_after_all_regions_saved=True,
                  encryption_indicated_by_wrappers_and_entropy=True,
                  matching_nonzero_iv_and_mac_slots=len(iv_slots),
                  diagnostic_metadata=metadata, decryption_performed=False,
                  plaintext_ap_crash_pc_obtained=False, crash_root_cause_proven=False,
                  kernel_format='XNU Mach-O, not Linux vmlinux',
                  raw_dump_or_key_bytes_in_report=False, phone_operated=False)
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    (ANALYSIS / 'run143-dump-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
