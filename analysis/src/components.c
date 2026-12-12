#include "components.h"

void box_list_add(struct box_list *l, struct box b) {
    if (l->count == l->capacity) {
        size_t nc = l->capacity == 0 ? 64 : l->capacity * 2;
        struct box *ni = realloc(l->items, nc * sizeof(struct box));
        if (!ni)
            errx(1, "box_list_add : Could not allocate memory");
        l->items = ni;
        l->capacity = nc;
    }
    l->items[l->count++] = b;
}

void destroy_box_list(struct box_list *l) {
    if (l) {
        free(l->items);
        free(l);
    }
}

struct box_list *find_components(struct matrix *m,
                                 int rx1, int ry1, int rx2, int ry2) {
    /*Returns the bounding boxes of all the connected components of black
    px (8-connectivity) inside the region given. Coordinates are absolute.*/
    int w = rx2 - rx1 + 1;
    int h = ry2 - ry1 + 1;
    unsigned char *visited = calloc((size_t)w * h, sizeof(unsigned char));
    // each px is pushed at most once, so w*h entries are enough
    int *stack = malloc((size_t)w * h * sizeof(int));
    struct box_list *res = calloc(1, sizeof(struct box_list));
    if (!visited || !stack || !res)
        errx(1, "find_components : Could not allocate memory");

    for (int y0 = ry1; y0 <= ry2; y0++) {
        for (int x0 = rx1; x0 <= rx2; x0++) {
            int i0 = (y0 - ry1) * w + (x0 - rx1);
            if (m->data[y0][x0] != 0 || visited[i0])
                continue;

            struct box b = {x0, y0, x0, y0};
            size_t sp = 0;
            stack[sp++] = i0;
            visited[i0] = 1;

            while (sp > 0) {
                int idx = stack[--sp];
                int cy = ry1 + idx / w;
                int cx = rx1 + idx % w;
                if (cx < b.x1) b.x1 = cx;
                if (cx > b.x2) b.x2 = cx;
                if (cy < b.y1) b.y1 = cy;
                if (cy > b.y2) b.y2 = cy;

                for (int dy = -1; dy <= 1; dy++) {
                    for (int dx = -1; dx <= 1; dx++) {
                        int ny = cy + dy;
                        int nx = cx + dx;
                        if (ny < ry1 || ny > ry2 || nx < rx1 || nx > rx2)
                            continue;
                        int ni = (ny - ry1) * w + (nx - rx1);
                        if (m->data[ny][nx] != 0 || visited[ni])
                            continue;
                        visited[ni] = 1;
                        stack[sp++] = ni;
                    }
                }
            }
            box_list_add(res, b);
        }
    }
    free(visited);
    free(stack);
    return res;
}

static int cmp_int_asc(const void *a, const void *b) {
    int x = *(const int *)a;
    int y = *(const int *)b;
    return (x > y) - (x < y);
}

int median_box_height(struct box_list *l) {
    /*Median height of the boxes of l, ignoring noise (< 4 px).
    Returns 0 if there is none.*/
    if (l->count == 0)
        return 0;
    int *heights = malloc(l->count * sizeof(int));
    if (!heights)
        errx(1, "median_box_height : Could not allocate memory");
    size_t n = 0;
    for (size_t i = 0; i < l->count; i++) {
        int h = l->items[i].y2 - l->items[i].y1 + 1;
        if (h >= 4)
            heights[n++] = h;
    }
    int result = 0;
    if (n > 0) {
        qsort(heights, n, sizeof(int), cmp_int_asc);
        result = heights[n / 2];
    }
    free(heights);
    return result;
}

int median_char_height(struct matrix *m) {
    struct box_list *comps = find_components(m, 0, 0,
                                             (int)m->width - 1,
                                             (int)m->height - 1);
    int result = median_box_height(comps);
    destroy_box_list(comps);
    return result;
}

