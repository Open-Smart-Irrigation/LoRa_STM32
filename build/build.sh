#!/bin/bash
set -e

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
python3 build/check_sscanf_widths.py

TARGET_VARIANT="${1:-chameleon}"
case "$TARGET_VARIANT" in
  chameleon)
    TARGET_BASENAME="LSN50-chameleon"
    EXTRA_CFLAGS=(-UUSE_SHT -DUSE_CHAMELEON)
    ;;
  chameleon-dummy)
    TARGET_BASENAME="LSN50-chameleon-dummy"
    EXTRA_CFLAGS=(-UUSE_SHT -DUSE_CHAMELEON -DCHAMELEON_DUMMY)
    ;;
  chameleon-im6)
    TARGET_BASENAME="LSN50-chameleon-im6"
    EXTRA_CFLAGS=(-UUSE_SHT -DUSE_CHAMELEON -DCHAMELEON_IM6)
    IM6=1
    ;;
  chameleon-im6-dummy)
    TARGET_BASENAME="LSN50-chameleon-im6-dummy"
    EXTRA_CFLAGS=(-UUSE_SHT -DUSE_CHAMELEON -DCHAMELEON_IM6 -DCHAMELEON_DUMMY)
    IM6=1
    ;;
  chameleon-im6-diag)
    # Bench only: dumps registers over UART; not an uplink image.
    TARGET_BASENAME="LSN50-chameleon-im6-diag"
    EXTRA_CFLAGS=(-UUSE_SHT -DUSE_CHAMELEON -DCHAMELEON_IM6 -DCHAMELEON_IM6_DIAG)
    IM6=1
    ;;
  *)
    echo "usage: $0 [chameleon|chameleon-dummy|chameleon-im6|chameleon-im6-dummy|chameleon-im6-diag]" >&2
    exit 2
    ;;
esac

# Every variant recompiles every object below into the shared ./build/obj, so
# one variant's flags never leak into another's image.
mkdir -p ./build/obj
OBJS=''

echo "AS startup"
arm-none-eabi-gcc -mcpu=cortex-m0plus -mthumb -x assembler-with-cpp -c './STM32CubeExpansion_LRWAN/Drivers/CMSIS/Device/ST/STM32L0xx/Source/Templates/gcc/startup_stm32l072xx.s' -o './build/obj/startup_stm32l072xx_e5a63952.o'
OBJS="$OBJS ./build/obj/startup_stm32l072xx_e5a63952.o"

