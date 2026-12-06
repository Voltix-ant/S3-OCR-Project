#include "dataset.h"
#include "analysis.h"
#include "letters.h"
#include <ctype.h>
#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t line_length(const char *line) {
	return strcspn(line, "\r\n");
}

static int only_letters(const char *line, size_t length) {
	for (size_t i = 0; i < length; i++) {
		if (!isalpha((unsigned char)line[i])) {
			return 0;
		}
	}
	return 1;
}

static int grid_dimensions(FILE *file, const char *path, size_t *width,
			   size_t *height) {
	char *line = NULL;
	size_t capacity = 0;
	size_t line_nb = 0;
	int empty_seen = 0;
	int result = 0;

	*width = 0;
	*height = 0;
	while (result == 0 && getline(&line, &capacity, file) != -1) {
		line_nb++;
		size_t length = line_length(line);

		if (length == 0) {
			empty_seen = 1;
		} else if (empty_seen) {
			warnx("%s:%zu: letters after an empty line", path,
			      line_nb);
			result = -1;
		} else if (!only_letters(line, length)) {
			warnx("%s:%zu: the line must only contain letters",
			      path, line_nb);
			result = -1;
		} else if (*height > 0 && length != *width) {
			warnx("%s:%zu: %zu letters instead of %zu", path,
			      line_nb, length, *width);
			result = -1;
		} else {
			*width = length;
			(*height)++;
		}
	}
	free(line);

	if (result == 0 && *height == 0) {
		warnx("%s: the grid is empty", path);
		result = -1;
	}
	return result;
}

static int grid_fill(FILE *file, char *grid, size_t width, size_t height) {
	char *line = NULL;
	size_t capacity = 0;

	for (size_t y = 0; y < height; y++) {
		if (getline(&line, &capacity, file) == -1) {
			free(line);
			return -1;
		}
		for (size_t x = 0; x < width; x++) {
			grid[y * width + x] =
			    (char)toupper((unsigned char)line[x]);
		}
	}
	free(line);
	return 0;
}

char *labels_read_grid(const char *path, size_t *rows, size_t *cols) {
	FILE *file = fopen(path, "r");
	if (!file) {
		warn("%s", path);
		return NULL;
	}

	size_t width = 0;
	size_t height = 0;
	if (grid_dimensions(file, path, &width, &height) == -1) {
		fclose(file);
		return NULL;
	}

	char *grid = malloc(width * height);
	if (!grid) {
		fclose(file);
		return NULL;
	}

	rewind(file);
	if (grid_fill(file, grid, width, height) == -1) {
		warnx("%s: read error", path);
		free(grid);
		fclose(file);
		return NULL;
	}
	fclose(file);

	*rows = height;
	*cols = width;
	return grid;
}


void labels_free_words(char **words, size_t count) {
	if (!words) {
		return;
	}
	for (size_t i = 0; i < count; i++) {
		free(words[i]);
	}
	free(words);
}

/* Adds a copy of the `length` first letters of `line`, in uppercase, at
 * the end of `*words`. Returns 0 on success, -1 on allocation error. */
static int add_word(char ***words, size_t *count, size_t *capacity,
		    const char *line, size_t length) {
	if (*count == *capacity) {
		size_t new_capacity = *capacity ? 2 * *capacity : 16;
		char **bigger = realloc(*words, new_capacity * sizeof(char *));
		if (!bigger) {
			return -1;
		}
		*words = bigger;
		*capacity = new_capacity;
	}

	char *word = malloc(length + 1);
	if (!word) {
		return -1;
	}
	for (size_t i = 0; i < length; i++) {
		word[i] = (char)toupper((unsigned char)line[i]);
	}
	word[length] = '\0';
	(*words)[(*count)++] = word;
	return 0;
}