void filter_letter_boxes(struct box_list *l, int char_h) {
    /*Keeps only the boxes whose size is compatible with a letter :
    removes noise (too small) and grid lines / frames (too big).*/
    const double min_h_prop = 0.5;  // min height, relative to char_h
    const double max_prop = 2.0;    // max width and height, relative to char_h

    size_t kept = 0;
    for (size_t i = 0; i < l->count; i++) {
        int bw = l->items[i].x2 - l->items[i].x1 + 1;
        int bh = l->items[i].y2 - l->items[i].y1 + 1;
        if (bh < min_h_prop * char_h)
            continue;
        if (bw > max_prop * char_h || bh > max_prop * char_h)
            continue;
        l->items[kept++] = l->items[i];
    }
    l->count = kept;
}

void merge_close_boxes(struct box_list *l, int char_h) {
    /*Merges the boxes that are very close to each other, if the merged box
    is still the size of one letter. This repairs the letters broken in
    several pieces by the binarisation. Meant for the letter grid only :
    in a tight word list it could also merge neighbour letters.*/
    const double max_gap_prop = 0.5;  // max gap between 2 pieces
    const double max_size_prop = 1.3; // max width/height of the merged box
    int max_gap = (int)(max_gap_prop * char_h);
    int max_size = (int)(max_size_prop * char_h);

    int merged = 1;
    while (merged) {
        merged = 0;
        for (size_t i = 0; i < l->count && !merged; i++) {
            for (size_t j = i + 1; j < l->count; j++) {
                struct box *a = &l->items[i];
                struct box *b = &l->items[j];

                // gap between the boxes on each axis (0 if they overlap)
                int gx = (b->x1 > a->x2) ? b->x1 - a->x2 - 1
                       : (a->x1 > b->x2) ? a->x1 - b->x2 - 1 : 0;
                int gy = (b->y1 > a->y2) ? b->y1 - a->y2 - 1
                       : (a->y1 > b->y2) ? a->y1 - b->y2 - 1 : 0;
                if (gx > max_gap || gy > max_gap)
                    continue;

                // size of the box we would get by merging them
                int nx1 = a->x1 < b->x1 ? a->x1 : b->x1;
                int ny1 = a->y1 < b->y1 ? a->y1 : b->y1;
                int nx2 = a->x2 > b->x2 ? a->x2 : b->x2;
                int ny2 = a->y2 > b->y2 ? a->y2 : b->y2;
                if (nx2 - nx1 + 1 > max_size || ny2 - ny1 + 1 > max_size)
                    continue;

                a->x1 = nx1; a->y1 = ny1; a->x2 = nx2; a->y2 = ny2;
                l->items[j] = l->items[--l->count]; // remove b
                merged = 1;
                break;
            }
        }
    }
}

