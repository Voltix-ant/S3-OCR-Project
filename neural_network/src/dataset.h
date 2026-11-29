#ifndef DATASET_H
#define DATASET_H

#include <stddef.h>

/* Defined in analysis/src/analysis.h, only used through a pointer here. */
struct analysis;

typedef struct
{
    double *input;
    double *expected;
} TrainingExample;

typedef struct
{
    TrainingExample *examples;
    size_t size;
    size_t input_size;
    size_t output_size;
} Dataset;


// Creates a grid of label from a txt file containing labels
// the caller needs to free the list after
// return NULL on error
char *labels_read_grid(const char *path, size_t *rows, size_t *cols);

// Creates a dataset from an analysis of an image and a txt containing
// the labels, returns NULL if the dimensions are wrong
Dataset *dataset_from_grid(const struct analysis *analysis,
			   const char *labels, size_t rows, size_t cols);

// Creates a new dataset that is the concatenation of a list of dataset
Dataset *dataset_concat(Dataset **datasets, size_t count);

// Frees a dataset (do not call on a handmade dataset)
void dataset_free(Dataset *dataset);

#endif
