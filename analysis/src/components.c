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
    height of a letter but too wide for a single one. The number of letters
    is estimated from the reference letter width, then each cut is placed
    on the column with the least ink near the expected position.*/
    const double min_h_prop = 0.5;   // letter-like height range
    const double max_h_prop = 1.5;
    const double wide_prop = 1.3;    // wider than this : several letters
    const double max_w_prop = 12.0;  // wider than this : not a word

    // 1. reference letter width = median width of the normal boxes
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
    int ref_w = (int)(0.7 * char_h);   // fallback : no normal box found
    if (nw > 0) {
        qsort(widths, nw, sizeof(int), cmp_int_asc);
        ref_w = widths[nw / 2];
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
        if (bw <= wide_prop * char_h || bw > max_w_prop * char_h)
            continue;
        int nb = (int)round((double)bw / ref_w);
        if (nb < 2)
            continue;

        // ink count of each column of the box
        int *cols = calloc(bw, sizeof(int));
        if (!cols)
            errx(1, "split_wide_boxes : Could not allocate memory");
        for (int y = b.y1; y <= b.y2; y++)
            for (int x = b.x1; x <= b.x2; x++)
                if (m->data[y][x] == 0)
                    cols[x - b.x1]++;

        double piece = (double)bw / nb;
        int win = (int)(0.3 * piece);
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
                if (hi < lo) hi = lo;
                if (hi > bw - 1) {
                    hi = bw - 1;
                    if (lo > hi) lo = hi;
                }
                int best = lo;
                for (int c = lo; c <= hi; c++) {
                    if (cols[c] < cols[best] ||
                        (cols[c] == cols[best] &&
                         abs(c - ideal) < abs(best - ideal)))
                        best = c;
                }
                end = best - 1;          // the cut column is dropped
                next_start = best + 1;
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
    }
}

static size_t find_line_bands(const int *counts, int n, int perp, int char_h,
                              int *band_start, int *band_end) {
    /* Finds the grid lines along one axis. counts[i] is the number of black
    px of the row (or column) i of the region, n the number of rows (or
    columns), and perp the size of the region in the other direction.
    A line is a group of consecutive rows (or columns) that are mostly black
    (at least half of perp) and thin (at most a quarter of a letter height).
    The bands found are written in band_start / band_end (indices relative
    to the region, both included), which must have room for n values.
    Returns the number of bands found. */
    double min_count = 0.5 * perp;
    double max_thickness = 0.25 * char_h;
    size_t nb = 0;
    int start = -1;

    for (int i = 0; i <= n; i++) {          // i == n closes a band at the end
        int dense = (i < n) && counts[i] >= min_count;
        if (dense) {
            if (start == -1)
                start = i;                  // a band begins
        } else if (start != -1) {
            int end = i - 1;                // the band just ended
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

size_t remove_grid_lines(struct matrix *m, const struct Region *grid,
                         int char_h) {
    /* Erases (in white) the lines of the grid in the region grid of m, so
    that the letters can be found as separate components even when the
    lines are cut in pieces. m must be a copy : it is modified.
    Nothing is erased if fewer than 3 lines are found in both directions
    (grid without borders). Returns the number of lines erased. */
    int width = grid->x2 - grid->x1 + 1;
    int height = grid->y2 - grid->y1 + 1;

    // projection measured once, before erasing anything
    struct px_count_arr *proj = nb_blk_count(m, grid->x1, grid->y1,
                                             grid->x2, grid->y2);

    int *h_start = malloc(height * sizeof(int));
    int *h_end = malloc(height * sizeof(int));
    int *v_start = malloc(width * sizeof(int));
    int *v_end = malloc(width * sizeof(int));
    if (!h_start || !h_end || !v_start || !v_end)
        errx(1, "remove_grid_lines : Could not allocate memory");

    // horizontal lines : dense rows (compared to the grid width)
    size_t nb_h = find_line_bands(proj->rows, height, width, char_h,
                                  h_start, h_end);
    // vertical lines : dense columns (compared to the grid height)
    size_t nb_v = find_line_bands(proj->cols, width, height, char_h,
                                  v_start, v_end);

    // printf("remove_grid_lines : %zu horizontal, %zu vertical\n", nb_h, nb_v);

    size_t erased = 0;
    if (nb_h >= 3 || nb_v >= 3) {
        // horizontal lines, widened by 1 px on each side, inside the region
        for (size_t i = 0; i < nb_h; i++) {
            int y_from = h_start[i] - 1 < 0 ? 0 : h_start[i] - 1;
            int y_to = h_end[i] + 1 > height - 1 ? height - 1 : h_end[i] + 1;
            for (int y = grid->y1 + y_from; y <= grid->y1 + y_to; y++)
                for (int x = grid->x1; x <= grid->x2; x++)
                    m->data[y][x] = 255;
        }
        // vertical lines, same thing on the columns
        for (size_t i = 0; i < nb_v; i++) {
            int x_from = v_start[i] - 1 < 0 ? 0 : v_start[i] - 1;
            int x_to = v_end[i] + 1 > width - 1 ? width - 1 : v_end[i] + 1;
            for (int x = grid->x1 + x_from; x <= grid->x1 + x_to; x++)
                for (int y = grid->y1; y <= grid->y2; y++)
                    m->data[y][x] = 255;
        }
        erased = nb_h + nb_v;
    }

    free(h_start);
    free(h_end);
    free(v_start);
    free(v_end);
    destroy_px_count_arr(proj);
    return erased;
}
