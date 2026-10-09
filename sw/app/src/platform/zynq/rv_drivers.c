/*
 * rv_drivers.c - Drivers de los IP propios (acceso a registros con Xil_In32 /
 * Xil_Out32 sobre el puerto AXI GP0 del Zynq).
 */
#include "platform/zynq/rv_drivers.h"

#include "sleep.h"
#include "xil_io.h"
#include "xstatus.h"

/* ================================================================ rv_lcd */
#define LCD_DC_CMD  0x000
#define LCD_DC_DATA 0x100

static void lcd_wait(const RvLcd *dev)
{
    while (Xil_In32(dev->base + RV_LCD_STATUS) & RV_LCD_ST_BUSY)
        ;
}

static void lcd_byte(RvLcd *dev, uint32_t dc, uint8_t b)
{
    lcd_wait(dev);
    Xil_Out32(dev->base + RV_LCD_CMD, dc | b);
}

void RvLcd_Command(RvLcd *dev, uint8_t cmd, const uint8_t *data, int n)
{
    lcd_byte(dev, LCD_DC_CMD, cmd);
    for (int i = 0; i < n; i++)
        lcd_byte(dev, LCD_DC_DATA, data[i]);
    lcd_wait(dev);
}

#define CMD(c, ...) do { static const uint8_t d_[] = { __VA_ARGS__ }; \
                         RvLcd_Command(dev, c, d_, sizeof(d_)); } while (0)

int RvLcd_Init(RvLcd *dev, UINTPTR base, const RvLcdConfig *cfg)
{
    dev->base = base;
    dev->presents = 0;
    if (Xil_In32(base + RV_LCD_ID) != 0x52564C43u)          /* "RVLC" */
        return XST_DEVICE_NOT_FOUND;

    /* reset por hardware del panel (pin LCD_RST) */
    dev->ctrl = ((uint32_t)cfg->sck_half << 8) | 0x1;
    Xil_Out32(base + RV_LCD_CTRL, dev->ctrl);
    usleep(20000);
    Xil_Out32(base + RV_LCD_CTRL, dev->ctrl & ~0x1u);
    usleep(20000);
    Xil_Out32(base + RV_LCD_CTRL, dev->ctrl);
    usleep(120000);
    Xil_Out32(base + RV_LCD_OFFSET, ((uint32_t)cfg->y_off << 8) | cfg->x_off);

    /* secuencia de la ST7735S (la misma de la librería del laboratorio 10) */
    CMD(0xB1, 0x01, 0x2C, 0x2D);                             /* frecuencia de cuadro */
    CMD(0xB2, 0x01, 0x2C, 0x2D);
    CMD(0xB3, 0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D);
    CMD(0xB4, 0x07);                                         /* inversión de columna */
    CMD(0xC0, 0xA2, 0x02, 0x84);                             /* alimentación */
    CMD(0xC1, 0xC5);
    CMD(0xC2, 0x0A, 0x00);
    CMD(0xC3, 0x8A, 0x2A);
    CMD(0xC4, 0x8A, 0xEE);
    CMD(0xC5, 0x0E);                                         /* VCOM */
    CMD(0xE0, 0x0F, 0x1A, 0x0F, 0x18, 0x2F, 0x28, 0x20, 0x22,
              0x1F, 0x1B, 0x23, 0x37, 0x00, 0x07, 0x02, 0x10); /* gamma + */
    CMD(0xE1, 0x0F, 0x1B, 0x0F, 0x17, 0x33, 0x2C, 0x29, 0x2E,
              0x30, 0x30, 0x39, 0x3F, 0x00, 0x07, 0x03, 0x10); /* gamma - */
    CMD(0xF0, 0x01);
    CMD(0xF6, 0x00);
    CMD(0x3A, 0x05);                                         /* RGB565 */
    RvLcd_Command(dev, 0x36, &cfg->madctl, 1);               /* orientación + orden BGR */
    RvLcd_Command(dev, 0x11, NULL, 0);                       /* salir de sleep */
    usleep(120000);
    RvLcd_ClearGram(dev);                                    /* sin basura fuera de los 128x128 */
    RvLcd_Command(dev, 0x29, NULL, 0);                       /* encender */
    return XST_SUCCESS;
}

void RvLcd_SetSpeed(RvLcd *dev, int sck_half)
{
    if (sck_half < 1)
        sck_half = 1;
    dev->ctrl = (dev->ctrl & ~0xFF00u) | ((uint32_t)sck_half << 8);
    Xil_Out32(dev->base + RV_LCD_CTRL, dev->ctrl);
}

void RvLcd_SetOffset(RvLcd *dev, int x, int y)
{
    Xil_Out32(dev->base + RV_LCD_OFFSET, ((uint32_t)(y & 0xFF) << 8) | (uint32_t)(x & 0xFF));
}

/* La GRAM de la ST7735S es de 132x162: lo que queda fuera de la ventana de
 * 128x128 que escribe el IP mostraría ruido en los bordes. Se pinta de negro
 * una vez al arrancar, byte a byte por el registro CMD (~50 ms). */
