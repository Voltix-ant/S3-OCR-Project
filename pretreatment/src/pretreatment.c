#include "pretreatment.h"

Uint32 get_pixel(SDL_Surface *surface, int x, int y)
{
    // Get pixel at coordinates (x, y) of surface.

    if (!surface)
    {
        printf("Error: getting pixel from NULL surface\n");
        return 1;
    }
    else if (surface->format->BytesPerPixel != 4)
    {
        printf("Error: invalid image encoding (must be 4 bytes per pixel)\n");
        return 1;
    }

    Uint32 *pixels_in_32 = (Uint32 *)surface->pixels;
    return pixels_in_32[y * (surface->pitch / 4) + x];
}


int set_pixel(SDL_Surface *surface, int x, int y, Uint32 pixel)
{
    // Set new pixel at coordinates (x, y) of surface.

    if (!surface)
    {
        printf("Error: setting pixel of NULL surface\n");
        return 1;
    }
    else if (surface->format->BytesPerPixel != 4)
    {
        printf("Error: invalid image encoding (must be 4 bytes per pixel)\n");
        return 1;
    }

    Uint32 *pixels_in_32 = (Uint32 *)surface->pixels;
    pixels_in_32[y * (surface->pitch / 4) + x] = pixel;

    return 0;
}


int grayscale(SDL_Surface *surface)
{
    // Converts an image (surface) into grayscale.

	if (!surface) return 0;
	else if (surface->format->BytesPerPixel != 4)
    {
        printf("Error: invalid image encoding (must be 4 bytes per pixel)\n");
        return 1;
    }

	for (int y = 0; y < surface->h; y++)
	{
		for (int x = 0; x < surface->w; x++)
		{
			Uint32 curpixel = get_pixel(surface, x, y);
			Uint8 r, g, b;
			SDL_GetRGB(curpixel, surface->format, &r, &g, &b);

			Uint8 min_c = r < g ? (r < b ? r : b) : (g < b ? g : b);
            Uint8 luma = (Uint8)(0.299 * r + 0.587 * g + 0.114 * b);
            Uint8 gray = (Uint8)((luma + min_c) / 2);

			Uint32 new_pixel = SDL_MapRGB(surface->format, gray, gray, gray);
			set_pixel(surface, x, y, new_pixel);
		}
	}

    return 0;
}


int adaptive_threshold(SDL_Surface *surface)
{
    // Converts a grayscale image into black and white.
    // Uses adaptive thresholding ("integral image") to binarize and denoise
    // the resulting surface.

    if (!surface) return 1;
    else if (surface->format->BytesPerPixel != 4)
    {
        printf("Error: invalid image encoding (must be 4 bytes per pixel)\n");
        return 1;
    }

    int w = surface->w;
    int h = surface->h;

    uint64_t *intimg = malloc(w * h * sizeof(uint64_t));
    if (!intimg) return 1;

    // Integral image algorithm
    for (int y = 0; y < h; y++)
    {
        uint64_t sum = 0;
        for (int x = 0; x < w; x++)
        {
            Uint32 curpixel = get_pixel(surface, x, y);
            
            Uint8 r, g, b;
            SDL_GetRGB(curpixel, surface->format, &r, &g, &b);

            sum += r;
            if (y == 0) intimg[x + y * w] = sum;
            else intimg[x + y * w] = intimg[x + (y - 1) * w] + sum;
        }
    }

    // Adaptive threshold application
    int half_zone = w / 32;
    Uint32 white = SDL_MapRGB(surface->format, 255, 255, 255);
    Uint32 black = SDL_MapRGB(surface->format, 0, 0, 0);

    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            int x1, y1, x2, y2;

            if (x > half_zone) x1 = x - half_zone;
            else x1 = 0;

            if (x + half_zone < w - 1) x2 = x + half_zone;
            else x2 = w - 1;

            if (y > half_zone) y1 = y - half_zone;
            else y1 = 0;

            if (y + half_zone < h - 1) y2 = y + half_zone;
            else y2 = h - 1;

            int count = (x2 - x1 + 1) * (y2 - y1 + 1);
            uint64_t sum = intimg[y2 * w + x2];

            if (x1 > 0 && y1 > 0) sum += intimg[(x1 - 1) + w * (y1 - 1)];
            if (y1 > 0) sum -= intimg[x2 + w * (y1 - 1)];
            if (x1 > 0) sum -= intimg[y2 * w + (x1 - 1)];

            Uint32 curpixel = get_pixel(surface, x, y);
            Uint8 r, g, b;
            SDL_GetRGB(curpixel, surface->format, &r, &g, &b);

            double local_mean = (double)sum / count;
            double min_contrast = 25.0;

            if (r < local_mean * 0.88 && (local_mean - r) >= min_contrast)
            {
                set_pixel(surface, x, y, black);
            }
            else set_pixel(surface, x, y, white);
        }
    }

    free(intimg);
    return 0;
}