void split_wide_boxes(struct matrix *m, struct box_list *l, int char_h) {
    /*Splits the boxes that look like several letters stuck together : the
    height of a letter but wider than the widest single letters (M, W).
    The number of letters is estimated from a typical letter width.
    For 2 letters of normal width, the cut is searched near the middle; when
    the block is narrower (one letter is thin, like I), it is searched over
    the whole block. A cut avoids the inside of closed letters (a column
    crossing an O has several separate pieces of ink). The cut column is
    given to both pieces, so they can share it.*/
    const double min_h_prop = 0.5;    // letter-like height range
    const double max_h_prop = 1.5;
    const double wide_prop = 1.3;     // used only to pick the reference boxes
    const double max_w_prop = 12.0;   // wider than this : not a word
    const double split_factor = 1.15; // a block must be wider than this
                                      // times the widest single letter
    const double two_normal = 1.7;    // 2 letters wider than this times
                                      // ref_w : both of normal width

    // 1. reference widths, from the boxes that look like a single letter
    int *widths = malloc((l->count + 1) * sizeof(int));
    if (!widths)
        errx(1, "split_wide_boxes : Could not allocate memory");
    size_t nw = 0;
    for (size_t i = 0; i < l->count; i++) {
        int bw = l->items[i].x2 - l->items[i].x1 + 1;
        int bh = l->items[i].y2 - l->items[i].y1 + 1;
        if (bh >= min_h_prop * char_h && bh <= max_h_prop * char_h
                && bw <= wide_prop * char_h)
            widths[nw++] = bw;
    }
    int ref_w = (int)(0.7 * char_h);   // typical width, to count the letters
    int max_w = (int)(1.1 * char_h);   // widest single letter (M, W)
    if (nw > 0) {
        qsort(widths, nw, sizeof(int), cmp_int_asc);
        // many letters are narrow (I, L, E...) : the median would be too
        // small and the number of letters in a block would be too high
        ref_w = widths[(3 * nw) / 4];
        max_w = widths[(9 * nw) / 10];
    }
    free(widths);
    if (ref_w < 1)
        ref_w = 1;

    // 2. split the wide boxes. Pieces are appended at the end of the list,
    // so only the boxes existing at the start are examined
    size_t original = l->count;
    for (size_t i = 0; i < original; i++) {
        struct box b = l->items[i];
        int bw = b.x2 - b.x1 + 1;
        int bh = b.y2 - b.y1 + 1;
        if (bh < min_h_prop * char_h || bh > max_h_prop * char_h)
            continue;
        // a block is split only if it is wider than the widest letters
        if (bw <= split_factor * max_w || bw > max_w_prop * char_h)
            continue;
        int nb = (int)round((double)bw / ref_w);
        if (nb < 2)
            continue;

        // for each column : ink count, and number of separate pieces of ink
        int *cols = calloc(bw, sizeof(int));
        int *pieces = calloc(bw, sizeof(int));
        if (!cols || !pieces)
            errx(1, "split_wide_boxes : Could not allocate memory");
        for (int c = 0; c < bw; c++) {
            int in_ink = 0;
            for (int y = b.y1; y <= b.y2; y++) {
                if (m->data[y][b.x1 + c] == 0) {
                    cols[c]++;
                    if (!in_ink)
                        pieces[c]++;      // a new piece of ink starts
                    in_ink = 1;
                } else {
                    in_ink = 0;
                }
            }
        }

        // a column crossing a closed letter costs about a third of the
        // letter height in ink
        double bowl_penalty = 0.3 * bh;
        double piece = (double)bw / nb;

        // where to search each cut
        int win;
        double dist_penalty;
        if (nb == 2 && bw < two_normal * ref_w) {
            // one thin letter (I, L...) : the cut can be anywhere
            win = bw;
            dist_penalty = 0.1;   // only to separate equal columns
        } else {
            // letters of normal width : the cuts are near even positions
            win = (int)(0.3 * piece);
            dist_penalty = 0.0;
        }
        if (win < 1)
            win = 1;

        int start = 0;       // first column of the current piece
        int first = 1;       // the first piece replaces the original box
        for (int k = 1; k <= nb; k++) {
            int end;         // last column of the current piece
            int next_start;
            if (k == nb) {
                end = bw - 1;
                next_start = bw;
            } else {
                int ideal = (int)(k * piece);
                int lo = ideal - win;
                int hi = ideal + win;
                if (lo < start + 1) lo = start + 1;
                if (hi > bw - 2) hi = bw - 2;     // keep a right piece
                if (hi < lo) hi = lo;

                int best = lo;
                double best_score = 1e30;
                for (int c = lo; c <= hi; c++) {
                    double score = cols[c]
                                 + (pieces[c] >= 2 ? bowl_penalty : 0.0)
                                 + dist_penalty * abs(c - ideal);
                    if (score < best_score) {
                        best_score = score;
                        best = c;
                    }
                }
                end = best;              // the cut column belongs to
                next_start = best;       // both pieces
            }

            // tight box of the ink in columns [start, end]
            struct box nbx = {b.x2 + 1, b.y2 + 1, b.x1 - 1, b.y1 - 1};
            for (int y = b.y1; y <= b.y2; y++) {
                for (int c = start; c <= end; c++) {
                    if (m->data[y][b.x1 + c] != 0)
                        continue;
                    int x = b.x1 + c;
                    if (x < nbx.x1) nbx.x1 = x;
                    if (x > nbx.x2) nbx.x2 = x;
                    if (y < nbx.y1) nbx.y1 = y;
                    if (y > nbx.y2) nbx.y2 = y;
                }
            }
            if (nbx.x1 <= nbx.x2) {      // not empty
                if (first) {
                    l->items[i] = nbx;
                    first = 0;
                } else {
                    box_list_add(l, nbx);
                }
            }
            start = next_start;
        }
        free(cols);
        free(pieces);
    }
}

