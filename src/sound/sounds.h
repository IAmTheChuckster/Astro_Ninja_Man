/* Facts about the game's sounds shared by the converter and the board code. */
#ifndef SOUNDS_H
#define SOUNDS_H
#define SOUNDS             40
#define SOUND_FIRST_EFFECT 19
#define SOUND_LOOPS(n)     ((n) >= 2 && (n) <= 11)
/* Recordings: a song n is 2n (intro) and 2n+1 (loop); an effect is 2n (first
 * effect track) and 2n+1 (second). */
/* A looping song is started by a sequence, one for each channel its intro can be
 * on. The loop goes to the next channel. */
#define SOUND_SONG_CHANNELS 3     /* channels 0-2 */
#define SOUND_SEQUENCE(n, channel) (((n) - 2) * SOUND_SONG_CHANNELS + (channel))
#define SOUND_MIN_INTRO    150    /* slots of 2 ms */
#define SOUND_GAIN         1.8    /* loudest song peaks just below full scale */
#endif