static void rgb_at(SDL_Surface *s, int x, int y, double out[3]) {
    /* Writes the color of the pixel (x, y) of s in out (r, g, b).
    Pixels outside of the image are white. s must be in ARGB8888. */
    if (x < 0 || y < 0 || x >= s->w || y >= s->h) {
        out[0] = out[1] = out[2] = 255.0;
        return;
    }
    Uint32 px = *((Uint32 *)((Uint8 *)s->pixels + y * s->pitch) + x);
    Uint8 r, g, b, a;
    SDL_GetRGBA(px, s->format, &r, &g, &b, &a);
    out[0] = r;
    out[1] = g;
    out[2] = b;
}

SDL_Surface *rotate_surface(SDL_Surface *src, double angle_deg) {
    /* Rotates the surface by angle_deg (clockwise for a positive angle).
    Works with any pixel format, in color or grey levels : the colors are
    interpolated (bilinear) on each channel. The returned surface is bigger
    than the given one to keep all the image, the uncovered parts are white.
    The result is in ARGB8888. */
    if (!src)
        return NULL;

    // work on a copy in a known format, whatever the format of src
    SDL_Surface *in = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ARGB8888, 0);
    if (!in)
        return NULL;

    double a = angle_deg * 3.14159265358979323846 / 180.0;
    double c = cos(a), s = sin(a);
    int w = in->w, h = in->h;
    int nw = (int)ceil(fabs(w * c) + fabs(h * s));
    int nh = (int)ceil(fabs(w * s) + fabs(h * c));

    SDL_Surface *dst = SDL_CreateRGBSurfaceWithFormat(
            0, nw, nh, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!dst) {
        SDL_FreeSurface(in);
        return NULL;
    }

    double cx = w / 2.0, cy = h / 2.0, ncx = nw / 2.0, ncy = nh / 2.0;

    if (SDL_MUSTLOCK(in)) SDL_LockSurface(in);
    if (SDL_MUSTLOCK(dst)) SDL_LockSurface(dst);

    for (int y = 0; y < nh; y++) {
        Uint32 *row = (Uint32 *)((Uint8 *)dst->pixels + y * dst->pitch);
        for (int x = 0; x < nw; x++) {
            // inverted rotation : destination pixel -> source pixel
            double dx = x + 0.5 - ncx, dy = y + 0.5 - ncy;
            double sx = cx + dx * c + dy * s - 0.5;
            double sy = cy - dx * s + dy * c - 0.5;

            int x0 = (int)floor(sx), y0 = (int)floor(sy);
            double fx = sx - x0, fy = sy - y0;

            double p00[3], p10[3], p01[3], p11[3];
            rgb_at(in, x0,     y0,     p00);
            rgb_at(in, x0 + 1, y0,     p10);
            rgb_at(in, x0,     y0 + 1, p01);
            rgb_at(in, x0 + 1, y0 + 1, p11);

            Uint8 col[3];
            for (int k = 0; k < 3; k++) {
                double v = p00[k] * (1 - fx) * (1 - fy)
                         + p10[k] * fx       * (1 - fy)
                         + p01[k] * (1 - fx) * fy
                         + p11[k] * fx       * fy;
                if (v < 0) v = 0;
                if (v > 255) v = 255;
                col[k] = (Uint8)(v + 0.5);
            }
            row[x] = SDL_MapRGB(dst->format, col[0], col[1], col[2]);
        }
    }

    if (SDL_MUSTLOCK(dst)) SDL_UnlockSurface(dst);
    if (SDL_MUSTLOCK(in)) SDL_UnlockSurface(in);
    SDL_FreeSurface(in);
    return dst;
}

struct matrix *surface_to_matrix(SDL_Surface *s) {
    struct matrix *mat = malloc(sizeof(struct matrix));
    if (!mat)
        errx(1, "img_to_matrix : Couldn't allocate memory");
    mat->width = s->w;
    mat->height = s->h;
    mat->data = malloc(mat->height*sizeof(char *));
    if (!mat->data)
        errx(1, "img_to_matrix : Couldn't allocate memory");
    
    SDL_LockSurface(s);
    for (int y = 0; y < s->h; y++) {
        mat->data[y] = malloc(mat->width*sizeof(unsigned char));
        if (!mat->data[y])
            errx(1, "img_to_matrix : Couldn't allocate memory");
        for (int x = 0; x < s->w; x++) {
            Uint8 r, g, b, a;
            SDL_GetRGBA(get_pixel(s, x, y), s->format, &r, &g, &b, &a);
            mat->data[y][x] = r;
        }
    }
    SDL_UnlockSurface(s);
    return mat;
}

// FILTERS

