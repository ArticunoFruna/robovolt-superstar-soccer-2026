/*
 * board.c - Implementación de hal.h para la Zybo Z7-10 + booster.
 *
 * Interrupciones (IRQ_F2P del Zynq, controlador GIC):
 *   timer_audio  1 kHz  -> secuenciador de música y efectos (actividad AO2)
 *   timer_game   60 Hz  -> marca el ritmo del juego         (actividad AO2)
 *   gpio_sensors        -> INT del OPT3001 y DRDY del TMP006 (actividad AO2)
 *   rv_lcd              -> fin de envío de un frame (cuenta FPS)
 */
#include "platform/zynq/board.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ff.h"
#include "platform/zynq/rv_drivers.h"
#include "platform/zynq/sensors.h"
#include "sleep.h"
#include "xgpio.h"
#include "xil_exception.h"
#include "xil_printf.h"
#include "xparameters.h"
#include "xscugic.h"
#include "xtmrctr.h"
#include "xtime_l.h"
#include "xuartps_hw.h"

/* ---------------------------------------------------------------- IDs del diseño */
#ifndef XPAR_FABRIC_TIMER_AUDIO_INTERRUPT_INTR
#define XPAR_FABRIC_TIMER_AUDIO_INTERRUPT_INTR    61U
#endif
#ifndef XPAR_FABRIC_TIMER_GAME_INTERRUPT_INTR
#define XPAR_FABRIC_TIMER_GAME_INTERRUPT_INTR     62U
#endif
#ifndef XPAR_FABRIC_GPIO_SENSORS_IP2INTC_IRPT_INTR
#define XPAR_FABRIC_GPIO_SENSORS_IP2INTC_IRPT_INTR 63U
#endif
#ifndef XPAR_FABRIC_RV_LCD_0_IRQ_INTR
#define XPAR_FABRIC_RV_LCD_0_IRQ_INTR             64U
#endif

#define CLK_HZ       100000000u
#define AUDIO_HZ     1000u
#define GAME_TICK_HZ 60u

/* ---------------------------------------------------------------- instancias */
static XScuGic gic;
static XTmrCtr tmr_audio, tmr_game;
static XGpio   gpio_buttons, gpio_sensors;
static RvLcd   lcd;
static RvAdc   adc;
static RvAudio audio;
static RvRgb   rgb;
static FATFS   fatfs;

static volatile uint32_t ms_count;
static volatile uint32_t game_ticks;
static volatile uint32_t lcd_frames;
static volatile int      light_irq, temp_irq;
static void (*audio_tick)(void);
static int fs_ok, sensors_ok;
static int light_low = 6, light_high = 15;
static int dark_state;
static Sensors last;

/* ================================================================ interrupciones */
static void isr_audio(void *ref, u8 tmr)
{
    (void)ref;
    (void)tmr;
    ms_count++;
    if (audio_tick)
        audio_tick();
}

static void isr_game(void *ref, u8 tmr)
{
    (void)ref;
    (void)tmr;
    game_ticks++;
}

static void isr_sensors(void *ref)
{
    XGpio *g = (XGpio *)ref;
    uint32_t pins = XGpio_DiscreteRead(g, 1);
    light_irq = 1;                         /* el OPT3001 cruzó un umbral */
    if ((pins & 0x2) == 0)
        temp_irq = 1;                      /* DRDY en bajo: temperatura lista */
    XGpio_InterruptClear(g, XGPIO_IR_CH1_MASK);
}

static void isr_lcd(void *ref)
{
    RvLcd_AckIrq((RvLcd *)ref);
    lcd_frames++;
}

