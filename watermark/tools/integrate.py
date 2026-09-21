#!/usr/bin/env python3
"""Apply the prototype to a clean, pinned Dragino checkout. Does not flash."""
import argparse
from pathlib import Path
import shutil
import subprocess

PIN = 'b87de798f7b224888cf01b03631ba40cd691e193'
APP = Path('STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)')
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('checkout', type=Path)
args = parser.parse_args()
root = args.checkout.resolve()
def git(*params):
    return subprocess.check_output(['git', '-C', str(root), *params], text=True).strip()
if git('rev-parse', 'HEAD') != PIN:
    raise SystemExit('Wrong revision. Expected ' + PIN)
if git('status', '--porcelain'):
    raise SystemExit('Checkout must be clean; use a fresh clone for this prototype.')

changes = {}
def edit(relative, old, new):
    p = root / APP / relative
    s = changes.get(p, p.read_bytes().decode('latin1'))
    if s.count(old) != 1:
        raise SystemExit('Expected exactly one integration anchor: ' + str(relative))
    changes[p] = s.replace(old, new)

for name in ['main.c', 'bsp.c', 'stm32l0xx_hw.c']:
    edit('src/' + name, '#include "hw.h"',
         '#include "hw.h"\n#ifdef USE_WATERMARK\n#include "wm_stm32.h"\n#endif')

edit('src/main.c', '\tBSP_sensor_Read( &sensor_data,message_flags );', '''#ifdef USE_WATERMARK
  {
    wm_result_t wm[WM_SENSOR_COUNT];
    HW_GetBatteryLevel();
    HW_WatermarkRead(wm);
    wm_pack(AppData.Buff, batteryLevel_mV, wm, WM_DEFAULT_TEMP_CENTI_C);
    AppData.Port = WM_PORT;
    AppData.BuffSize = WM_PAYLOAD_BYTES;
    payloadlens = WM_PAYLOAD_BYTES;
    message_flags = 0;
    IWDG_Refresh();
    LORA_send(&AppData, unconfirmed_uplink_change_to_confirmed_uplink_status
              ? LORAWAN_CONFIRMED_MSG : lora_config_reqack_get());
    return;
  }
#endif
\tBSP_sensor_Read( &sensor_data,message_flags );''')

edit('src/bsp.c', 'void  BSP_sensor_Init( void  )\n{', '''void  BSP_sensor_Init( void  )
{
#ifdef USE_WATERMARK
  pwr_control_IoInit();
  WM_InitPins();
  return;
#endif''')

# The stock AT+GETSENSORVALUE=0 path also calls this function directly.
# Keep it from reconfiguring pins through the unrelated stock sensor drivers.
edit('src/bsp.c', 'void BSP_sensor_Read( sensor_t *sensor_data, uint8_t message)\n{\t', '''void BSP_sensor_Read( sensor_t *sensor_data, uint8_t message)
{
#ifdef USE_WATERMARK
  {
    wm_result_t wm[WM_SENSOR_COUNT];
    unsigned i;
    memset(sensor_data, 0, sizeof(*sensor_data));
    HW_GetBatteryLevel();
    HW_WatermarkRead(wm);
    if (message) {
      PPRINTF("WATERMARK experimental; estimated soil temperature x100 C: %d\\r\\n",
              (int)WM_DEFAULT_TEMP_CENTI_C);
      for (i = 0; i < WM_SENSOR_COUNT; ++i)
        PPRINTF("WM%u flags=%u forward=%u,%u reverse=%u,%u\\r\\n",
          i + 1u, (unsigned)wm[i].flags,
          (unsigned)wm[i].early[0], (unsigned)wm[i].late[0],
          (unsigned)wm[i].early[1], (unsigned)wm[i].late[1]);
    }
    return;
  }
#endif''')

edit('src/stm32l0xx_hw.c', 'static bool AdcInitialized = false;', '''static bool AdcInitialized = false;
#ifdef USE_WATERMARK
void HW_WatermarkRead(wm_result_t result[WM_SENSOR_COUNT])
{
  WM_ReadADC(&hadc, result);
}
#endif''')

# Correct the existing uninitialised local used in MAC battery reporting.
edit('src/stm32l0xx_hw.c', 'else if (batteryLevelmV < VDD_MIN)',
     'else if (batteryLevel_mV < VDD_MIN)')
edit('src/stm32l0xx_hw.c', '(batteryLevelmV - VDD_MIN)*LORAWAN_MAX_BAT) /(VDD_BAT-VDD_MIN) ); ',
     '(batteryLevel_mV - VDD_MIN)*LORAWAN_MAX_BAT) /(VDD_BAT-VDD_MIN) );')

edit('src/stm32l0xx_hw.c', 'hadc.Init.LowPowerFrequencyMode = ENABLE;', '''#ifdef USE_WATERMARK
    hadc.Init.LowPowerFrequencyMode = DISABLE; /* ADC runs at 8 MHz */
#else
    hadc.Init.LowPowerFrequencyMode = ENABLE;
#endif''')

project = 'MDK-ARM/STM32L072CZ-Nucleo/Lora.uvprojx'
edit(project, 'USE_SHT,REGION_EU868</Define>', 'USE_SHT,REGION_EU868,USE_WATERMARK</Define>')
# Find the application group by its main.c file, preserving the original XML.
p = root / APP / project
s = changes.get(p, p.read_bytes().decode('latin1'))
main_at = s.index('<FileName>main.c</FileName>')
files_at = s.rfind('<Files>', 0, main_at) + len('<Files>')
entries = ''
for f in ['wm_core.c', 'wm_stm32.c']:
    entries += '\n            <File><FileName>' + f + '</FileName><FileType>1</FileType><FilePath>..\\..\\src\\' + f + '</FilePath></File>\n'
changes[p] = s[:files_at] + entries + s[files_at:]

# All anchors validated before any file is changed.
for p, content in changes.items():
    p.write_bytes(content.encode('latin1'))
package = Path(__file__).resolve().parents[1]
for p in (package / 'firmware').iterdir():
    shutil.copy2(p, root / APP / ('inc' if p.suffix == '.h' else 'src') / p.name)
print('Applied experimental TWO-probe WATERMARK source for the documented v2.3(a) nets.')
print('EU868 selected. Pins: probe 1 PA0/PB12; probe 2 PA1/PB13. Stock console retained.')
print('Reckenholz 20 cm default: 12.5 C estimated. Decoder withholds tension until bench validation/calibration.')
print('Source prototype only: full link, ADC input-mode behavior and hardware validation remain pending.')
