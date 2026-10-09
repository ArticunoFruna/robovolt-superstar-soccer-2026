/*
 * hal_host.c - Implementación de hal.h para el PC (pruebas sin la Zybo).
 *
 *  - hal_present() guarda cuadros como PPM (luego se convierten a PNG/video).
 *  - El audio usa un modelo del IP rv_audio (mismas fórmulas que el VHDL) y
 *    escribe un WAV de 48 kHz con lo que sonaría en el buzzer.
 *  - La "tarjeta SD" es una carpeta del PC (por defecto RoboVolt2026/sd).
 */
#include "host.h"

#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "hal/hal.h"

HostState host;

/* ------------------------------------------------------------------ tiempo */
uint32_t hal_millis(void)
{
    return host.ms;
}

uint32_t hal_micros(void)
{
    return host.ms * 1000;
}

/* ------------------------------------------------------------------ pantalla */
static void write_ppm(const char *path, const uint16_t *fb)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n128 128\n255\n");
    for (int i = 0; i < 128 * 128; i++) {
        uint16_t c = fb[i];
        unsigned char rgb[3] = { (unsigned char)(((c >> 11) & 31) * 255 / 31),
                                 (unsigned char)(((c >> 5) & 63) * 255 / 63),
                                 (unsigned char)((c & 31) * 255 / 31) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

uint32_t hal_present(const uint16_t *fb)
{
    host.presented++;
    memcpy(host.last_frame, fb, sizeof(host.last_frame));
    if (host.dump_every && host.frame % host.dump_every == 0) {
        char path[512];
        snprintf(path, sizeof(path), "%s/f%06u.ppm", host.out_dir, host.dump_index++);
        write_ppm(path, fb);
    }
    return host.presented;
}

void host_snapshot(const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", host.out_dir, name);
    write_ppm(path, host.last_frame);
}

void hal_lcd_set_speed(int sck_half) { host.lcd_speed = sck_half; }
void hal_lcd_set_bgr(int bgr)         { (void)bgr; }
void hal_lcd_set_offset(int x, int y) { (void)x; (void)y; }
int  hal_lcd_get_speed(void)         { return host.lcd_speed; }

/* ------------------------------------------------------------------ entradas */
void hal_read_raw(RawInput *raw)
{
    *raw = host.raw;
}

void hal_sensors_poll(Sensors *s)
{
    *s = host.sens;
}

void hal_light_thresholds(int low, int high)
{
    (void)low;
    (void)high;
}

/* ------------------------------------------------------------------ modelo de audio */
typedef struct {
    uint32_t freq[4];
    uint8_t vol[4], duty[4], wave[4];
    uint32_t phase[4];
    uint16_t lfsr;
    uint8_t master;
    int direct;
} Apu;

static Apu apu = { .lfsr = 1, .master = 255 };
static void (*tick_fn)(void);
static FILE *wav;
static uint32_t wav_samples;

void hal_audio_voice(int v, uint32_t fw, uint8_t vol, uint8_t duty, uint8_t wave)
{
    apu.freq[v] = fw;
    apu.vol[v] = vol;
    apu.duty[v] = duty;
    apu.wave[v] = wave;
}

void hal_audio_restart(int v)        { apu.phase[v] = 0; }
void hal_audio_master(uint8_t m, int direct) { apu.master = m; apu.direct = direct; }
void hal_audio_set_tick(void (*t)(void)) { tick_fn = t; }

/* mismo cálculo que rv_audio_core.vhd (sin el PWM, que el buzzer promedia) */
static int apu_level(void)
{
    uint32_t sum = 0;
    int pulse_any = 0;
    for (int i = 0; i < 3; i++) {
        uint8_t top = apu.phase[i] >> 24, amp;
        if (apu.wave[i] == 1)
            amp = (apu.phase[i] & 0x80000000u) ? (uint8_t)~(apu.phase[i] >> 23) : (uint8_t)(apu.phase[i] >> 23);
        else if (apu.wave[i] == 2)
            amp = top;
        else
            amp = top < apu.duty[i] ? 255 : 0;
        if (apu.wave[i] == 0 && top < apu.duty[i] && apu.vol[i])
            pulse_any = 1;
        sum += ((uint32_t)amp * apu.vol[i] + amp + apu.vol[i]) >> 8;
    }
    uint8_t namp = (apu.lfsr & 1) ? 0 : 255;
    sum += ((uint32_t)namp * apu.vol[3] + namp + apu.vol[3]) >> 8;
    if (apu.master == 0)
        return 0;
    if (apu.direct)
        return pulse_any ? 255 : 0;
    uint32_t scaled = (sum * apu.master) >> 8;
    return scaled > 255 ? 255 : (int)scaled;
}

static void apu_advance(double cycles)
{
    for (int i = 0; i < 3; i++)
        apu.phase[i] += (uint32_t)((double)apu.freq[i] * cycles);
    uint64_t acc = (uint64_t)apu.phase[3] + (uint64_t)((double)apu.freq[3] * cycles);
    uint32_t steps = (uint32_t)(acc >> 32);
    apu.phase[3] = (uint32_t)acc;
    while (steps--) {
        int short_mode = apu.duty[3] & 1;
        int fb = (apu.lfsr ^ (apu.lfsr >> (short_mode ? 6 : 1))) & 1;
        apu.lfsr = (uint16_t)((apu.lfsr >> 1) | (fb << 14));
    }
}

void host_audio_open(const char *path)
{
    wav = fopen(path, "wb");
    if (wav)
        fwrite("RIFF\0\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x80\xBB\0\0\0\x77\1\0\2\0\x10\0data\0\0\0\0", 1, 44, wav);
}

void host_audio_close(void)
{
    if (!wav)
        return;
    uint32_t data = wav_samples * 2, riff = data + 36;
    fseek(wav, 4, SEEK_SET);
    fwrite(&riff, 4, 1, wav);
    fseek(wav, 40, SEEK_SET);
    fwrite(&data, 4, 1, wav);
    fclose(wav);
    wav = NULL;
}

/* avanza 1 ms: tick del secuenciador + 48 muestras (con 4x de sobremuestreo) */
void host_audio_ms(void)
{
    if (tick_fn)
        tick_fn();
    static double dc;
    for (int s = 0; s < 48; s++) {
        int acc = 0;
        for (int k = 0; k < 4; k++) {
            acc += apu_level();
            apu_advance(100e6 / 192000.0);
        }
        double v = acc / (4.0 * 255.0);
        dc += (v - dc) * 0.0005;                    /* quita la continua */
        int sample = (int)((v - dc) * 26000.0);
        if (sample > 32767) sample = 32767;
        if (sample < -32768) sample = -32768;
        int16_t out = (int16_t)sample;
        if (wav) {
            fwrite(&out, 2, 1, wav);
            wav_samples++;
        }
    }
    host.ms++;
}

/* ------------------------------------------------------------------ LED */
void hal_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    host.led[0] = r;
    host.led[1] = g;
    host.led[2] = b;
}

/* ------------------------------------------------------------------ "SD" */
static void map_path(const char *path, char *out, size_t n)
{
    if (strncmp(path, "0:/", 3) == 0)
        path += 3;
    snprintf(out, n, "%s/%s", host.sd_dir, path);
}

int hal_fs_ok(void)
{
    struct stat st;
    return host.sd_dir[0] && stat(host.sd_dir, &st) == 0;
}

int hal_file_read(const char *path, void *buf, uint32_t max, uint32_t *len)
{
    char p[512];
    map_path(path, p, sizeof(p));
    FILE *f = fopen(p, "rb");
    if (!f)
        return -1;
    *len = (uint32_t)fread(buf, 1, max, f);
    fclose(f);
    return 0;
}

int hal_file_write(const char *path, const void *buf, uint32_t len)
{
    char p[512];
    if (host.read_only_sd)
        return 0;
    map_path(path, p, sizeof(p));
    FILE *f = fopen(p, "wb");
    if (!f)
        return -1;
    fwrite(buf, 1, len, f);
    fclose(f);
    return 0;
}

static int cmp_names(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

int hal_dir_list(const char *dir, const char *ext, char names[][40], int max)
{
    char p[512];
    map_path(dir, p, sizeof(p));
    DIR *d = opendir(p);
    if (!d)
        return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        const char *dot = strrchr(e->d_name, '.');
        if (dot && strcasecmp(dot + 1, ext) == 0)
            snprintf(names[n++], 40, "%s", e->d_name);
    }
    closedir(d);
    qsort(names, (size_t)n, 40, cmp_names);
    return n;
}

/* ------------------------------------------------------------------ consola */
int hal_uart_getc(void)
{
    return -1;
}

void hal_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

void hal_irq_disable(void) {}
void hal_irq_enable(void) {}
