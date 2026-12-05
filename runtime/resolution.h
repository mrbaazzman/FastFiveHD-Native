#ifndef FASTFIVE_RESOLUTION_H
#define FASTFIVE_RESOLUTION_H

#define FASTFIVE_DEFAULT_W 1920
#define FASTFIVE_DEFAULT_H 1080

void res_init_default(int *w_out, int *h_out);
void res_set(int w, int h);
int  res_width(void);
int  res_height(void);
int  res_wants_fullscreen(void);

typedef struct Fast5Resolution {
    int design_w;
    int design_h;
    int frame_w;
    int frame_h;
    int fill;
    int crop;
    int engine_native;
    int ui_native_2d;
    double sx;
    double sy;
    double ox;
    double oy;
} Fast5Resolution;

extern Fast5Resolution g_resolution;

void fast5_resolution_setup(int design_w, int design_h, int frame_w, int frame_h,
                            int fill, int engine_native, int ui_native_2d, int crop);
void fast5_resolution_update_frame(int frame_w, int frame_h);
void fast5_resolution_fit_rect(int *x, int *y, int *w, int *h);
void fast5_resolution_to_frame(double dx, double dy, double *fx, double *fy);
void fast5_resolution_to_design(double fx, double fy, double *dx, double *dy);

#endif /* FASTFIVE_RESOLUTION_H */
