#include <math.h>
#include "ibm.h"
#include "pit.h"
#include "video.h"
#include "sound.h"
#include "sound_speaker.h"
#include "filters.h"

int speakon;
int ppispeakon;

int speaker_mute = 0;

#define SPEAKER_FREQ 1193182        /*Same as PIT*/
#define SPEAKER_LOWPASS_CUTOFF 6000 /*Arbitary - some kind of lowpass is needed for downsampling PWM to work*/

#define FREQ_ADJ ((double)SPEAKER_FREQ / 48000.0)
//#define SPEAKER_BUF_LEN ((int)(MAXSOUNDBUFLEN*(FREQ_ADJ+1) * 2))
#define SPEAKER_BUF_LEN 0x40000

static int16_t speaker_buffer[SPEAKER_BUF_LEN];
static int speaker_pos = 0;
#define SPEAKER_RP_INC (((double)SPEAKER_FREQ / 48000.0) * 4096.0)
static uint32_t speaker_rp = 0;
static int speaker_buf_count = 0;

int speaker_enable = 0;

#define MAX_SILENT_FRAMES 3
static int speaker_silent_frames = 0;
static int speaker_last_val = 0;

double speaker_ACoef[3];
double speaker_BCoef[3];

void speaker_update() {
        int64_t sound_poll_remaining;
        uint32_t write_pos;
        int16_t val;

        sound_poll_remaining = get_sound_poll_timer_remaining();
        if (sound_poll_remaining < 0)
                sound_poll_remaining = 0;

        write_pos = (speaker_buf_count * FREQ_ADJ * sound_buf_len_al) + (sound_pos_global * FREQ_ADJ) + (sound_poll_remaining / PITCONST);

        val = !(speaker_enable && speakon) ? 0x1400 : 0;

        if ((write_pos - speaker_pos) >= (1u << 31))
                return;

        if (val == speaker_last_val && speaker_silent_frames >= MAX_SILENT_FRAMES) {
                /*Speaker has been silent for a while. Just copy the last value rather than running the expensive filter*/
                val = speaker_buffer[(speaker_pos - 1) & (SPEAKER_BUF_LEN-1)];
                for (; speaker_pos != write_pos; speaker_pos++)
                        speaker_buffer[speaker_pos & (SPEAKER_BUF_LEN-1)] = val;
        } else {
                if (val != speaker_last_val) {
                        speaker_silent_frames = 0;
                        speaker_last_val = val;
                }

                for (; speaker_pos != write_pos; speaker_pos++)
                        speaker_buffer[speaker_pos & (SPEAKER_BUF_LEN-1)] = iir_speaker(val);
        }
}

static void speaker_get_buffer(int32_t *buffer, int len, void *p) {
        int c;

        speaker_update();

        if (!speaker_mute) {
                for (c = 0; c < len * 2; c += 2) {
                        int sample = speaker_buffer[speaker_rp >> 12] * (0x1000 - (speaker_rp & 0xfff));
                        sample += speaker_buffer[((speaker_rp >> 12) + 1) & (SPEAKER_BUF_LEN-1)] * (speaker_rp & 0xfff);

                        buffer[c]   += sample >> 12;
                        buffer[c+1] += sample >> 12;

                        speaker_rp += SPEAKER_RP_INC;
                        if (speaker_rp >= SPEAKER_BUF_LEN * 4096)
                                speaker_rp -= SPEAKER_BUF_LEN * 4096;
                }
        } else {
                speaker_rp += SPEAKER_RP_INC * len;
                if (speaker_rp >= SPEAKER_BUF_LEN * 4096)
                        speaker_rp -= SPEAKER_BUF_LEN * 4096;

        }

        speaker_buf_count++;
        speaker_silent_frames++;
        if (speaker_silent_frames > MAX_SILENT_FRAMES)
                speaker_silent_frames = MAX_SILENT_FRAMES;
}

static void iir_gen_coefficients(const int samplerate, const double cutoff, double* const ax, double* const by)
{
	double ff = cutoff/samplerate;
	const double ita = 1.0 / tan(M_PI*ff);
	const double q = sqrt(2.0);

	ax[0] = 1.0 / (1.0 + q*ita + ita*ita);
	ax[1]= 2*ax[0];
	ax[2]= ax[0];
	by[0] = 1.0;
	by[1] = -(2.0 * (ita*ita - 1.0) * ax[0]);
	by[2] = (1.0 - q*ita + ita*ita) * ax[0];
}


void speaker_init() {
        iir_gen_coefficients(SPEAKER_FREQ, SPEAKER_LOWPASS_CUTOFF, speaker_ACoef, speaker_BCoef);

        sound_add_handler(speaker_get_buffer, NULL);
        speaker_mute = 0;
        speaker_rp = 0;
        speaker_pos = 0;
        speaker_buf_count = 0;
        speaker_silent_frames = 0;

        memset(speaker_buffer, 0, sizeof(speaker_buffer));
}
