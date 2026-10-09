/*
 * sensors.c - Sensores I2C de la booster (AXI IIC a 400 kHz).
 *
 * OPT3001 (luz, 0x44): se configuran 3 registros
 *   0x01 CONFIG  = 0xC601: rango automático, 100 ms, conversión continua,
 *                  comparación con histéresis y 2 fallas antes de avisar.
 *   0x02 LOW     y 0x03 HIGH: umbrales de noche/día. Al cruzarlos el pin INT
 *                  cambia y genera la interrupción del GPIO (actividad AO2).
 * TMP006 (temperatura, 0x40): se configura 1 registro
 *   0x02 CONFIG  = 0x7500: continuo, 4 promedios (1 conversión/s) y pin DRDY
 *                  habilitado: avisa por interrupción cuando hay dato nuevo.
 *   (en 2024 este registro se escribía en dos transacciones separadas y la
 *    configuración nunca se aplicaba).
 */
#include "platform/zynq/sensors.h"

#include "xiic_l.h"
#include "xil_printf.h"

#define OPT_ADDR 0x44
#define TMP_ADDR 0x40

static UINTPTR iic_base;

static int reg_write16(uint8_t addr, uint8_t reg, uint16_t value)
{
    uint8_t buf[3] = { reg, (uint8_t)(value >> 8), (uint8_t)value };
    return XIic_Send(iic_base, addr, buf, 3, XIIC_STOP) == 3 ? 0 : -1;
}

static int reg_read16(uint8_t addr, uint8_t reg, uint16_t *value)
{
    uint8_t buf[2] = { reg, 0 };
    if (XIic_Send(iic_base, addr, buf, 1, XIIC_REPEATED_START) != 1)
        return -1;
    if (XIic_Recv(iic_base, addr, buf, 2, XIIC_STOP) != 2)
        return -1;
    *value = (uint16_t)((buf[0] << 8) | buf[1]);
    return 0;
}

/* lux -> formato del OPT3001: lux = 0.01 * 2^E * M (M de 12 bits) */
static uint16_t opt_encode(int lux)
{
    uint32_t m = (uint32_t)lux * 100;
    uint16_t e = 0;
    while (m > 0x0FFF && e < 11) {
        m >>= 1;
        e++;
    }
    return (uint16_t)((e << 12) | (m & 0x0FFF));
}

int sensors_init(UINTPTR base, int low_lux, int high_lux)
{
    uint16_t id;
    int ok = 0;
    iic_base = base;

    if (reg_read16(OPT_ADDR, 0x7E, &id) == 0 && id == 0x5449) {   /* "TI" */
        reg_write16(OPT_ADDR, 0x01, 0xC601);
        sensors_set_light_thresholds(low_lux, high_lux);
        ok |= 1;
    } else {
        xil_printf("OPT3001 no responde\r\n");
    }
    if (reg_read16(TMP_ADDR, 0xFE, &id) == 0 && id == 0x5449) {
        reg_write16(TMP_ADDR, 0x02, 0x7500);
        ok |= 2;
    } else {
        xil_printf("TMP006 no responde\r\n");
    }
    return ok;
}

void sensors_set_light_thresholds(int low_lux, int high_lux)
{
    reg_write16(OPT_ADDR, 0x02, opt_encode(low_lux));
    reg_write16(OPT_ADDR, 0x03, opt_encode(high_lux));
}

int sensors_read_lux(int *lux)
{
    uint16_t raw;
    if (reg_read16(OPT_ADDR, 0x00, &raw) != 0)
        return -1;
    uint32_t e = raw >> 12, m = raw & 0x0FFF;
    *lux = (int)(((m << e) + 50) / 100);                 /* 0.01 * 2^E * M */
    return 0;
}

int sensors_read_temp(int *temp_c10)
{
    uint16_t raw;
    if (reg_read16(TMP_ADDR, 0x01, &raw) != 0)
        return -1;
    int16_t t = (int16_t)raw >> 2;                       /* 14 bits, 1/32 °C */
    *temp_c10 = t * 10 / 32;
    uint16_t v;
    reg_read16(TMP_ADDR, 0x00, &v);                      /* leerlo libera DRDY */
    return 0;
}
