#ifndef FASTFIVE_MOVIE_H
#define FASTFIVE_MOVIE_H

/* Play an MP4/M4V intro movie over the active ANGLE GLES2 context using Media Foundation.
 * Returns 1 when playback completes or is skipped by the user, 0 if skipped/unavailable. */
int movie_play_mp4(const char *path);

#endif /* FASTFIVE_MOVIE_H */