echo "CC flash_eraseprogram.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/flash_eraseprogram/flash_eraseprogram.c' -o './build/obj/flash_eraseprogram_078ea408.o'
OBJS="$OBJS ./build/obj/flash_eraseprogram_078ea408.o"
echo "CC iwdg.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -w -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/iwdg/iwdg.c' -o './build/obj/iwdg_f9b75010.o'
OBJS="$OBJS ./build/obj/iwdg_f9b75010.o"
echo "CC sx1276.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/sx1276/sx1276.c' -o './build/obj/sx1276_174cd5fd.o'
OBJS="$OBJS ./build/obj/sx1276_174cd5fd.o"
echo "CC pwr_out.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/pwr_out/pwr_out.c' -o './build/obj/pwr_out_09116cf3.o'
OBJS="$OBJS ./build/obj/pwr_out_09116cf3.o"
echo "CC gpio_exti.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/gpio_exti/gpio_exti.c' -o './build/obj/gpio_exti_f80a3f3b.o'
OBJS="$OBJS ./build/obj/gpio_exti_f80a3f3b.o"
echo "CC oil_float.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/oil_float/oil_float.c' -o './build/obj/oil_float_a0c282d6.o'
OBJS="$OBJS ./build/obj/oil_float_a0c282d6.o"
echo "CC ds18b20.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/ds18b20/ds18b20.c' -o './build/obj/ds18b20_8a272139.o'
OBJS="$OBJS ./build/obj/ds18b20_8a272139.o"
echo "CC sht20.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/sht20/sht20.c' -o './build/obj/sht20_78cb122d.o'
OBJS="$OBJS ./build/obj/sht20_78cb122d.o"
echo "CC sht31.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/sht31/sht31.c' -o './build/obj/sht31_e71d2731.o'
OBJS="$OBJS ./build/obj/sht31_e71d2731.o"
echo "CC bh1750.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/bh1750/bh1750.c' -o './build/obj/bh1750_d36a6ef9.o'
OBJS="$OBJS ./build/obj/bh1750_d36a6ef9.o"
echo "CC lidar_lite_v3hp.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/lidar_lite_v3hp/lidar_lite_v3hp.c' -o './build/obj/lidar_lite_v3hp_29c3a030.o'
OBJS="$OBJS ./build/obj/lidar_lite_v3hp_29c3a030.o"
echo "CC tfsensor.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/tfsensor/tfsensor.c' -o './build/obj/tfsensor_f8521127.o'
OBJS="$OBJS ./build/obj/tfsensor_f8521127.o"
echo "CC ult.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/ult/ult.c' -o './build/obj/ult_3f609183.o'
OBJS="$OBJS ./build/obj/ult_3f609183.o"
echo "CC weight.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/Components/weight/weight.c' -o './build/obj/weight_b45b8a79.o'
OBJS="$OBJS ./build/obj/weight_b45b8a79.o"
echo "CC stm32l0xx_nucleo.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/STM32L0xx_Nucleo/stm32l0xx_nucleo.c' -o './build/obj/stm32l0xx_nucleo_36d0a9be.o'
OBJS="$OBJS ./build/obj/stm32l0xx_nucleo_36d0a9be.o"
echo "CC sx1276mb1las.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/BSP/sx1276mb1las/sx1276mb1las.c' -o './build/obj/sx1276mb1las_a2dfe320.o'
OBJS="$OBJS ./build/obj/sx1276mb1las_a2dfe320.o"
echo "CC system_stm32l0xx.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/CMSIS/Device/ST/STM32L0xx/Source/Templates/system_stm32l0xx.c' -o './build/obj/system_stm32l0xx_d1d9d34c.o'
OBJS="$OBJS ./build/obj/system_stm32l0xx_d1d9d34c.o"
echo "CC stm32l0xx_hal_spi.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_spi.c' -o './build/obj/stm32l0xx_hal_spi_0d710a1d.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_spi_0d710a1d.o"
echo "CC stm32l0xx_hal_uart.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_uart.c' -o './build/obj/stm32l0xx_hal_uart_151166ad.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_uart_151166ad.o"
echo "CC stm32l0xx_hal_adc.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_adc.c' -o './build/obj/stm32l0xx_hal_adc_c7549bd9.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_adc_c7549bd9.o"
echo "CC stm32l0xx_hal_rcc.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_rcc.c' -o './build/obj/stm32l0xx_hal_rcc_5d6cbea2.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_rcc_5d6cbea2.o"
echo "CC stm32l0xx_hal_rcc_ex.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_rcc_ex.c' -o './build/obj/stm32l0xx_hal_rcc_ex_717f907f.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_rcc_ex_717f907f.o"
echo "CC stm32l0xx_hal.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal.c' -o './build/obj/stm32l0xx_hal_48c60b3a.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_48c60b3a.o"
echo "CC stm32l0xx_hal_cortex.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_cortex.c' -o './build/obj/stm32l0xx_hal_cortex_96b83243.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_cortex_96b83243.o"
echo "CC stm32l0xx_hal_gpio.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_gpio.c' -o './build/obj/stm32l0xx_hal_gpio_6314eb15.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_gpio_6314eb15.o"
echo "CC stm32l0xx_hal_dma.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_dma.c' -o './build/obj/stm32l0xx_hal_dma_059f8871.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_dma_059f8871.o"
echo "CC stm32l0xx_hal_pwr.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_pwr.c' -o './build/obj/stm32l0xx_hal_pwr_cd42b393.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_pwr_cd42b393.o"
echo "CC stm32l0xx_hal_pwr_ex.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_pwr_ex.c' -o './build/obj/stm32l0xx_hal_pwr_ex_1298891d.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_pwr_ex_1298891d.o"
echo "CC stm32l0xx_hal_rtc.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_rtc.c' -o './build/obj/stm32l0xx_hal_rtc_760a24a3.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_rtc_760a24a3.o"
echo "CC stm32l0xx_hal_rtc_ex.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_rtc_ex.c' -o './build/obj/stm32l0xx_hal_rtc_ex_dcf355d0.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_rtc_ex_dcf355d0.o"
echo "CC stm32l0xx_hal_tim.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_tim.c' -o './build/obj/stm32l0xx_hal_tim_821fd5ef.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_tim_821fd5ef.o"
echo "CC stm32l0xx_hal_tim_ex.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_tim_ex.c' -o './build/obj/stm32l0xx_hal_tim_ex_b8a8c763.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_tim_ex_b8a8c763.o"
echo "CC stm32l0xx_hal_adc_ex.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_adc_ex.c' -o './build/obj/stm32l0xx_hal_adc_ex_38e6fee2.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_adc_ex_38e6fee2.o"
echo "CC stm32l0xx_hal_uart_ex.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_uart_ex.c' -o './build/obj/stm32l0xx_hal_uart_ex_5f0f995d.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_uart_ex_5f0f995d.o"
echo "CC stm32l0xx_hal_i2c.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_i2c.c' -o './build/obj/stm32l0xx_hal_i2c_d420655c.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_i2c_d420655c.o"
echo "CC stm32l0xx_hal_i2c_ex.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_i2c_ex.c' -o './build/obj/stm32l0xx_hal_i2c_ex_a1e58d1b.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_i2c_ex_a1e58d1b.o"
echo "CC stm32l0xx_hal_flash_ex.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_flash_ex.c' -o './build/obj/stm32l0xx_hal_flash_ex_2521ef03.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_flash_ex_2521ef03.o"
echo "CC stm32l0xx_hal_flash.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_flash.c' -o './build/obj/stm32l0xx_hal_flash_20ada424.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_flash_20ada424.o"
echo "CC stm32l0xx_hal_iwdg.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Drivers/STM32L0xx_HAL_Driver/Src/stm32l0xx_hal_iwdg.c' -o './build/obj/stm32l0xx_hal_iwdg_16129b01.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_iwdg_16129b01.o"
echo "CC bsp.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/bsp.c' -o './build/obj/bsp_fc5dfbea.o'
OBJS="$OBJS ./build/obj/bsp_fc5dfbea.o"
echo "CC debug.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/debug.c' -o './build/obj/debug_f8cb5e76.o'
OBJS="$OBJS ./build/obj/debug_f8cb5e76.o"
echo "CC hw_gpio.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/hw_gpio.c' -o './build/obj/hw_gpio_097d5577.o'
OBJS="$OBJS ./build/obj/hw_gpio_097d5577.o"
echo "CC hw_rtc.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/hw_rtc.c' -o './build/obj/hw_rtc_40701610.o'
OBJS="$OBJS ./build/obj/hw_rtc_40701610.o"
echo "CC hw_spi.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/hw_spi.c' -o './build/obj/hw_spi_1d9ffd93.o'
OBJS="$OBJS ./build/obj/hw_spi_1d9ffd93.o"
echo "CC main.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/main.c' -o './build/obj/main_47d3d071.o'
OBJS="$OBJS ./build/obj/main_47d3d071.o"
echo "CC stm32l0xx_hal_msp.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/stm32l0xx_hal_msp.c' -o './build/obj/stm32l0xx_hal_msp_59407185.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hal_msp_59407185.o"
echo "CC stm32l0xx_hw.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/stm32l0xx_hw.c' -o './build/obj/stm32l0xx_hw_492d4781.o'
OBJS="$OBJS ./build/obj/stm32l0xx_hw_492d4781.o"
echo "CC stm32l0xx_it.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/stm32l0xx_it.c' -o './build/obj/stm32l0xx_it_b362cb1e.o'
OBJS="$OBJS ./build/obj/stm32l0xx_it_b362cb1e.o"
echo "CC vcom.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/vcom.c' -o './build/obj/vcom_81525599.o'
OBJS="$OBJS ./build/obj/vcom_81525599.o"
echo "CC at.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/at.c' -o './build/obj/at_82e457e9.o'
OBJS="$OBJS ./build/obj/at_82e457e9.o"
echo "CC command.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/command.c' -o './build/obj/command_a2f38ca8.o'
OBJS="$OBJS ./build/obj/command_a2f38ca8.o"
echo "CC lora.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/lora.c' -o './build/obj/lora_bb201500.o'
OBJS="$OBJS ./build/obj/lora_bb201500.o"
echo "CC tiny_sscanf.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/tiny_sscanf.c' -o './build/obj/tiny_sscanf_7164f13a.o'
OBJS="$OBJS ./build/obj/tiny_sscanf_7164f13a.o"
echo "CC tiny_vsnprintf.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/tiny_vsnprintf.c' -o './build/obj/tiny_vsnprintf_2c952753.o'
OBJS="$OBJS ./build/obj/tiny_vsnprintf_2c952753.o"
echo "CC Region.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/Region.c' -o './build/obj/Region_e7cf99a6.o'
OBJS="$OBJS ./build/obj/Region_e7cf99a6.o"
echo "CC RegionAS923.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionAS923.c' -o './build/obj/RegionAS923_4ae8236a.o'
OBJS="$OBJS ./build/obj/RegionAS923_4ae8236a.o"
echo "CC RegionAU915.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionAU915.c' -o './build/obj/RegionAU915_d811be32.o'
OBJS="$OBJS ./build/obj/RegionAU915_d811be32.o"
echo "CC RegionCN470.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionCN470.c' -o './build/obj/RegionCN470_56439487.o'
OBJS="$OBJS ./build/obj/RegionCN470_56439487.o"
echo "CC RegionCN779.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionCN779.c' -o './build/obj/RegionCN779_04586a81.o'
OBJS="$OBJS ./build/obj/RegionCN779_04586a81.o"
echo "CC RegionCommon.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionCommon.c' -o './build/obj/RegionCommon_2f44c7de.o'
OBJS="$OBJS ./build/obj/RegionCommon_2f44c7de.o"
echo "CC RegionEU433.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionEU433.c' -o './build/obj/RegionEU433_f02a5e49.o'
OBJS="$OBJS ./build/obj/RegionEU433_f02a5e49.o"
echo "CC RegionEU868.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionEU868.c' -o './build/obj/RegionEU868_fd21cf6c.o'
OBJS="$OBJS ./build/obj/RegionEU868_fd21cf6c.o"
echo "CC RegionIN865.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionIN865.c' -o './build/obj/RegionIN865_4b3f076a.o'
OBJS="$OBJS ./build/obj/RegionIN865_4b3f076a.o"
echo "CC RegionKR920.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionKR920.c' -o './build/obj/RegionKR920_96d02b25.o'
OBJS="$OBJS ./build/obj/RegionKR920_96d02b25.o"
echo "CC RegionUS915.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionUS915.c' -o './build/obj/RegionUS915_983effa7.o'
OBJS="$OBJS ./build/obj/RegionUS915_983effa7.o"
echo "CC RegionRU864.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionRU864.c' -o './build/obj/RegionRU864_a0aa9aa7.o'
OBJS="$OBJS ./build/obj/RegionRU864_a0aa9aa7.o"
echo "CC RegionKZ865.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionKZ865.c' -o './build/obj/RegionKZ865_12f67f7a.o'
OBJS="$OBJS ./build/obj/RegionKZ865_12f67f7a.o"
echo "CC RegionMA869.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/region/RegionMA869.c' -o './build/obj/RegionMA869_28b4a04d.o'
OBJS="$OBJS ./build/obj/RegionMA869_28b4a04d.o"
echo "CC LoRaMac.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/LoRaMac.c' -o './build/obj/LoRaMac_6eac7497.o'
OBJS="$OBJS ./build/obj/LoRaMac_6eac7497.o"
echo "CC LoRaMacCrypto.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Mac/LoRaMacCrypto.c' -o './build/obj/LoRaMacCrypto_5c88798c.o'
OBJS="$OBJS ./build/obj/LoRaMacCrypto_5c88798c.o"
echo "CC lora-test.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Core/lora-test.c' -o './build/obj/lora-test_9d43f367.o'
OBJS="$OBJS ./build/obj/lora-test_9d43f367.o"
echo "CC delay.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Utilities/delay.c' -o './build/obj/delay_69b8651c.o'
OBJS="$OBJS ./build/obj/delay_69b8651c.o"
echo "CC low_power_manager.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Utilities/low_power_manager.c' -o './build/obj/low_power_manager_062ac3e9.o'
OBJS="$OBJS ./build/obj/low_power_manager_062ac3e9.o"
echo "CC timeServer.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Utilities/timeServer.c' -o './build/obj/timeServer_ff13a564.o'
OBJS="$OBJS ./build/obj/timeServer_ff13a564.o"
echo "CC utilities.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Utilities/utilities.c' -o './build/obj/utilities_06cf1bad.o'
OBJS="$OBJS ./build/obj/utilities_06cf1bad.o"
echo "CC trace.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Utilities/trace.c' -o './build/obj/trace_0f7c981b.o'
OBJS="$OBJS ./build/obj/trace_0f7c981b.o"
echo "CC queue.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Utilities/queue.c' -o './build/obj/queue_53f702e2.o'
OBJS="$OBJS ./build/obj/queue_53f702e2.o"
echo "CC aes.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Crypto/aes.c' -o './build/obj/aes_fc1b9773.o'
OBJS="$OBJS ./build/obj/aes_fc1b9773.o"
echo "CC cmac.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Middlewares/Third_Party/Lora/Crypto/cmac.c' -o './build/obj/cmac_a4bbb0de.o'
OBJS="$OBJS ./build/obj/cmac_a4bbb0de.o"
if [ "${IM6:-0}" != "1" ]; then
# The IM6 images use via_chameleon_im6.c; the legacy driver is compiled out.
echo "CC via_chameleon.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/via_chameleon.c' -o './build/obj/via_chameleon.o'
OBJS="$OBJS ./build/obj/via_chameleon.o"
fi
echo "CC chameleon_payload.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/chameleon_payload.c' -o './build/obj/chameleon_payload.o'
OBJS="$OBJS ./build/obj/chameleon_payload.o"
if [ "${IM6:-0}" = "1" ]; then
echo "CC via_chameleon_im6.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/via_chameleon_im6.c' -o './build/obj/via_chameleon_im6.o'
OBJS="$OBJS ./build/obj/via_chameleon_im6.o"
echo "CC chameleon_im6_i2c.c"
arm-none-eabi-gcc @'./build/cflags.rsp' "${EXTRA_CFLAGS[@]}" -c './STM32CubeExpansion_LRWAN/Projects/Multi/Applications/LoRa/DRAGINO-LRWAN(AT)/src/chameleon_im6_i2c.c' -o './build/obj/chameleon_im6_i2c.o'
OBJS="$OBJS ./build/obj/chameleon_im6_i2c.o"
fi

echo "LINK"
arm-none-eabi-gcc -mcpu=cortex-m0plus -mthumb -T./build/stm32l072cz.ld -Wl,--gc-sections -Wl,-Map="./build/${TARGET_BASENAME}.map" --specs=nano.specs --specs=nosys.specs $OBJS -o "./build/${TARGET_BASENAME}.elf"
arm-none-eabi-objcopy -O ihex "./build/${TARGET_BASENAME}.elf" "./build/${TARGET_BASENAME}.hex"
arm-none-eabi-objcopy -O binary "./build/${TARGET_BASENAME}.elf" "./build/${TARGET_BASENAME}.bin"
arm-none-eabi-size "./build/${TARGET_BASENAME}.elf"
echo "BUILD OK"
