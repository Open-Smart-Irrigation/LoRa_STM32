#include "wm_stm32.h"

/* EXPERIMENTAL: ADC acquisition while PA0/PA1 remain digital inputs permits
 * use of internal pulls in the proposed circuit. RM0376 prescribes analog
 * mode for ADC use; analog mode disables those pulls. This input-mode use
 * is therefore NOT covered by the normal ADC accuracy specification and
 * requires bench validation. WM_EXPERIMENTAL is always transmitted.
 *
 * TIM6 is unused upstream. HCLK/PCLK1 = 32 MHz; ADC = 8 MHz.
 * No strong output is connected to the sense electrode. Short-circuit
 * excitation is limited by a weak pull (25..65 kohm per DS10689 Table 60).
 */
#define WM_A_MASK ((3u << 0) | (3u << 2))
#define WM_B_MASK ((3u << 24) | (3u << 26))
#define WM_B_PINS (GPIO_PIN_12 | GPIO_PIN_13)
#define WM_SPIN_LIMIT 4096u
typedef struct { uint16_t start; unsigned sensor; } wm_timer_t;

static void idle(void *unused)
{
    (void)unused;
    /* Break every sensor path, including the unselected probe. */
    GPIOA->MODER |= WM_A_MASK;
    GPIOB->MODER |= WM_B_MASK;
    GPIOA->PUPDR &= ~WM_A_MASK;
    GPIOB->PUPDR &= ~WM_B_MASK;
}

static void idle_fenced(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    idle(0);
    __set_PRIMASK(primask);
}

void WM_InitPins(void)
{
    uint32_t primask;
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    primask = __get_PRIMASK();
    __disable_irq();
    idle(0);
    GPIOB->OTYPER &= ~WM_B_PINS;
    GPIOB->OSPEEDR &= ~WM_B_MASK;
    GPIOB->BSRR = ((uint32_t)WM_B_PINS << 16);
    __set_PRIMASK(primask);
}

static uint16_t elapsed(void *context)
{
    wm_timer_t *t = (wm_timer_t *)context;
    return (uint16_t)((uint16_t)TIM6->CNT - t->start);
}

static int wait_until(void *context, uint16_t deadline)
{
    unsigned spin = WM_SPIN_LIMIT;
    while (elapsed(context) < deadline) {
        if (--spin == 0u) return 0;
    }
    return 1;
}

static void excite(void *context, unsigned direction)
{
    wm_timer_t *t = (wm_timer_t *)context;
    unsigned sense = t->sensor;        /* PA0 / PA1 */
    unsigned drive = 12u + t->sensor;   /* PB12 / PB13 */
    uint32_t pull = direction == 0u ? 1u : 2u;
    idle(0);
    GPIOB->BSRR = direction == 0u ? (1u << (drive + 16u)) : (1u << drive);
    GPIOA->PUPDR = (GPIOA->PUPDR & ~(3u << (2u * sense))) | (pull << (2u * sense));
    GPIOA->MODER &= ~(3u << (2u * sense)); /* input, not analog: see caveat above */
    GPIOB->MODER = (GPIOB->MODER & ~(3u << (2u * drive))) | (1u << (2u * drive));
    t->start = (uint16_t)TIM6->CNT;
}

static int adc(void *context, uint16_t *value)
{
    unsigned spin = WM_SPIN_LIMIT;
    if ((ADC1->CR & ADC_CR_ADSTART) || elapsed(context) >= 90u) return 0;
    ADC1->ISR = ADC_ISR_EOC | ADC_ISR_EOS | ADC_ISR_OVR;
    ADC1->CR |= ADC_CR_ADSTART;
    while (!(ADC1->ISR & ADC_ISR_EOC)) {
        if (elapsed(context) >= 95u || --spin == 0u) return 0;
    }
    if (elapsed(context) >= 95u) return 0;
    *value = (uint16_t)ADC1->DR;
    return 1;
}

static void read_one(ADC_HandleTypeDef *hadc, wm_result_t *result, unsigned sensor)
{
    wm_timer_t timer = {0, sensor};
    wm_io_t io = {&timer, excite, idle, elapsed, wait_until, adc};
    uint32_t primask;
    wm_result_init(result);
    WM_InitPins();
    if (__get_IPSR() || __get_PRIMASK() ||
        HAL_RCC_GetHCLKFreq() != 32000000u ||
        HAL_RCC_GetPCLK1Freq() != 32000000u ||
        hadc->Init.SamplingTime != ADC_SAMPLETIME_160CYCLES_5 ||
        hadc->Init.ClockPrescaler != ADC_CLOCK_SYNC_PCLK_DIV4) {
        result->flags |= WM_SETUP_ERROR;
        return;
    }

    __HAL_RCC_TIM6_CLK_ENABLE();
    TIM6->CR1 = 0;
    TIM6->DIER = 0;
    TIM6->PSC = 31;
    TIM6->ARR = 0xFFFF;
    TIM6->EGR = TIM_EGR_UG;
    TIM6->SR = 0;
    TIM6->CNT = 0;
    TIM6->CR1 = TIM_CR1_CEN;

    __HAL_RCC_ADC1_CLK_ENABLE();
    /* All HAL waits and calibration occur BEFORE any excitation, IRQs enabled. */
    if (HAL_ADCEx_Calibration_Start(hadc, ADC_SINGLE_ENDED) != HAL_OK)
        goto setup_error;
    ADC1->CHSELR = 1u << sensor;
    if (HAL_ADC_Start(hadc) != HAL_OK ||
        HAL_ADC_PollForConversion(hadc, 5) != HAL_OK) goto setup_error;
    (void)HAL_ADC_GetValue(hadc); /* prime with every electrode released */
    timer.start = (uint16_t)TIM6->CNT;
    if (!wait_until(&timer, 5)) goto setup_error;

    primask = __get_PRIMASK();
    __disable_irq();
    wm_acquire(&io, result);    /* nominal 2 x 100 us, no HAL tick dependency */
    idle(0);
    __set_PRIMASK(primask);
    goto cleanup;

setup_error:
    result->flags |= WM_SETUP_ERROR;
cleanup:
    idle_fenced();
    /* Upstream owns this handle; stop normally so its HAL state stays valid. */
    if (HAL_ADC_Stop(hadc) != HAL_OK) result->flags |= WM_ADC_ERROR;
    __HAL_RCC_ADC1_CLK_DISABLE();
    TIM6->CR1 = 0;
    __HAL_RCC_TIM6_CLK_DISABLE();
}

void WM_ReadADC(ADC_HandleTypeDef *hadc, wm_result_t result[WM_SENSOR_COUNT])
{
    unsigned sensor;
    for (sensor = 0; sensor < WM_SENSOR_COUNT; ++sensor)
        read_one(hadc, &result[sensor], sensor);
    idle_fenced();
}