static int setup_timer(XTmrCtr *t, u16 dev_id, u32 irq, XTmrCtr_Handler h, uint32_t hz)
{
    if (XTmrCtr_Initialize(t, dev_id) != XST_SUCCESS)
        return XST_FAILURE;
    XTmrCtr_SetHandler(t, h, t);
    XTmrCtr_SetOptions(t, 0, XTC_INT_MODE_OPTION | XTC_AUTO_RELOAD_OPTION | XTC_DOWN_COUNT_OPTION);
    XTmrCtr_SetResetValue(t, 0, CLK_HZ / hz - 1);
    XScuGic_Connect(&gic, irq, (Xil_ExceptionHandler)XTmrCtr_InterruptHandler, t);
    XScuGic_SetPriorityTriggerType(&gic, irq, 0xA0, 0x3);
    XScuGic_Enable(&gic, irq);
    return XST_SUCCESS;
}

/* ================================================================ arranque */
int board_init(void)
{
    int st;
    xil_printf("\r\n=== Robovolt Superstar Soccer Penalty Challenge Deluxe 2026 ===\r\n");

    /* controlador de interrupciones */
    XScuGic_Config *gc = XScuGic_LookupConfig(XPAR_SCUGIC_SINGLE_DEVICE_ID);
    XScuGic_CfgInitialize(&gic, gc, gc->CpuBaseAddress);
    Xil_ExceptionInit();
    Xil_ExceptionRegisterHandler(XIL_EXCEPTION_ID_INT, (Xil_ExceptionHandler)XScuGic_InterruptHandler, &gic);

    /* IP propios: cada Init recibe un puntero a su instancia y a su configuración */
    RvLcdConfig lcfg = { .sck_half = 2, .x_off = 2, .y_off = 1, .madctl = 0xC8 };   /* 0x08 = BGR */
    st = RvLcd_Init(&lcd, RV_LCD_BASE, &lcfg);
    xil_printf("rv_lcd   %s\r\n", st == XST_SUCCESS ? "OK (SPI 25 MHz)" : "NO ENCONTRADO");
    RvAdcConfig acfg = { .sclk_half = 16, .cs_gap = 32 };
    st = RvAdc_Init(&adc, RV_ADC_BASE, &acfg);
    xil_printf("rv_adc   %s\r\n", st == XST_SUCCESS ? "OK (SCLK 3.125 MHz)" : "NO ENCONTRADO");
    RvAudioConfig aucfg = { .master = 160, .direct = 0 };
    st = RvAudio_Init(&audio, RV_AUDIO_BASE, &aucfg);
    xil_printf("rv_audio %s\r\n", st == XST_SUCCESS ? "OK" : "NO ENCONTRADO");
    st = RvRgb_Init(&rgb, RV_RGB_BASE);
    xil_printf("rv_rgb   %s\r\n", st == XST_SUCCESS ? "OK" : "NO ENCONTRADO");

    /* GPIO: botones (entrada) y pines de interrupción de los sensores */
    XGpio_Initialize(&gpio_buttons, XPAR_GPIO_BUTTONS_DEVICE_ID);
    XGpio_SetDataDirection(&gpio_buttons, 1, 0x7);
    XGpio_Initialize(&gpio_sensors, XPAR_GPIO_SENSORS_DEVICE_ID);
    XGpio_SetDataDirection(&gpio_sensors, 1, 0x3);

    /* sensores I2C */
    sensors_ok = sensors_init(XPAR_IIC_SENSORS_BASEADDR, light_low, light_high);
    int lux = 0;
    if (sensors_read_lux(&lux) == 0) {
        dark_state = lux < light_low;
        last.lux = lux;
    }
    sensors_read_temp(&last.temp_c10);
    xil_printf("sensores: luz %d lux, temperatura %d.%d C\r\n", last.lux, last.temp_c10 / 10, last.temp_c10 % 10);

    /* tarjeta SD (FatFs) */
    FRESULT fr = f_mount(&fatfs, "0:/", 1);
    fs_ok = fr == FR_OK;
    xil_printf("SD       %s\r\n", fs_ok ? "OK" : "no detectada (se usa música interna)");

    /* interrupciones */
    setup_timer(&tmr_audio, XPAR_TIMER_AUDIO_DEVICE_ID, XPAR_FABRIC_TIMER_AUDIO_INTERRUPT_INTR,
                isr_audio, AUDIO_HZ);
    setup_timer(&tmr_game, XPAR_TIMER_GAME_DEVICE_ID, XPAR_FABRIC_TIMER_GAME_INTERRUPT_INTR,
                isr_game, GAME_TICK_HZ);
    XScuGic_Connect(&gic, XPAR_FABRIC_GPIO_SENSORS_IP2INTC_IRPT_INTR, isr_sensors, &gpio_sensors);
    XScuGic_SetPriorityTriggerType(&gic, XPAR_FABRIC_GPIO_SENSORS_IP2INTC_IRPT_INTR, 0xB0, 0x3);
    XScuGic_Enable(&gic, XPAR_FABRIC_GPIO_SENSORS_IP2INTC_IRPT_INTR);
    XGpio_InterruptEnable(&gpio_sensors, XGPIO_IR_CH1_MASK);
    XGpio_InterruptGlobalEnable(&gpio_sensors);
    XScuGic_Connect(&gic, XPAR_FABRIC_RV_LCD_0_IRQ_INTR, isr_lcd, &lcd);
    XScuGic_SetPriorityTriggerType(&gic, XPAR_FABRIC_RV_LCD_0_IRQ_INTR, 0xB0, 0x1);
    XScuGic_Enable(&gic, XPAR_FABRIC_RV_LCD_0_IRQ_INTR);
    RvLcd_EnableIrq(&lcd, 1);
    Xil_ExceptionEnable();

    XTmrCtr_Start(&tmr_audio, 0);
    XTmrCtr_Start(&tmr_game, 0);
    return XST_SUCCESS;
}

