#include "classification.h"

double compute_cv(const int *counts, int n, int *nb_runs) {
    int run_count = 0;
    double sum = 0, sum_sq = 0;
    int start = -1;
    for (int i = 0; i <= n; i++) {
        int black = (i < n) && counts[i] != 0;
        if (black) {
            if (start == -1) start = i;
        } else if (start != -1) {
            int len = i - start;
            sum += len;
            sum_sq += (double)len * len;
            run_count++;
            start = -1;
        }
    }
    *nb_runs = run_count;
    if (run_count <= 1)
        return 0;
    double mean = sum / run_count;
    double variance = sum_sq / run_count - mean * mean;
    return (mean > 0) ? sqrt(variance) / mean : 0;
}

static int cmp_int_cls(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static double compute_line_width_cv(struct matrix *m, struct Region *r,
                                    const int *rows) {
    /* Coefficient of variation of the width of the text lines of r.
    A text line is a run of the rows projection whose height is at least
    half of the median run height : thin runs (pieces of grid lines, tails
    of letters, noise) are ignored. Returns 0 with fewer than 2 lines. */
    int height = r->y2 - r->y1 + 1;
    int *starts = malloc(height * sizeof(int));
    int *ends = malloc(height * sizeof(int));
    int *heights = malloc(height * sizeof(int));
    if (!starts || !ends || !heights)
        errx(1, "compute_line_width_cv : Could not allocate memory");

    // 1. runs of the rows projection
    int nb_runs = 0, start = -1;
    for (int i = 0; i <= height; i++) {
        int black = (i < height) && rows[i] != 0;
        if (black) {
            if (start == -1) start = i;
        } else if (start != -1) {
            starts[nb_runs] = start;
            ends[nb_runs] = i - 1;
            heights[nb_runs] = i - start;
            nb_runs++;
            start = -1;
        }
    }

    double result = 0.0;
    if (nb_runs >= 2) {
        // 2. median height of the runs (on a sorted copy)
        int *sorted = malloc(nb_runs * sizeof(int));
        if (!sorted)
            errx(1, "compute_line_width_cv : Could not allocate memory");
        memcpy(sorted, heights, nb_runs * sizeof(int));
        qsort(sorted, nb_runs, sizeof(int), cmp_int_cls);
        int median_h = sorted[nb_runs / 2];
        free(sorted);

        // 3. width of each run tall enough to be a text line
        int nb_lines = 0;
        double sum = 0.0, sum_sq = 0.0;
        for (int k = 0; k < nb_runs; k++) {
            if (heights[k] * 2 < median_h)
                continue;                   // thin : not a text line
            int left = r->x2 + 1, right = r->x1 - 1;
            for (int y = r->y1 + starts[k]; y <= r->y1 + ends[k]; y++)
                for (int x = r->x1; x <= r->x2; x++)
                    if (m->data[y][x] == 0) {
                        if (x < left) left = x;
                        if (x > right) right = x;
                    }
            if (right < left)
                continue;
            double w = right - left + 1;
            sum += w;
            sum_sq += w * w;
            nb_lines++;
        }

        if (nb_lines >= 2) {
            double mean = sum / nb_lines;
            double variance = sum_sq / nb_lines - mean * mean;
            if (variance < 0.0) variance = 0.0;
            result = (mean > 0.0) ? sqrt(variance) / mean : 0.0;
        }
    }

    free(starts);
    free(ends);
    free(heights);
    return result;
}

struct region_stats compute_region_stats(struct matrix *m, struct Region *r) {
    struct region_stats s = {0};
    // Aspect ratio
    int width  = r->x2 - r->x1 + 1;
    int height = r->y2 - r->y1 + 1;
    s.aspect_ratio = (double)width / height;

    // Density
    struct px_count_arr *arr = nb_blk_count(m, r->x1, r->y1, r->x2, r->y2);

    long nb_black = 0;
    for (int i = 0; i < width; i++)
        nb_black += arr->cols[i];
    s.density = (double)nb_black / ((long)width * height);

    // Regularity (coefficient of variation of the runs) on both axes
    s.regularity_rows = compute_cv(arr->rows, height, &s.nb_row_runs);
    s.regularity_cols = compute_cv(arr->cols, width,  &s.nb_col_runs);

    // line lenght
    s.line_width_cv = compute_line_width_cv(m, r, arr->rows);

    destroy_px_count_arr(arr);
    return s;
}

void detect_noise_leaves(struct matrix *m, struct Region **l, 
        size_t nb_leaves) {
    const double min_density = 0.01; // to adjust
    const double max_density = 0.95;

    for (size_t i = 0; i < nb_leaves; i++) {
        struct region_stats s = compute_region_stats(m, l[i]);
        if (s.density < min_density || s.density > max_density) {
            l[i]->type = REGION_UNNECESSARY;
        }
    }
}

void detect_grid_leaves(struct matrix *m, struct Region **l, 
        size_t nb_leaves) {
    const double grid_ratio_min = 0.5;
    const double grid_ratio_max = 2.0;
    const double grid_max_regularity = 0.3;
    const double grid_max_line_cv = 0.1;

    for (size_t i = 0; i < nb_leaves; i++) {
        if (l[i]->type != REGION_UNKNOWN)
            continue; // Already a noise region
        struct region_stats s = compute_region_stats(m, l[i]);
        if (s.aspect_ratio > grid_ratio_min && s.aspect_ratio < grid_ratio_max
            && s.regularity_rows < grid_max_regularity
            && s.regularity_cols < grid_max_regularity
            && s.line_width_cv < grid_max_line_cv) {
            l[i]->type = REGION_GRID;
        }
    }
}

void detect_wordlist_leaves(struct Region **l, size_t nb_leaves) {
    /*TEMP Function : for now we consider that every region not a grid or a 
    noise block is a wordlist, we must modify this when we use test image with
    illustration, titles or other textes*/
    for (size_t i = 0; i < nb_leaves; i++) {
        if (l[i]->type == REGION_UNKNOWN) {
            l[i]->type = REGION_WORDLIST;
        }
    }
}

static void keep_single_grid(struct Region **l, size_t nb_leaves) {
    /* There is only one grid in an image : if several leaves were classified
    as grid, keep the biggest one and send the others back to UNKNOWN, so
    the next steps can classify them (as word list for now). */
    struct Region *best = NULL;
    long best_area = -1;
    for (size_t i = 0; i < nb_leaves; i++) {
        if (l[i]->type != REGION_GRID)
            continue;
        long area = (long)(l[i]->x2 - l[i]->x1 + 1) * (l[i]->y2 - l[i]->y1 + 1);
        if (area > best_area) {
            best_area = area;
            best = l[i];
        }
    }
    for (size_t i = 0; i < nb_leaves; i++)
        if (l[i]->type == REGION_GRID && l[i] != best)
            l[i]->type = REGION_UNKNOWN;
}

void classify_leaves(struct matrix *m, struct Region **l, size_t nb_leaves) {
    detect_noise_leaves(m,l, nb_leaves);
    detect_grid_leaves(m,l, nb_leaves);
    keep_single_grid(l, nb_leaves);
    detect_wordlist_leaves(l, nb_leaves);
}

struct Region *get_grid_region(struct Region **l, size_t nb_leaves) {
    for (size_t i = 0; i < nb_leaves; i++) {
        if (l[i]->type == REGION_GRID) {
            return l[i];
        }
    }
    return NULL;
}
