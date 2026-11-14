import argparse
import hashlib
import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--dtb', type=Path, default=DEVICE.parent / 'files/fairlady/fairlady.dtb')
    arguments = parser.parse_args()
    dtb = arguments.dtb.resolve()

    def value(node, property_name, numeric=False):
        raw = subprocess.check_output(['fdtget', '-t', 'x' if numeric else 's', str(dtb), node, property_name], text=True).strip()
        return [int(word, 16) for word in raw.split()] if numeric else raw

    def regions(node):
        cells = value(node, 'reg', True)
        names = value(node, 'reg-names').split()
        assert len(cells) == len(names) * 4
        return {name: dict(address=(cells[index * 4] << 32) | cells[index * 4 + 1],
                           bytes=(cells[index * 4 + 2] << 32) | cells[index * 4 + 3])
                for index, name in enumerate(names)}

    arbiter = '/soc/arbiter@c400000'
    bus = arbiter + '/spmi@c426000'
    pmic = bus + '/pmh0101@1'
    power = bus + '/pmk8850@0/pon_hlos@1300'
    gpio = pmic + '/pinctrl@8800'
    assert value('/soc/hbp@0', 'hbp,project') == 'fairlady'
    assert value(arbiter, 'compatible') == 'qcom,canoe-spmi-pmic-arb'
    windows = regions(arbiter)
    bus_windows = regions(bus)
    assert windows['core'] == dict(address=0x0c400000, bytes=0x3000)
    assert windows['chnl_map'] == dict(address=0x0c403000, bytes=0x8000)
    assert windows['obsrvr'] == dict(address=0x0c4c0000, bytes=0x400000)
    assert bus_windows['chnl_owner'] == dict(address=0x0c42a000, bytes=0x8000)
    assert value(arbiter, 'qcom,ee', True) == [0]
    assert value(power + '/pwrkey', 'interrupts', True) == [0, 0x13, 7, 3]
    assert value(power + '/pwrkey', 'linux,code', True) == [116]
    assert value(power + '/resin', 'interrupts', True) == [0, 0x13, 6, 3]
    assert value(power + '/resin', 'linux,code', True) == [115]
    pins = value('/soc/gpio_keys/vol_down', 'gpios', True)
    assert pins == [value(gpio, 'phandle', True)[0], 6, 1]
    assert value(pmic, 'reg', True) == [1, 0] and value(gpio, 'reg', True) == [0x8800]
    assert value('/soc/gpio_keys/vol_down', 'linux,code', True) == [114]
    touch_bus = value('/aliases', 'spi19')
    assert value('/soc/synaptics@0', 'device,chip_name') == 'synaptics-s3910'
    assert value(touch_bus, 'reg', True) == [0x1a80000, 0x4000]
    assert value('/soc/synaptics@0', 'device,attached_bus', True) == value(touch_bus + '/hbp_spi@0', 'phandle', True)
    assert value('/soc/synaptics@0', 'irq-gpio', True)[1:] == [158, 0x2008]
    assert value('/soc/pinctrl@f000000/pmx_ts_reset_active/ts_reset_active/mux', 'pins') == 'gpio159'
    assert value(touch_bus + '/hbp_spi@0', 'spi-max-frequency', True) == [19000000]
    report = dict(board='fairlady', dtb_path=str(dtb), dtb_sha256=hashlib.sha256(dtb.read_bytes()).hexdigest(),
        hardware_facts_qualified=True, spmi_windows=windows, bus0_windows=bus_windows,
        pon_ppid='0x013', gpio6_ppid='0x18d', execution_environment=0,
        key_masks=dict(power=2, volume_up=4, volume_down=8), pmic_configuration_writes=False,
        touch=dict(chip='synaptics-s3910', bus=touch_bus, se_address='0x1a80000',
                   attn_gpio=158, reset_gpio=159, enabled_in_run107=False),
        phone_operated=False, hardware_tested=False)
    output = DEVICE / 'out/current/run107/analysis/board-facts.json'
    output.write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: actual fairlady DTB, v8 MMIO, PMIC/key wiring and S3910 SPI19 identity')


if __name__ == '__main__':
    main()
