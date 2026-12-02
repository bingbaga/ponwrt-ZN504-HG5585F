#!/usr/bin/env python3
"""Validate and collect the CT image using its actual installed APK database."""
import hashlib
import json
from pathlib import Path
import shutil
import sys

REQUIRED = ('uhttpd', 'uhttpd-mod-ubus', 'uhttpd-mod-ucode', 'luci-mod-status',
            'luci-mod-network', 'luci-mod-system', 'kmod-phy-maxlinear')

def read_installed(path):
    packages = {}
    for record in Path(path).read_text().strip().split('\n\n'):
        fields = dict(line.split(':', 1) for line in record.splitlines() if ':' in line)
        if 'P' not in fields or 'V' not in fields or fields['P'] in packages:
            raise ValueError('invalid or duplicate installed package record')
        packages[fields['P']] = fields['V']
    return packages

def collect(root, output, lab=False):
    root, output = Path(root).resolve(), Path(output).resolve()
    target = root / 'bin/targets/airoha/an7581'
    metadata = json.loads((target / 'profiles.json').read_text())
    if set(metadata['profiles']) != {'fiberhome_hg5585f-ct'}:
        raise ValueError('expected exactly the HG5585F CT profile')
    profile = metadata['profiles']['fiberhome_hg5585f-ct']
    image, = profile['images']
    if image['type'] != 'sysupgrade':
        raise ValueError('expected settings-preserving sysupgrade image')
    name = image['name']
    image_path = target / name
    digest = hashlib.sha256(image_path.read_bytes()).hexdigest()
    expected = dict((line.split()[1].lstrip('*'), line.split()[0])
                    for line in (target / 'sha256sums').read_text().splitlines())
    if expected.get(name) != digest or image.get('sha256') != digest:
        raise ValueError('image checksum differs from build metadata')
    rootfs_id = hashlib.md5((' '.join(sorted(set(profile['device_packages'])))+'\n').encode()).hexdigest()[:8]
    device_root, = root.glob('build_dir/*/linux-airoha_an7581/target-dir-' + rootfs_id)
    packages = read_installed(device_root / 'lib/apk/db/installed')
    kernel = metadata['linux_kernel']
    kernel_version = f"{kernel['version']}~{kernel['vermagic']}-r{kernel['release']}"
    if packages.get('kernel') != kernel_version:
        raise ValueError('device rootfs has a different kernel ABI')
    required = REQUIRED + (('kmod-vxlan', 'vxlan', 'ip-full') if lab else ())
    for package in required:
        if package not in packages:
            raise ValueError(f'missing installed package: {package}')
    if any(p == 'honk' or p == 'luci-app-honk' or p.startswith('luci-i18n-honk') for p in packages):
        raise ValueError('Honk is outside the CT build scope')
    files = ['usr/sbin/uhttpd', 'www/index.html', 'etc/modules.d/18-phy-maxlinear',
             f"lib/modules/{kernel['version']}/mxl-gpy.ko"]
    if lab:
        files += [f"lib/modules/{kernel['version']}/vxlan.ko", 'lib/netifd/proto/vxlan.sh']
    for path in files:
        if not (device_root / path).is_file():
            raise ValueError(f'missing device rootfs file: {path}')
    output.mkdir(parents=True, exist_ok=True)
    manifest = name.removesuffix('-squashfs-sysupgrade.itb') + '.manifest'
    (output / manifest).write_text(''.join(f'{p} - {v}\n' for p, v in sorted(packages.items())))
    shutil.copyfile(image_path, output / name)
    checksums = {p: hashlib.sha256((output / p).read_bytes()).hexdigest() for p in (name, manifest)}
    (output / 'SHA256SUMS').write_text(''.join(f'{sha}  {p}\n' for p, sha in checksums.items()))
    result = dict(device_root=str(device_root), kernel=kernel_version, rootfs_id=rootfs_id,
                  package_count=len(packages), required_files=files, firmware=name, sha256=digest,
                  inventory_source='device rootfs lib/apk/db/installed')
    (output / 'device-verification.json').write_text(json.dumps(result, indent=2)+'\n')
    print(json.dumps(result, indent=2))

if __name__ == '__main__':
    collect(sys.argv[1], sys.argv[2], '--lab' in sys.argv[3:])