uint32_t board_take_ticks(void)
{
    hal_irq_disable();
    uint32_t n = game_ticks;
    game_ticks = 0;
    hal_irq_enable();
    return n;
}

uint32_t board_lcd_frames(void)
{
    return lcd_frames;
}

uint32_t board_seed(void)
{
    /* mezcla el contador libre del timer con el ruido del micrófono */
    return XTmrCtr_GetValue(&tmr_audio, 0) ^ ((uint32_t)RvAdc_MicP2P(&adc) << 16) ^ RvAdc_Frames(&adc);
}

/* ================================================================ HAL */
uint32_t hal_millis(void)
{
    return ms_count;
}

uint32_t hal_micros(void)
{
    XTime t;
    XTime_GetTime(&t);                   /* timer global: CPU / 2 = 333 MHz */
    return (uint32_t)(t / (COUNTS_PER_SECOND / 1000000));
}

uint32_t hal_present(const uint16_t *fb)
{
    while (RvLcd_IsPending(&lcd))      /* el buffer trasero sigue esperando su turno */
        ;
    RvLcd_WriteFrame(&lcd, fb);
    RvLcd_Present(&lcd);
    return lcd.presents;
}

static int lcd_speed = 2;
void hal_lcd_set_speed(int sck_half)
{
    lcd_speed = sck_half;
    RvLcd_SetSpeed(&lcd, sck_half);
}

void hal_lcd_set_bgr(int bgr)
{
    uint8_t madctl = bgr ? 0xC8 : 0xC0;
    while (RvLcd_IsPending(&lcd))
        ;
    RvLcd_Command(&lcd, 0x36, &madctl, 1);
}

void hal_lcd_set_offset(int x, int y)
{
    RvLcd_SetOffset(&lcd, x, y);
}

int hal_lcd_get_speed(void)
{
    return lcd_speed;
}

void hal_read_raw(RawInput *raw)
{
    RvAdc_ReadAll(&adc, raw->adc);
    raw->mic_p2p = RvAdc_MicP2P(&adc);
    raw->buttons = (uint8_t)(~XGpio_DiscreteRead(&gpio_buttons, 1) & 0x7);   /* activos en bajo */
}