char **labels_read_words(const char *path, size_t *count) {
	FILE *file = fopen(path, "r");
	if (!file) {
		return NULL;
	}

	char **words = NULL;
	size_t capacity = 0;
	char *line = NULL;
	size_t line_capacity = 0;
	size_t line_nb = 0;
	int error = 0;

	*count = 0;
	while (!error && getline(&line, &line_capacity, file) != -1) {
		line_nb++;
		size_t length = line_length(line);

		if (length == 0) {
			continue; // empty lines are ignored
		}
		if (!only_letters(line, length)) {
			warnx("%s:%zu: a word must only contain letters", path,
			      line_nb);
			error = 1;
		} else if (add_word(&words, count, &capacity, line, length) ==
			   -1) {
			error = 1;
		}
	}
	free(line);
	fclose(file);

	if (!error && *count == 0) {
		warnx("%s: no word", path);
		error = 1;
	}
	if (error) {
		labels_free_words(words, *count);
		*count = 0;
		return NULL;
	}
	return words;
}

static Dataset *dataset_create(size_t size, size_t input_size,
			       size_t output_size) {
	if (size == 0) {
		return NULL;
	}

	Dataset *dataset = malloc(sizeof(Dataset));
	if (!dataset) {
		return NULL;
	}
	dataset->examples = malloc(size * sizeof(TrainingExample));
	double *inputs = calloc(size * input_size, sizeof(double));
	double *expected = calloc(size * output_size, sizeof(double));
	if (!dataset->examples || !inputs || !expected) {
		free(dataset->examples);
		free(inputs);
		free(expected);
		free(dataset);
		return NULL;
	}

	for (size_t i = 0; i < size; i++) {
		dataset->examples[i].input = inputs + i * input_size;
		dataset->examples[i].expected = expected + i * output_size;
	}
	dataset->size = size;
	dataset->input_size = input_size;
	dataset->output_size = output_size;
	return dataset;
}

Dataset *dataset_from_grid(const struct analysis *analysis,
			   const char *labels, size_t rows, size_t cols) {
	if (!analysis || !labels) {
		return NULL;
	}

	size_t found_rows = analysis_grid_rows(analysis);
	size_t found_cols = analysis_grid_cols(analysis);
	if (found_rows != rows || found_cols != cols) {
		warnx("dataset: grid of %zux%zu letters found, %zux%zu "
		      "expected",
		      found_rows, found_cols, rows, cols);
		return NULL;
	}

	Dataset *dataset = dataset_create(rows * cols, LETTER_INPUT_SIZE,
					  LETTER_OUTPUT_SIZE);
	if (!dataset) {
		return NULL;
	}

	for (size_t y = 0; y < rows; y++) {
		for (size_t x = 0; x < cols; x++) {
			TrainingExample *example =
			    &dataset->examples[y * cols + x];
			struct matrix *letter =
			    analysis_grid_letter(analysis, y, x);

			int error =
			    letter_matrix_to_input(letter, example->input);
			if (error == 0) {
				error = letter_to_expected(labels[y * cols + x],
							   example->expected);
			}
			destroy_matrix(letter);

			if (error == -1) {
				warnx("dataset: invalid letter at row %zu, "
				      "column %zu",
				      y, x);
				dataset_free(dataset);
				return NULL;
			}
		}
	}
	return dataset;
}

