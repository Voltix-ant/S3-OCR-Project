#include "matrix.h"

struct matrix *create_char_matrix(void) {
    struct matrix *cm = calloc(1,sizeof(struct matrix));
    if (!cm)
        errx(1, "create_char_matrix : Couldn't allocate memory");
    cm->width = 28;
    cm->height = 28;
    cm->data = calloc(28,sizeof(unsigned char *));
    for (size_t y = 0; y < 28; y++) {
        cm->data[y] = calloc(28, sizeof(unsigned char));
        if (!cm->data[y])
            errx(1, "create_char_matrix : Couldn't allocate memory");
    }
    return cm;
}

void print_matrix(struct matrix *m) {
    printf("  ");
    for (size_t a = 0; a < 2*m->width +2; a++) printf("_");
    printf("\n");
    for (size_t y = 0; y < m->height; y++) {
        printf("  |");
        for (size_t x = 0; x < m->width; x++) {
            if (m->data[y][x] == 0) {
                printf("  ");
            } else {
                printf("##");
            }
        }
        printf("|\n");
    }
    printf("  ");
    for (size_t a = 0; a < 2*m->width +2; a++) printf("_");
    printf("\n");
}

void destroy_matrix(struct matrix *m) {
    if (m) {
        for (size_t i = 0; i < m->height; i++) {
            free(m->data[i]);
        }
        free(m->data);
        free(m);
    }
}

struct matrix *matrix_rotate90(struct matrix *m, int quarter_turns) {
    /* This function rotates the matrix by quarter_turns * 90° clockwise
    (a negative value turns counter-clockwise). It destroys the source
    matrix and returns the rotated one (the same one for a multiple of 4). */
    quarter_turns %= 4;
    if (quarter_turns == 0)
        return m;

    struct matrix *res = malloc(sizeof(struct matrix));
    if (!res)
        errx(1, "matrix_rotate90 : Couldn't allocate memory");
    if (quarter_turns == 2) {
        res->width = m->width;
        res->height = m->height;
    } else {
        res->width = m->height;
        res->height = m->width;
    }

    res->data = calloc(res->height, sizeof(*res->data));
    if (!res->data)
        errx(1, "matrix_rotate90 : Couldn't allocate memory");

    for (size_t y = 0; y < res->height; y++) {
        res->data[y] = calloc(res->width, sizeof(**res->data));
        if (!res->data[y])
            errx(1, "matrix_rotate90 : Couldn't allocate memory");
        for (size_t x = 0; x < res->width; x++) {
            if (quarter_turns == 1)          // clockwise
                res->data[y][x] = m->data[res->width - 1 - x][y];
            else if (quarter_turns == 2)     // half turn
                res->data[y][x] = m->data[res->height - 1 - y]
                                         [res->width - 1 - x];
            else                             // counter-clockwise
                res->data[y][x] = m->data[x][res->height - 1 - y];
        }
    }
    destroy_matrix(m);
    return res;
}

struct matrix *matrix_copy(const struct matrix *m) {
    /* Returns a new matrix with the same size and content as m.
    The caller frees it with destroy_matrix(). */
    struct matrix *c = malloc(sizeof(struct matrix));
    if (!c)
        errx(1, "matrix_copy : Could not allocate memory");
    c->width = m->width;
    c->height = m->height;
    c->data = malloc(m->height * sizeof(*c->data));
    if (!c->data)
        errx(1, "matrix_copy : Could not allocate memory");
    for (size_t y = 0; y < m->height; y++) {
        c->data[y] = malloc(m->width * sizeof(**c->data));
        if (!c->data[y])
            errx(1, "matrix_copy : Could not allocate memory");
        memcpy(c->data[y], m->data[y], m->width * sizeof(**c->data));
    }
    return c;
}
