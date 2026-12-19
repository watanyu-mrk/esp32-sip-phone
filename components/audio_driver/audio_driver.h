/*
 * Audio capture and playback for G.711 narrowband audio.
 *
 * Two hardware backends implement the same API, selected in Kconfig:
 *   - XIAO ESP32-S3 Sense: INMP441 I2S RX at 8 kHz on MIC_I2S_* (GPIO6/5/4),
 *     or the runtime hardware pins from config_manager; I2S standard TX at
 *     8 kHz, mono 16-bit, on I2S_BCLK/LRC/DOUT (GPIO8/9/7). The PDM mic path
 *     is gone; 32-bit slots with 24-bit data are converted to 16-bit PCM.
 *   - JC4827W543: INMP441 I2S RX at 16 kHz on GPIO6/7/15 decimated to 8 kHz,
 *     onboard amplifier I2S TX at 8 kHz on GPIO42/2/41.
 *
 * Common behaviour:
 *   - Capture and playback each run in a FreeRTOS task with a stream-buffer
 *     ring; every I2S read/write is bounded so SIP work cannot stall audio.
 *   - Software mic gain and speaker volume, plus a 1 Hz serial meter showing
 *     RMS and peak dBFS per stream.
 *   - audio_driver_init() creates both channels; audio_input_start() and
 *     audio_output_start() enable them.
 *
 * audio_driver_init() creates both channels; audio_input_start() and
 * audio_output_start() enable them. audio_read_pcm() waits at most 20 ms for a
 * frame, audio_write_pcm() never blocks and drops frames when the ring is full.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/* XIAO ESP32-S3 Sense wiring (legacy backend). */
#define I2S_DOUT 7
#define I2S_BCLK 8
#define I2S_LRC  9

/* INMP441 mic wiring: SCK, WS, SD. Tie INMP441 L/R to GND (left channel). */
#define MIC_I2S_BCLK 6
#define MIC_I2S_WS   5
#define MIC_I2S_SD   4

/* JC4827W543 wiring. INMP441 pins are free on this board; the amplifier pins
 * come from the project brief and still need schematic confirmation. */
#define INMP441_SCK 6
#define INMP441_WS  7
#define INMP441_SD  15

#define AMP_BCLK 42
#define AMP_LRC  2
#define AMP_DOUT 41

/* G.711 framing: 8 kHz mono, 20 ms packets. */
#define AUDIO_SAMPLE_RATE_HZ  8000
#define AUDIO_CHANNELS        1
#define AUDIO_BITS_PER_SAMPLE 16
#define AUDIO_PACKET_MS       20
#define AUDIO_FRAME_SAMPLES   ((AUDIO_SAMPLE_RATE_HZ / 1000) * AUDIO_PACKET_MS) /* 160 */
#define AUDIO_FRAME_BYTES     (AUDIO_FRAME_SAMPLES) /* G.711: one byte per sample */

#define AUDIO_RING_BUFFER_FRAMES  8
#define AUDIO_DEFAULT_MIC_GAIN_DB 0
#define AUDIO_DEFAULT_VOLUME      80

typedef enum {
    AUDIO_CODEC_PCMU = 0,
    AUDIO_CODEC_PCMA,
} audio_codec_t;

esp_err_t audio_driver_init(void);

/* Capture path (INMP441 I2S -> PCM) */
esp_err_t audio_input_start(void);
esp_err_t audio_input_stop(void);

/* Playback path (PCM -> I2S) */
esp_err_t audio_output_start(void);
esp_err_t audio_output_stop(void);

/* Reads up to max_samples mono samples at AUDIO_SAMPLE_RATE_HZ. */
esp_err_t audio_read_pcm(int16_t *samples, size_t max_samples, size_t *samples_read);

/* Writes mono samples to the I2S output ring buffer without blocking. */
esp_err_t audio_write_pcm(const int16_t *samples, size_t sample_count);

esp_err_t audio_set_mic_gain_db(int8_t gain_db);
esp_err_t audio_set_volume(uint8_t volume_0_100);

/* Diagnostics for the serial log / web dashboard. */
esp_err_t audio_get_buffer_stats(uint32_t *underruns, uint32_t *overruns);
