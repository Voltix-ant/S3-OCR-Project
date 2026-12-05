#include "orientation.h"
#include <math.h>

static size_t gcd_size(size_t a, size_t b) {
    while (b != 0) {
        size_t t = a % b;
        a = b;
        b = t;
    }
    return a;
}

int find_orientation(NeuralNetwork *net, const struct analysis *a) {
    /* Returns n between 0 and 3 to indicate that the image must be rotated
       of n*90° clockwise, -1 if it can't be decided. to do so, we try to
       recognize some letter in each direction with the neural network, the
       orientation with the best confidence earn a vote, we choose the 
       orientation with the most votes (letters with not enough difference of
       confidence are put away -> symetric letters)*/
    const int wanted_votes = 30;
    const int min_votes = 10;
    const double min_diff = 0.05;   // below : symmetric letter, ignored

    size_t n_rows = analysis_grid_rows(a);
    size_t n_cols = analysis_grid_cols(a);
    size_t n = n_rows * n_cols;
    if (n == 0)
        return -1;

    // step through the grid : about 30 letters spread over the whole grid,
    // and a step coprime with n so that every cell is visited at most once
    size_t step = n / (size_t)wanted_votes;
    if (step < 1)
        step = 1;
    while (gcd_size(step, n) != 1)
        step++;

    int votes[4] = {0,0,0,0};
    int tt_votes = 0;

    size_t i = 0;
    for (size_t visited = 0; visited < n && tt_votes < wanted_votes;
         visited++) {
        size_t r = i / n_cols;
        size_t c = i % n_cols;

        struct matrix *letter = analysis_grid_letter(a, r, c);
        double conf[4] = {0.0};

        for (size_t j = 0; j < 4; j++) {
            struct matrix *turned = matrix_copy(letter);
            turned = matrix_rotate90(turned, j);
            letter_recognize(net, turned, &conf[j]);
            destroy_matrix(turned);
        }

        destroy_matrix(letter);

        size_t best = 0;
        size_t s_best = 1;
        if (conf[best] < conf[s_best]) {
            best = 1;
            s_best = 0;
        }
        for (size_t j = 2; j < 4; j++) {
            if (conf[j] > conf[best]) {
                s_best = best;
                best = j;
            } else if (conf[j] > conf[s_best]) {
                s_best = j;
            }
        }

        double diff = conf[best] - conf[s_best];

        //printf("%zu : 0->%f 1->%f, 2->%f, 3->%f, best = %zu, diff = %f\n",
        //        i,conf[0],conf[1],conf[2],conf[3],best,diff);

        if (diff > min_diff || diff < -min_diff) {   // not symmetric
            votes[best]++;
            tt_votes++;
        }

        i = (i + step) % n;
    }

    if (tt_votes < min_votes)
        return -1;

    int win = 0;
    int s_win = 1;
    if (votes[win] < votes[s_win]) {
        win = 1;
        s_win = 0;
    }
    for (int j = 2; j < 4; j++) {
        if (votes[j] > votes[win]) {
            s_win = win;
            win = j;
        } else if (votes[j] > votes[s_win]) {
            s_win = j;
        }
    }
    // printf("Win : %i -> %i v, Sec : %i -> %i v\n",win,votes[win],s_win,votes[s_win]);
    if (votes[win] < 2 * votes[s_win]) return -1;
    return win;
}

double normalize_angle(double angle) {
    /* Brings an angle (in degrees) back between -180 (included)
    and 180 (excluded). */
    angle = fmod(angle + 180.0, 360.0);
    if (angle < 0.0)
        angle += 360.0;
    return angle - 180.0;
}