static double *line_coverage(struct matrix *m, const struct Region *g,
                             int horizontal, int win, int min_run) {
    /* For each row (horizontal) or column of the region g : the rows of the
    window starting there are merged (a px is black if it is black in one of
    them, so a slightly tilted line is still continuous), then only the runs
    of black px of at least min_run px are counted. Strokes of letters are
    shorter than that and are ignored, even when they are aligned; pieces of
    grid lines are longer. Returns the covered fraction for each position. */
    int width = g->x2 - g->x1 + 1;
    int height = g->y2 - g->y1 + 1;
    int n = horizontal ? height : width;
    int perp = horizontal ? width : height;
    double *cov = calloc(n, sizeof(double));
    unsigned char *merged = malloc(perp);
    if (!cov || !merged)
        errx(1, "line_coverage : Could not allocate memory");

    for (int i = 0; i < n; i++) {
        int last = i + win - 1 < n ? i + win - 1 : n - 1;

        // 1. merge the rows (or columns) of the window
        for (int p = 0; p < perp; p++) {
            merged[p] = 0;
            for (int j = i; j <= last; j++) {
                int x = horizontal ? g->x1 + p : g->x1 + j;
                int y = horizontal ? g->y1 + j : g->y1 + p;
                if (m->data[y][x] == 0) {
                    merged[p] = 1;
                    break;
                }
            }
        }

        // 2. count only the long runs
        int covered = 0;
        int run = 0;
        for (int p = 0; p <= perp; p++) {
            if (p < perp && merged[p]) {
                run++;
            } else {
                if (run >= min_run)
                    covered += run;
                run = 0;
            }
        }
        cov[i] = (double)covered / perp;
    }
    free(merged);
    return cov;
}

static size_t find_line_bands(const double *cov, int n, int win,
                              int max_thickness, double min_cov,
                              int *band_start, int *band_end) {
    /* Groups of consecutive positions whose coverage is at least min_cov.
    A band starting at i covers the rows i to end + win - 1. Bands thicker
    than max_thickness are rejected (letters, not a line). */
    size_t nb = 0;
    int start = -1;
    for (int i = 0; i <= n; i++) {
        int dense = (i < n) && cov[i] >= min_cov;
        if (dense) {
            if (start == -1) start = i;
        } else if (start != -1) {
            int end = i - 1 + win - 1;
            if (end > n - 1) end = n - 1;
            if (end - start + 1 <= max_thickness) {
                band_start[nb] = start;
                band_end[nb] = end;
                nb++;
            }
            start = -1;
        }
    }
    return nb;
}