void hal_sensors_poll(Sensors *s)
{
    static uint32_t next_lux;
    /* la interrupción del OPT3001 pide releer de inmediato; además cada 0.5 s */
    if (light_irq || ms_count >= next_lux) {
        light_irq = 0;
        next_lux = ms_count + 500;
        int lux;
        if ((sensors_ok & 1) && sensors_read_lux(&lux) == 0) {
            last.lux = lux;
            if (lux < light_low)
                dark_state = 1;
            else if (lux > light_high)
                dark_state = 0;
        }
    }
    if (temp_irq) {
        temp_irq = 0;
        if (sensors_ok & 2)
            sensors_read_temp(&last.temp_c10);
    }
    last.dark = dark_state;
    *s = last;
}

void hal_light_thresholds(int low, int high)
{
    light_low = low;
    light_high = high;
    if (sensors_ok & 1)
        sensors_set_light_thresholds(low, high);
}

void hal_audio_voice(int v, uint32_t fw, uint8_t vol, uint8_t duty, uint8_t wave)
{
    RvAudio_SetVoice(&audio, v, fw, vol, duty, wave);
}

void hal_audio_restart(int v)
{
    RvAudio_Restart(&audio, v);
}

void hal_audio_master(uint8_t master, int direct)
{
    RvAudioConfig cfg = { master, (uint8_t)direct };
    RvAudio_Configure(&audio, &cfg);
}

void hal_audio_set_tick(void (*tick)(void))
{
    audio_tick = tick;
}

void hal_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    static uint32_t last_rgb = 0xFFFFFFFF;
    uint32_t v = ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    if (v != last_rgb) {
        RvRgb_Set(&rgb, r, g, b);
        last_rgb = v;
    }
}

/* ---------------------------------------------------------------- SD */
int hal_fs_ok(void)
{
    return fs_ok;
}

int hal_file_read(const char *path, void *buf, uint32_t max, uint32_t *len)
{
    FIL f;
    UINT br;
    if (!fs_ok || f_open(&f, path, FA_READ) != FR_OK)
        return -1;
    FRESULT fr = f_read(&f, buf, max, &br);
    f_close(&f);
    *len = br;
    return fr == FR_OK ? 0 : -1;
}

int hal_file_write(const char *path, const void *buf, uint32_t len)
{
    FIL f;
    UINT bw;
    if (!fs_ok || f_open(&f, path, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK)
        return -1;
    FRESULT fr = f_write(&f, buf, len, &bw);
    f_close(&f);
    return (fr == FR_OK && bw == len) ? 0 : -1;
}

static int ext_match(const char *name, const char *ext)
{
    const char *dot = strrchr(name, '.');
    if (!dot)
        return 0;
    dot++;
    while (*dot && *ext) {
        char a = *dot++, b = *ext++;
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b)
            return 0;
    }
    return *dot == 0 && *ext == 0;
}

int hal_dir_list(const char *dir, const char *ext, char names[][40], int max)
{
    DIR d;
    FILINFO fi;
    int n = 0;
    if (!fs_ok || f_opendir(&d, dir) != FR_OK)
        return 0;
    while (n < max && f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
        if (!(fi.fattrib & AM_DIR) && ext_match(fi.fname, ext))
            snprintf(names[n++], 40, "%s", fi.fname);
    }
    f_closedir(&d);
    /* orden alfabético (pocas canciones: inserción) */
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && strcmp(names[j - 1], names[j]) > 0; j--) {
            char tmp[40];
            memcpy(tmp, names[j], 40);
            memcpy(names[j], names[j - 1], 40);
            memcpy(names[j - 1], tmp, 40);
        }
    return n;
}

/* ---------------------------------------------------------------- UART */
int hal_uart_getc(void)
{
    if (!XUartPs_IsReceiveData(STDIN_BASEADDRESS))
        return -1;
    return (int)XUartPs_ReadReg(STDIN_BASEADDRESS, XUARTPS_FIFO_OFFSET);
}

void hal_log(const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    xil_printf("%s", buf);
}

void hal_irq_disable(void)
{
    Xil_ExceptionDisable();
}

void hal_irq_enable(void)
{
    Xil_ExceptionEnable();
}