int gaussian_blur(SDL_Surface *surface)
{
    /*
    Applies a small blurring algorithm with a 3-pixel radius gaussian kernel
    for level 2 images.

    Kernel weights (pixel per pixel):

        1 2 1
        2 4 2
        1 2 1
    
    Returns 0 on success, 1 otherwise.
    */

    if (!surface) return 1;

    int w = surface->w;
    int h = surface->h;

    SDL_Surface *copy = SDL_ConvertSurfaceFormat(
        surface,
        surface->format->format,
        0
    );
    if (!copy) return 1;

    for (int y = 1; y < h-1; y++)
    {
        for (int x = 1; x < w-1; x++)
        {
            int sum = 0;

            // Top line
            sum += ((get_pixel(copy, x - 1, y - 1) >> 16) & 0xFF) * 1;
            sum += ((get_pixel(copy, x, y - 1) >> 16) & 0xFF) * 2;
            sum += ((get_pixel(copy, x + 1, y - 1) >> 16) & 0xFF) * 1;

            // Middle line
            sum += ((get_pixel(copy, x - 1, y) >> 16) & 0xFF) * 2;
            sum += ((get_pixel(copy, x, y) >> 16) & 0xFF) * 4;
            sum += ((get_pixel(copy, x + 1, y) >> 16) & 0xFF) * 2;

            // Bottom line
            sum += ((get_pixel(copy, x - 1, y + 1) >> 16) & 0xFF) * 1;
            sum += ((get_pixel(copy, x, y + 1) >> 16) & 0xFF) * 2;
            sum += ((get_pixel(copy, x + 1, y + 1) >> 16) & 0xFF) * 1;

            Uint8 res = (Uint8)(sum/16);
            set_pixel(
                surface,
                x,
                y,
                SDL_MapRGB(surface->format, res, res, res)
            );
        }
    }

    SDL_FreeSurface(copy);
    return 0;
}

static int is_white(SDL_Surface *surface, int x, int y)
{
    // Checks if the pixel at position (x,y) in the surface is white.
    // Returns 1 if it is white, 0 otherwise.
    return ((get_pixel(surface, x, y) >> 16) & 0xFF) >= 128;
}

int denoise_binarized(SDL_Surface *surface)
{
    /*
    Uses a BFS algorithm to run through the image and reach every connected
    component made of black pixels and removes speckles, grid borders, isolated
    line segments and grid intersections based on area, bounding box dimensions
    and density.

    Returns 0 on success and 1 otherwise.
    */
    if (!surface || surface->format->BytesPerPixel != 4) return 1;

    int w = surface->w;
    int h = surface->h;
    int n = w * h;

    int min_area = (w * h) / 40000;
    if (min_area < 12) min_area = 12;

    uint8_t *visited = calloc(n, sizeof(uint8_t));
    if (!visited) return 1;
    int *queue = malloc(n * sizeof(int));
    if (!queue)
    {
        free(visited);
        return 1;
    }

    Uint32 white = SDL_MapRGB(surface->format, 255, 255, 255);
    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            int start = y * w + x;
            if (visited[start] || is_white(surface, x, y)) continue;
            int head = 0, tail = 0;
            queue[tail++] = start;
            visited[start] = 1;
            int min_x = x;
            int max_x = x;
            int min_y = y;
            int max_y = y;

            while (head < tail)
            {
                int cur = queue[head++];
                int cx = cur % w;
                int cy = cur / w;
                if (cx < min_x) min_x = cx;
                if (cx > max_x) max_x = cx;
                if (cy < min_y) min_y = cy;
                if (cy > max_y) max_y = cy;

                for (int dy = -1; dy <= 1; dy++)
                {
                    for (int dx = -1; dx <= 1; dx++)
                    {
                        int nx = cx + dx, ny = cy + dy;
                        if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                        int idx = ny * w + nx;
                        if (!visited[idx] && !is_white(surface, nx, ny))
                        {
                            visited[idx] = 1;
                            queue[tail++] = idx;
                        }
                    }
                }
            }

            int bw = max_x - min_x + 1;
            int bh = max_y - min_y + 1;
            double density = (double)tail / (bw * bh);

            int is_speckle = tail < 18;
            int is_grid_frame = (bw > w / 4) || (bh > h / 4);
            int is_horiz_dash = (bw > 2.2 * bh && bh <= 10);
            int is_vert_dash = (bw <= 3 && bh > 3.5 * bw && tail < 2.2 * bh) ||
                                (bh > 2.2 * bw && bw <= 12 && density < 0.42);
            int is_intersection = (bw > 8 && bh > 8 && density < 0.15);

            if (is_speckle || is_grid_frame || is_horiz_dash ||
                is_vert_dash || is_intersection)
            {
                for (int i = 0; i < tail; i++)
                {
                    int idx = queue[i];
                    set_pixel(surface, idx % w, idx / w, white);
                }
            }
        }
    }

    free(visited);
    free(queue);
    return 0;
}
