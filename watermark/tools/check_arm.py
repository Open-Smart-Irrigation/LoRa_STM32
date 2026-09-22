#!/usr/bin/env python3
"""Compile changed translation units for Cortex-M0+. This is NOT a firmware link."""
import argparse
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('checkout', type=Path)
p.add_argument('--cc', default='arm-none-eabi-gcc')
p.add_argument('--out', type=Path, required=True)
a = p.parse_args()
project = next(a.checkout.resolve().rglob('Lora.uvprojx'))
xml = ET.parse(project).getroot()
control = xml.find('.//Cads/VariousControls')
includes = [str((project.parent / x.replace('\\','/')).resolve())
            for x in control.findtext('IncludePath').split(';')]
defines = [x.strip() for x in control.findtext('Define').split(',')]
assert 'USE_WATERMARK' in defines, 'Run integrate.py first'
a.out.mkdir(parents=True, exist_ok=True)
subprocess.run([a.cc, '--version'], check=True)
APP_SOURCES = ['wm_core.c', 'wm_stm32.c', 'wm_temp.c', 'main.c', 'bsp.c',
               'stm32l0xx_hw.c', 'vcom.c', 'debug.c']
EXTRA_SOURCES = ['STM32CubeExpansion_LRWAN/Drivers/BSP/Components/ds18b20/ds18b20.c',
                 'STM32CubeExpansion_LRWAN/Drivers/BSP/Components/iwdg/iwdg.c']
sources = ([project.parent.parent.parent / 'src' / name for name in APP_SOURCES]
           + [a.checkout.resolve() / name for name in EXTRA_SOURCES])
for source in sources:
    name = source.name
    command = [a.cc,'-c','-std=gnu99','-mcpu=cortex-m0plus','-mthumb','-Os',
               '-ffunction-sections','-fdata-sections','-fno-common',
               '-Wall','-Wextra','-Wno-unused-parameter','-Wno-unused-variable',
               '-Wno-sign-compare','-Wno-unused-function','-Wno-unused-but-set-variable',
               '-Wno-format','-Wno-int-conversion','-Wno-incompatible-pointer-types']
    if name.startswith('wm_'): command += ['-Werror']
    command += ['-D'+d for d in defines] + ['-I'+i for i in includes]
    command += [str(source),'-o',str(a.out / (name + '.o'))]
    subprocess.run(command, check=True)
    print('ARM compile OK:', name)
print('PASS: %d target translation units. No linked or hardware-tested image produced.' % len(sources))
