from pathlib import Path
import sys
import uuid


DEVICE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(DEVICE / 'scripts'))
from fairlady_layout import load_json, relocate, resolve_path

OUTPUT = resolve_path('out/run92-build/fairlady')
ANALYSIS = resolve_path('out/run92-analysis')
BASE = resolve_path('out/run69-build/fairlady/tree')
ROOT_IMAGE = resolve_path(DEVICE.parent / 'out/dual_sys/21H461/unixnu-root-21H461.img')
BOOT_IMAGE = resolve_path(DEVICE.parent / 'UniXNU-fairlady-run92-21H461-boot.img')
FIRMWARE_BASE = resolve_path(DEVICE.parent / 'UniXNU-fairlady-run36-boot.img')
ROOT_SHA256 = 'fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093'
OS_UUID = '04769D26-2CA0-4825-B443-E2E5F88300F2'
SYSTEM_UUID = '8846FE78-2910-4297-AF97-D59BB6F8FC16'
DATA_UUID = str(uuid.uuid5(uuid.NAMESPACE_DNS, 'org.unixnu.fairlady.21H461.run92.Data')).upper()
CONTAINER_UUID = str(uuid.uuid5(uuid.NAMESPACE_DNS, 'org.unixnu.fairlady.21H461.run92.Container')).upper()
TRUST = resolve_path('out/run91-analysis/21H461-original-system.bundle')
TRUST_SHA256 = '7416ca4f8377146626bb284e2133c76bee6cb4e3ee0af5d648b186235a7323a7'
