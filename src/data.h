#pragma once

#include "data_str.h"

#define W_WIDTH 1280
#define W_HEIGHT 740
#define W_NAME "nodumi"
#define W_VER "0.01a"

#define MKI_VER_MAJOR '1'
#define MKI_VER_MINOR 'f'

// time is kept in units of 1 / UNIT_TPS seconds
#define UNIT_TPS 500

#define PEDAL_CONTROLLER 64
#define PEDAL_DOWN 64
// how long a note is taken to sound at most once its key is up
#define LONGEST_RING (10 * UNIT_TPS)
// zoom is shown and saved in pixels per 1 / ZOOM_TPS seconds, the time unit before UNIT_TPS
#define ZOOM_TPS 500

#define MIN_NOTE_IDX 21
#define MAX_NOTE_IDX 108
#define NOTE_RANGE 88
#define ITEM_HEIGHT 20
#define ITEM_WIDTH 128
#define MENU_MARGIN 10
#define MAIN_MENU_HEIGHT 19
#define COLOR_WIDTH 200
#define COLOR_HEIGHT 200
// stave positions of every midi key in any key signature, from middle C
#define MIN_STAVE_IDX -36
#define MAX_STAVE_IDX 40
#define MAX_HAND_RANGE 16

// least length of turns in DISPLAY_ORBIT, in half seconds
#define MIN_ORBIT_TURN 2
#define MAX_ORBIT_TURN 18

// levels of the background image, with gamma in hundredths
#define MIN_BLACK_LEVEL -255
#define MIN_GAMMA 10
#define MAX_GAMMA 1000

#define DEFAULT_FONT "YKLIGHT"
#define GLYPH_FONT "LELAND"
#define TEXT_SPACING 0

#define DEFAULT_SHADER "SH_DEFAULT"

#define FILTER_FILE_NAME "midi/mki"
#define FILTER_FILE "mid;midi;mki"
#define FILTER_IMAGE_NAME "image"
#define FILTER_IMAGE "png;jpeg;jpg"
#define FILTER_SAVE_NAME "mki"
#define FILTER_SAVE "mki"
#define FILTER_VIDEO_NAME "video"
#define FILTER_VIDEO "mp4;mkv"

#define SITE_LINK "https://iika.re/nodumi/"

#define TONIC_COUNT 12
#define KEY_COUNT 128


#define DEFAULT_TPQ 48
#define DEFAULT_TEMPO 180
#define LIVE_TPQ 960

#define DEG2RAD (static_cast<float>(M_PI) / 180.0f)

#define N_UNUSED(x) (void)x;
