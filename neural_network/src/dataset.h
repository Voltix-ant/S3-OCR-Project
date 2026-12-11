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


// Creates a grid of labels from a txt file containing the labels,
// the caller needs to free the grid after use
// returns NULL on error
char *labels_read_grid(const char *path, size_t *rows, size_t *cols);

// Creates a dataset from the analysis of an image and the labels of its
// txt file, returns NULL if the dimensions are wrong
Dataset *dataset_from_grid(const struct analysis *analysis,
			   const char *labels, size_t rows, size_t cols);

// Reads a list of words from a text file: one word per line, letters only,
// empty lines ignored. Returns the words in uppercase and sets `count`, or
// NULL if the file is missing, empty or invalid. Free it with
// labels_free_words
char **labels_read_words(const char *path, size_t *count);

// Frees a list of words returned by labels_read_words. NULL is accepted
void labels_free_words(char **words, size_t count);

// Creates a dataset from the letters of the word list found by the
// analysis, labelled by `words`. Returns NULL if the number of words is
// not `count` or if no word has the right length; a word whose length
// is wrong is skipped with a warning
Dataset *dataset_from_words(const struct analysis *analysis, char **words,
			    size_t count);

// Creates a new dataset that is the concatenation of a list of datasets
Dataset *dataset_concat(Dataset **datasets, size_t count);

// Augmentations of the training letters, to combine with |
#define AUGMENT_BOLD 1   // letter_dilate: bolder strokes
#define AUGMENT_NARROW 2 // letter_squeeze: narrower letters
#define NARROW_FACTOR 0.75

// Returns a new dataset with every example of `dataset`, followed by a
// bold copy of each one (AUGMENT_BOLD) and by a narrow copy of each one
// (AUGMENT_NARROW), with the same expected outputs. NULL on error.
// `dataset` is not changed. Never use it on a test set
Dataset *dataset_augment(const Dataset *dataset, int augmentations);

// Frees a dataset (do not call on a handmade dataset)
void dataset_free(Dataset *dataset);

#endif