Dataset *dataset_from_words(const struct analysis *analysis, char **words,
			    size_t count) {
	if (!analysis || !words) {
		return NULL;
	}

	// a different number of words: the order of the whole list is unsure
	size_t found = analysis_nb_words(analysis);
	if (found != count) {
		warnx("dataset: %zu words found, %zu expected", found, count);
		return NULL;
	}

	// a word of another length is skipped: its letters would be shifted
	size_t total = 0;
	for (size_t w = 0; w < count; w++) {
		size_t length = analysis_word_len(analysis, w);
		if (length == strlen(words[w])) {
			total += length;
		} else {
			warnx("dataset: word %zu (%s) skipped, %zu letters "
			      "found",
			      w, words[w], length);
		}
	}

	Dataset *dataset = dataset_create(total, LETTER_INPUT_SIZE,
					  LETTER_OUTPUT_SIZE);
	if (!dataset) {
		return NULL;
	}

	size_t k = 0;
	for (size_t w = 0; w < count; w++) {
		size_t length = analysis_word_len(analysis, w);
		if (length != strlen(words[w])) {
			continue;
		}
		for (size_t i = 0; i < length; i++) {
			TrainingExample *example = &dataset->examples[k++];
			struct matrix *letter =
			    analysis_word_letter(analysis, w, i);

			int error =
			    letter_matrix_to_input(letter, example->input);
			if (error == 0) {
				error = letter_to_expected(words[w][i],
							   example->expected);
			}
			destroy_matrix(letter);

			if (error == -1) {
				warnx("dataset: invalid letter %zu of word %zu",
				      i, w);
				dataset_free(dataset);
				return NULL;
			}
		}
	}
	return dataset;
}

Dataset *dataset_concat(Dataset **datasets, size_t count) {
	if (!datasets || count == 0 || !datasets[0]) {
		return NULL;
	}

	size_t input_size = datasets[0]->input_size;
	size_t output_size = datasets[0]->output_size;
	size_t total = 0;
	for (size_t i = 0; i < count; i++) {
		if (!datasets[i] || datasets[i]->input_size != input_size ||
		    datasets[i]->output_size != output_size) {
			warnx("dataset: cannot concatenate dataset %zu", i);
			return NULL;
		}
		total += datasets[i]->size;
	}

	Dataset *result = dataset_create(total, input_size, output_size);
	if (!result) {
		return NULL;
	}

	// copy the values: the source datasets can be freed afterwards
	size_t k = 0;
	for (size_t i = 0; i < count; i++) {
		for (size_t j = 0; j < datasets[i]->size; j++) {
			memcpy(result->examples[k].input,
			       datasets[i]->examples[j].input,
			       input_size * sizeof(double));
			memcpy(result->examples[k].expected,
			       datasets[i]->examples[j].expected,
			       output_size * sizeof(double));
			k++;
		}
	}
	return result;
}

Dataset *dataset_augment(const Dataset *dataset, int augmentations) {
	if (!dataset || dataset->size == 0 ||
	    dataset->input_size != LETTER_INPUT_SIZE) {
		return NULL;
	}

	// one copy of the dataset, plus one per augmentation asked
	size_t copies = 1 + ((augmentations & AUGMENT_BOLD) != 0) +
			((augmentations & AUGMENT_NARROW) != 0);
	size_t size = dataset->size;
	Dataset *result = dataset_create(copies * size, dataset->input_size,
					 dataset->output_size);
	if (!result) {
		return NULL;
	}

	for (size_t i = 0; i < size; i++) {
		const TrainingExample *source = &dataset->examples[i];
		size_t copy = 0;

		for (int kind = 0; kind < 3; kind++) {
			if ((kind == 1 && !(augmentations & AUGMENT_BOLD)) ||
			    (kind == 2 && !(augmentations & AUGMENT_NARROW))) {
				continue;
			}
			TrainingExample *out =
			    &result->examples[copy++ * size + i];

			if (kind == 0) {
				memcpy(out->input, source->input,
				       dataset->input_size * sizeof(double));
			} else if (kind == 1) {
				letter_dilate(source->input, out->input);
			} else {
				letter_squeeze(source->input, out->input,
					       NARROW_FACTOR);
			}
			// same letter: the expected output does not change
			memcpy(out->expected, source->expected,
			       dataset->output_size * sizeof(double));
		}
	}
	return result;
}

void dataset_free(Dataset *dataset) {
	if (!dataset) {
		return;
	}
	// the examples point into two blocks starting at example 0
	free(dataset->examples[0].input);
	free(dataset->examples[0].expected);
	free(dataset->examples);
	free(dataset);
}