void RvLcd_ClearGram(RvLcd *dev)
{
    static const uint8_t col[] = { 0, 0, 0, 131 }, row[] = { 0, 0, 0, 161 };
    RvLcd_Command(dev, 0x2A, col, 4);
    RvLcd_Command(dev, 0x2B, row, 4);
    lcd_byte(dev, LCD_DC_CMD, 0x2C);
    for (int i = 0; i < 132 * 162 * 2; i++)
        lcd_byte(dev, LCD_DC_DATA, 0x00);
    lcd_wait(dev);
}

int RvLcd_IsPending(const RvLcd *dev)
{
    return (Xil_In32(dev->base + RV_LCD_STATUS) & RV_LCD_ST_PENDING) != 0;
}

void RvLcd_WriteFrame(RvLcd *dev, const uint16_t *fb)
{
    /* 2 pixeles por palabra: el pixel 2i va en [15:0] (orden little-endian) */
    const uint32_t *src = (const uint32_t *)fb;
    volatile uint32_t *dst = (volatile uint32_t *)(dev->base + RV_LCD_FB);
    for (int i = 0; i < 128 * 128 / 2; i++)
        dst[i] = src[i];
}

void RvLcd_Present(RvLcd *dev)
{
    Xil_Out32(dev->base + RV_LCD_PRESENT, 1);
    dev->presents++;
}

void RvLcd_EnableIrq(RvLcd *dev, int on)
{
    dev->ctrl = on ? (dev->ctrl | 0x2u) : (dev->ctrl & ~0x2u);
    Xil_Out32(dev->base + RV_LCD_CTRL, dev->ctrl);
}

void RvLcd_AckIrq(RvLcd *dev)
{
    Xil_Out32(dev->base + RV_LCD_STATUS, RV_LCD_ST_DONE);
}

uint32_t RvLcd_FramesSent(const RvLcd *dev)
{
    return Xil_In32(dev->base + RV_LCD_STATUS) >> 16;
}

/* ================================================================ rv_adc */
int RvAdc_Init(RvAdc *dev, UINTPTR base, const RvAdcConfig *cfg)
{
    dev->base = base;
    if (Xil_In32(base + 0x0C) != 0x52564144u)                /* "RVAD" */
        return XST_DEVICE_NOT_FOUND;
    Xil_Out32(base + 0x00, ((uint32_t)cfg->cs_gap << 16) | ((uint32_t)cfg->sclk_half << 8) | 1);
    return XST_SUCCESS;
}

void RvAdc_ReadAll(const RvAdc *dev, uint16_t filt[8])
{
    for (int i = 0; i < 8; i++)
        filt[i] = (uint16_t)(Xil_In32(dev->base + 0x40 + 4 * i) & 0x3FF);
}

uint16_t RvAdc_MicP2P(const RvAdc *dev)
{
    return (uint16_t)(Xil_In32(dev->base + 0x08) & 0x3FF);
}

uint32_t RvAdc_Frames(const RvAdc *dev)
{
    return Xil_In32(dev->base + 0x04);
}

/* ================================================================ rv_audio */
#define AU_CTRL   0x00
#define AU_STATUS 0x04
#define AU_ID     0x08
#define AU_VOICE(v, reg) (0x10 + 0x10 * (v) + (reg))

int RvAudio_Init(RvAudio *dev, UINTPTR base, const RvAudioConfig *cfg)
{
    dev->base = base;
    if (Xil_In32(base + AU_ID) != 0x52564155u)               /* "RVAU" */
        return XST_DEVICE_NOT_FOUND;
    for (int v = 0; v < 4; v++)
        RvAudio_SetVoice(dev, v, 0, 0, 128, 0);
    RvAudio_Configure(dev, cfg);
    return XST_SUCCESS;
}

void RvAudio_Configure(RvAudio *dev, const RvAudioConfig *cfg)
{
    dev->cfg = *cfg;
    Xil_Out32(dev->base + AU_CTRL, ((uint32_t)cfg->master << 8) | (cfg->direct ? 0x2u : 0u) | 0x1u);
}

void RvAudio_SetVoice(RvAudio *dev, int v, uint32_t fw, uint8_t vol, uint8_t duty, uint8_t wave)
{
    Xil_Out32(dev->base + AU_VOICE(v, 0x0), fw);
    Xil_Out32(dev->base + AU_VOICE(v, 0x8), ((uint32_t)wave << 8) | duty);
    Xil_Out32(dev->base + AU_VOICE(v, 0x4), vol);
}

void RvAudio_Restart(RvAudio *dev, int v)
{
    Xil_Out32(dev->base + AU_VOICE(v, 0xC), 0);
}

int RvAudio_Muted(const RvAudio *dev)
{
    return Xil_In32(dev->base + AU_STATUS) & 0x1;
}

/* ================================================================ rv_rgb */
int RvRgb_Init(RvRgb *dev, UINTPTR base)
{
    dev->base = base;
    if (Xil_In32(base + 0x04) != 0x52564C44u)                /* "RVLD" */
        return XST_DEVICE_NOT_FOUND;
    RvRgb_Set(dev, 0, 0, 0);
    return XST_SUCCESS;
}

void RvRgb_Set(RvRgb *dev, uint8_t r, uint8_t g, uint8_t b)
{
    Xil_Out32(dev->base, ((uint32_t)r << 16) | ((uint32_t)g << 8) | b);
}
