/*
 * rv_drivers.h - Drivers de los IP propios de RoboVolt (estilo Xilinx:
 * una estructura de instancia + funciones que reciben un puntero a ella).
 *
 *   rv_lcd    pantalla ST7735 con framebuffer en BRAM   (0x43C0_0000, 64 KB)
 *   rv_adc    escáner del ADC BH2715FV                   (0x43C1_0000)
 *   rv_audio  sintetizador estilo NES                    (0x43C2_0000)
 *   rv_rgb    PWM del LED RGB                            (0x43C3_0000)
 */
#ifndef RV_DRIVERS_H
#define RV_DRIVERS_H

#include <stdint.h>
#include "xil_types.h"
#include "xparameters.h"

/* Direcciones: se usan las de xparameters.h si existen; si no, las que fija
 * hw/scripts/create_project.tcl */
#ifdef XPAR_RV_LCD_0_BASEADDR
#define RV_LCD_BASE   XPAR_RV_LCD_0_BASEADDR
#else
#define RV_LCD_BASE   0x43C00000u
#endif
#ifdef XPAR_RV_ADC_0_BASEADDR
#define RV_ADC_BASE   XPAR_RV_ADC_0_BASEADDR
#else
#define RV_ADC_BASE   0x43C10000u
#endif
#ifdef XPAR_RV_AUDIO_0_BASEADDR
#define RV_AUDIO_BASE XPAR_RV_AUDIO_0_BASEADDR
#else
#define RV_AUDIO_BASE 0x43C20000u
#endif
#ifdef XPAR_RV_RGB_0_BASEADDR
#define RV_RGB_BASE   XPAR_RV_RGB_0_BASEADDR
#else
#define RV_RGB_BASE   0x43C30000u
#endif

/* ================================================================ rv_lcd */
#define RV_LCD_CTRL     0x00
#define RV_LCD_STATUS   0x04
#define RV_LCD_CMD      0x08
#define RV_LCD_PRESENT  0x0C
#define RV_LCD_OFFSET   0x10
#define RV_LCD_ID       0x14
#define RV_LCD_FB       0x8000

#define RV_LCD_ST_BUSY     0x01
#define RV_LCD_ST_FRAME    0x02
#define RV_LCD_ST_PENDING  0x04
#define RV_LCD_ST_DONE     0x08

typedef struct {
    uint8_t sck_half;       /* SCK = 50 MHz / sck_half (2 -> 25 MHz) */
    uint8_t x_off, y_off;   /* desfase del panel 128x128 dentro de la GRAM */
    uint8_t madctl;         /* orientación (registro 0x36 de la ST7735) */
} RvLcdConfig;

typedef struct {
    UINTPTR base;
    uint32_t ctrl;          /* copia del registro CTRL */
    uint32_t presents;
} RvLcd;

int  RvLcd_Init(RvLcd *dev, UINTPTR base, const RvLcdConfig *cfg);
void RvLcd_SetSpeed(RvLcd *dev, int sck_half);
void RvLcd_Command(RvLcd *dev, uint8_t cmd, const uint8_t *data, int n);
void RvLcd_SetOffset(RvLcd *dev, int x, int y);
void RvLcd_ClearGram(RvLcd *dev);
int  RvLcd_IsPending(const RvLcd *dev);
void RvLcd_WriteFrame(RvLcd *dev, const uint16_t *fb);
void RvLcd_Present(RvLcd *dev);
void RvLcd_EnableIrq(RvLcd *dev, int on);
void RvLcd_AckIrq(RvLcd *dev);
uint32_t RvLcd_FramesSent(const RvLcd *dev);

/* ================================================================ rv_adc */
typedef struct {
    UINTPTR base;
} RvAdc;

typedef struct {
    uint8_t sclk_half;      /* SCLK = 50 MHz / sclk_half (16 -> 3.125 MHz) */
    uint8_t cs_gap;         /* ciclos de 100 MHz con CSB en alto */
} RvAdcConfig;

int      RvAdc_Init(RvAdc *dev, UINTPTR base, const RvAdcConfig *cfg);
void     RvAdc_ReadAll(const RvAdc *dev, uint16_t filt[8]);
uint16_t RvAdc_MicP2P(const RvAdc *dev);
uint32_t RvAdc_Frames(const RvAdc *dev);

/* ================================================================ rv_audio */
typedef struct {
    uint8_t master;         /* volumen maestro */
    uint8_t direct;         /* 1 = modo directo (cuadrada a toda amplitud) */
} RvAudioConfig;

typedef struct {
    UINTPTR base;
    RvAudioConfig cfg;
} RvAudio;

int  RvAudio_Init(RvAudio *dev, UINTPTR base, const RvAudioConfig *cfg);
void RvAudio_Configure(RvAudio *dev, const RvAudioConfig *cfg);
void RvAudio_SetVoice(RvAudio *dev, int v, uint32_t freq_word, uint8_t vol, uint8_t duty, uint8_t wave);
void RvAudio_Restart(RvAudio *dev, int v);
int  RvAudio_Muted(const RvAudio *dev);

/* ================================================================ rv_rgb */
typedef struct {
    UINTPTR base;
} RvRgb;

int  RvRgb_Init(RvRgb *dev, UINTPTR base);
void RvRgb_Set(RvRgb *dev, uint8_t r, uint8_t g, uint8_t b);

#endif