static int cmp_double_comp(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static size_t fill_missing_bands(int *band_start, int *band_end, size_t nb,
                                 int n, int win) {
    /* Grid lines are evenly spaced : when the gap between two detected
    lines is about k times the usual gap, k - 1 lines are missing (broken
    too much to be detected). They are added at even intervals, with the
    median thickness of the detected lines. The bands must be sorted (they
    are, find_line_bands finds them in order) and the arrays must have room
    for n values. Returns the new number of bands. */
    if (nb < 3)
        return nb;

    double *gaps = malloc((nb - 1) * sizeof(double));
    double *thick = malloc(nb * sizeof(double));
    int *new_start = malloc(n * sizeof(int));
    int *new_end = malloc(n * sizeof(int));
    if (!gaps || !thick || !new_start || !new_end)
        errx(1, "fill_missing_bands : Could not allocate memory");

    for (size_t i = 0; i < nb; i++)
        thick[i] = band_end[i] - band_start[i] + 1;
    for (size_t i = 0; i + 1 < nb; i++)
        gaps[i] = (band_start[i + 1] + band_end[i + 1]) / 2.0
                - (band_start[i] + band_end[i]) / 2.0;

    qsort(thick, nb, sizeof(double), cmp_double_comp);
    double med_thick = thick[nb / 2];
    double *sorted = malloc((nb - 1) * sizeof(double));
    if (!sorted)
        errx(1, "fill_missing_bands : Could not allocate memory");
    memcpy(sorted, gaps, (nb - 1) * sizeof(double));
    qsort(sorted, nb - 1, sizeof(double), cmp_double_comp);
    double pitch = sorted[(nb - 1) / 2];          // usual gap between lines
    free(sorted);

    int half = (int)(med_thick / 2.0 + 0.5) + win;  // half width of a guess
    size_t out = 0;
    for (size_t i = 0; i < nb && out < (size_t)n; i++) {
        new_start[out] = band_start[i];
        new_end[out] = band_end[i];
        out++;
        if (i + 1 == nb || pitch <= 0.0)
            continue;

        int k = (int)(gaps[i] / pitch + 0.5);
        if (k < 2 || fabs(gaps[i] - k * pitch) > 0.25 * pitch)
            continue;                              // no line missing here
        double c0 = (band_start[i] + band_end[i]) / 2.0;
        double step = gaps[i] / k;
        for (int j = 1; j < k && out < (size_t)n; j++) {
            int c = (int)(c0 + j * step + 0.5);
            new_start[out] = c - half < 0 ? 0 : c - half;
            new_end[out] = c + half > n - 1 ? n - 1 : c + half;
            // printf("remove_grid_lines : missing line guessed at %d\n", c);
            out++;
        }
    }

    memcpy(band_start, new_start, out * sizeof(int));
    memcpy(band_end, new_end, out * sizeof(int));
    free(gaps); free(thick); free(new_start); free(new_end);
    return out;
}

size_t remove_grid_lines(struct matrix *m, const struct Region *grid,
                         int char_h) {
    /* Erases (in white) the lines of the grid, even when they are broken
    or slightly tilted. char_h must be the letter height of the grid
    itself. Nothing is erased if fewer than 3 lines are found in both
    directions (grid without borders). Returns the number of lines erased. */
    const double min_cov = 0.4;              // to calibrate
    int win = (int)(0.12 * char_h);          // tolerated tilt, in px
    if (win < 1) win = 1;
    int max_thickness = (int)(0.35 * char_h) + win;

    int width = grid->x2 - grid->x1 + 1;
    int height = grid->y2 - grid->y1 + 1;

    int min_run = (int)(1.3 * char_h);       // longer than any letter stroke
    double *cov_h = line_coverage(m, grid, 1, win, min_run);
    double *cov_v = line_coverage(m, grid, 0, win, min_run);
    int *h_start = malloc(height * sizeof(int));
    int *h_end = malloc(height * sizeof(int));
    int *v_start = malloc(width * sizeof(int));
    int *v_end = malloc(width * sizeof(int));
    if (!h_start || !h_end || !v_start || !v_end)
        errx(1, "remove_grid_lines : Could not allocate memory");

    size_t nb_h = find_line_bands(cov_h, height, win, max_thickness, min_cov,
                                  h_start, h_end);
    size_t nb_v = find_line_bands(cov_v, width, win, max_thickness, min_cov,
                                  v_start, v_end);
    /*printf("remove_grid_lines : char_h %d, win %d, %zu horizontal, "
           "%zu vertical\n", char_h, win, nb_h, nb_v);*/

    size_t erased = 0;
    if (nb_h >= 3 || nb_v >= 3) {
        nb_h = fill_missing_bands(h_start, h_end, nb_h, height, win);
        nb_v = fill_missing_bands(v_start, v_end, nb_v, width, win);
        for (size_t i = 0; i < nb_h; i++) {
            int from = h_start[i] - 1 < 0 ? 0 : h_start[i] - 1;
            int to = h_end[i] + 1 > height - 1 ? height - 1 : h_end[i] + 1;
            for (int y = grid->y1 + from; y <= grid->y1 + to; y++)
                for (int x = grid->x1; x <= grid->x2; x++)
                    m->data[y][x] = 255;
        }
        for (size_t i = 0; i < nb_v; i++) {
            int from = v_start[i] - 1 < 0 ? 0 : v_start[i] - 1;
            int to = v_end[i] + 1 > width - 1 ? width - 1 : v_end[i] + 1;
            for (int x = grid->x1 + from; x <= grid->x1 + to; x++)
                for (int y = grid->y1; y <= grid->y2; y++)
                    m->data[y][x] = 255;
        }
        erased = nb_h + nb_v;
    }

    free(cov_h); free(cov_v);
    free(h_start); free(h_end); free(v_start); free(v_end);
    return erased;
}

