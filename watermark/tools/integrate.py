#!/usr/bin/env python3
"""Apply the prototype to a clean, pinned Dragino checkout. Does not flash."""
import argparse
from pathlib import Path
import shutil
import subprocess

PIN = 'b87de798f7b224888cf01b03631ba40cd691e193'
APP = Path('STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)')
IWDG_DIR = Path('STM32CubeExpansion_LRWAN/Drivers/BSP/Components/iwdg')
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
def edit_at(p, relative, old, new):
    s = changes.get(p, p.read_bytes().decode('latin1'))
    if s.count(old) != 1:
        raise SystemExit('Expected exactly one integration anchor: ' + str(relative))
    changes[p] = s.replace(old, new)
def edit(relative, old, new):
    edit_at(root / APP / relative, relative, old, new)
def edit_root(relative, old, new):
    edit_at(root / relative, relative, old, new)

for name in ['main.c', 'bsp.c']:
    edit('src/' + name, '#include "hw.h"',
         '#include "hw.h"\n#ifdef USE_WATERMARK\n#include "wm_stm32.h"\n#include "wm_temp.h"\n#endif')
edit('src/stm32l0xx_hw.c', '#include "hw.h"',
     '#include "hw.h"\n#ifdef USE_WATERMARK\n#include "wm_stm32.h"\n#endif')

edit('src/main.c', '\tBSP_sensor_Read( &sensor_data,message_flags );', '''#ifdef USE_WATERMARK
  {
    wm_result_t wm[WM_SENSOR_COUNT];
    wm_temperature_t wmt;
    HW_GetBatteryLevel();
    WM_ReadTemperature(&wmt);
    HW_WatermarkRead(wm);
    wm_pack(AppData.Buff, batteryLevel_mV, wm, &wmt);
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
    wm_temperature_t wmt;
    unsigned i;
    memset(sensor_data, 0, sizeof(*sensor_data));
    HW_GetBatteryLevel();
    WM_ReadTemperature(&wmt);
    HW_WatermarkRead(wm);
    if (message) {
      PPRINTF("WATERMARK soil x100 C:%d source:%u die x100 C:%d status:0x%02X\\r\\n",
              (int)wmt.soil_centi_c,
              (unsigned)(wmt.status & WM_STATUS_SOURCE_MASK),
              (int)wmt.die_centi_c, (unsigned)wmt.status);
      for (i = 0; i < WM_SENSOR_COUNT; ++i)
        PPRINTF("WM%u flags=0x%02X forward=%u,%u reverse=%u,%u\\r\\n",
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

edit('src/stm32l0xx_hw.c', 'hadc.Init.LowPowerFrequencyMode = ENABLE;', '''/* ST: low-frequency mode is required below 3.5 MHz ADC clock and must be
     * off above it. Deriving it from PCLK keeps the stock battery path correct
     * whatever the clock tree does, instead of assuming 32 MHz. */
    hadc.Init.LowPowerFrequencyMode =
        (HAL_RCC_GetPCLK1Freq() / 4U < 3500000U) ? ENABLE : DISABLE;''')

# Bounded LSI-capture watchdog wait (matches this branch's commit 89b0308,
# cherry-picked from 1ee0970 on feature/chameleon-v1.7-switched-5v-soft-i2c).
# Clean upstream's GetLSIFrequency() spins unbounded on
# `while(uwCaptureNumber != 2){}` waiting for a TIM21 capture interrupt; if
# that interrupt never fires, the node hangs before iwdg_init() ever arms the
# independent watchdog. This package targets exactly one pinned upstream
# commit, so the fix applies to that commit's iwdg.c/iwdg.h directly, not to
# either OSI branch's copy.
edit_root(IWDG_DIR / 'iwdg.c', '''#include "hw.h"
#include "iwdg.h"


/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/

/* Private macro -------------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
/* Private function prototypes -----------------------------------------------*/
/* Exported functions ---------------------------------------------------------*/''', '''#include "hw.h"
#include "iwdg.h"
#include "timeServer.h"


/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
#define LSI_FALLBACK_HZ          37000U
#define LSI_CAPTURE_TIMEOUT_MS   100U

/* Private macro -------------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
/* Private function prototypes -----------------------------------------------*/
static uint32_t GetLSIFrequency(void);
/* Exported functions ---------------------------------------------------------*/''')
edit_root(IWDG_DIR / 'iwdg.c', '''  /* Wait until the TIM21 get 2 LSI edges */
  while(uwCaptureNumber != 2)
  {
  }''', '''  /* Wait until the TIM21 get 2 LSI edges */
  uint32_t captureStart = TimerGetCurrentTime();
  while(uwCaptureNumber != 2U)
  {
    if(TimerGetElapsedTime(captureStart) >= LSI_CAPTURE_TIMEOUT_MS)
    {
      HAL_TIM_IC_Stop_IT(&Input_Handle, TIM_CHANNEL_1);
      HAL_TIM_IC_DeInit(&Input_Handle);
      uwCaptureNumber = 0U;
      return LSI_FALLBACK_HZ;
    }
  }''')
# The definition above is already `static`; drop the stale non-static
# extern declaration from the header so the two agree, as 89b0308 did.
edit_root(IWDG_DIR / 'iwdg.h', 'uint32_t GetLSIFrequency(void);\n', '')

project = 'MDK-ARM/STM32L072CZ-Nucleo/Lora.uvprojx'
edit(project, 'USE_SHT,REGION_EU868</Define>', 'USE_SHT,REGION_EU868,USE_WATERMARK</Define>')
# Find the application group by its main.c file, preserving the original XML.
p = root / APP / project
s = changes.get(p, p.read_bytes().decode('latin1'))
main_at = s.index('<FileName>main.c</FileName>')
files_at = s.rfind('<Files>', 0, main_at) + len('<Files>')
entries = ''
for f in ['wm_core.c', 'wm_stm32.c', 'wm_temp.c']:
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
print('FPort 11, profile 3. Soil temperature: measured DS18B20 (slot 1), falling back to the')
print('Reckenholz 20 cm default (12.5 C) if the probe read fails. Decoder withholds tension')
print('until bench validation/calibration.')
print('Bounded LSI-capture watchdog wait applied to iwdg.c/iwdg.h (matches branch commit 89b0308).')
print('Source prototype only: full link, ADC input-mode behavior and hardware validation remain pending.')
