#include "analysis.h"
#include "deskew.h"
#include "dataset.h"
#include "letters.h"
#include "neural_save.h"
#include "pretreatment/src/pretreatment.h"
#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SAVE_DIR "neural_network/saves"
#define SEED 42

#define DEFAULT_EPOCHS 30
#define DEFAULT_LEARNING_RATE 0.5
#define DEFAULT_BATCH_SIZE 16

// default training, when no image is given on the command line: every
// training image, both augmentations, saved as the network of the application
static char *default_images[] = {
    "img_training_dataset/lvl1-img1.png",
    "img_training_dataset/lvl1-img2.png",
    "img_training_dataset/lvl1-img3.png",
    "img_training_dataset/lvl2-img1.png",
};
#define NB_DEFAULT_IMAGES (sizeof(default_images) / sizeof(*default_images))
#define DEFAULT_TEST "img_test/lvl2-img2.png"

/* Prints how to use the program and exits with `status`. */
static void usage(const char *name, int status) {
	fprintf(status == EXIT_SUCCESS ? stdout : stderr,
		"usage: %s [-n hidden_size] [-e epochs] [-r learning_rate] "
		"[-b batch_size] [-t test.png,test2.png] [-a] [-c] "
		"[image.png ...]\n"
		"Each image needs its labels in a .txt file of the same name,\n"
		"and can have its word list in a .words file.\n"
		"Without image, the default network is trained: all the "
		"images of\nimg_training_dataset/, with -a and -c, tested on "
		DEFAULT_TEST " (if no -t),\nand saved to " LETTER_NETWORK_PATH
		",\nthe network loaded by the application.\n"
		"With images, the network is saved to " SAVE_DIR
		"/letters_<hidden_size>.txt.\n"
		"The test images (-t) are never used for the training.\n"
		"-a adds a bold copy of every training letter.\n"
		"-c adds a narrow copy of every training letter.\n",
		name);
	exit(status);
}

/*
 * Returns the path of a label file of an image: the same path with the
 * extension replaced by `extension` (dir/a.png, ".txt" -> dir/a.txt).
 * The caller frees it. NULL on error.
 */
static char *label_path_of(const char *image_path, const char *extension) {
	const char *slash = strrchr(image_path, '/');
	const char *dot = strrchr(image_path, '.');
	size_t length = strlen(image_path);

	// a dot before the last '/' belongs to a directory, not to the file
	if (dot && (!slash || dot > slash)) {
		length = (size_t)(dot - image_path);
	}

	char *path = malloc(length + strlen(extension) + 1);
	if (!path) {
		return NULL;
	}
	memcpy(path, image_path, length);
	strcpy(path + length, extension);
	return path;
}

/*
 * Finds the rotation that straightens a grayscale surface (between -45 and
 * 45 degrees), with the same steps as the "Auto rotate" button of main.c.
 * The orientation step of the button is not done: it needs the network that
 * is being trained. Returns 0 on success, -1 on error.
 */
static int deskew_angle(SDL_Surface *surface, double *angle) {
	SDL_Surface *copy = SDL_DuplicateSurface(surface);
	if (!copy) {
		return -1;
	}
	adaptive_threshold(copy);
	denoise_binarized(copy);
	struct matrix *matrix = surface_to_matrix(copy);
	SDL_FreeSurface(copy);
	if (!matrix) {
		return -1;
	}
	*angle = -find_deskew_angle(matrix);
	destroy_matrix(matrix);
	return 0;
}

// Loads an image and applies the same pretreatment as main.c,
// returns the binarised matrix, or NULL on error
static struct matrix *load_binarised(const char *path) {
	SDL_Surface *image = IMG_Load(path);
	if (!image) {
		warnx("%s: %s", path, IMG_GetError());
		return NULL;
	}

	SDL_Surface *surface =
	    SDL_ConvertSurfaceFormat(image, SDL_PIXELFORMAT_ARGB8888, 0);
	SDL_FreeSurface(image);
	if (!surface) {
		warnx("%s: %s", path, SDL_GetError());
		return NULL;
	}

	// keep exactly the same steps as main.c
	grayscale(surface);
	gaussian_blur(surface);

	// straighten the image like the "Auto rotate" button: the angle is
	// found on a binarised copy, then the grayscale image is rotated
	double angle = 0.0;
	if (deskew_angle(surface, &angle) == -1) {
		warnx("%s: cannot find the skew angle", path);
		SDL_FreeSurface(surface);
		return NULL;
	}
	SDL_Surface *rotated = rotate_surface(surface, angle);
	SDL_FreeSurface(surface);
	if (!rotated) {
		warnx("%s: cannot rotate the image", path);
		return NULL;
	}
	if (angle < -0.5 || angle > 0.5) {
		printf("%s: rotated by %.1f degrees\n", path, angle);
	}

	adaptive_threshold(rotated);
	denoise_binarized(rotated);
	struct matrix *matrix = surface_to_matrix(rotated);
	SDL_FreeSurface(rotated);
	return matrix;
}

/*
 * Builds the dataset of the word list of an analysed image, labelled by the
 * .words file next to the image. Returns NULL (with a warning if the file
 * exists but cannot be used) when there is no usable word.
 */
static Dataset *words_dataset(const char *image_path,
			      const struct analysis *analysis) {
	char *words_path = label_path_of(image_path, ".words");
	if (!words_path) {
		return NULL;
	}

	size_t count = 0;
	char **words = labels_read_words(words_path, &count);
	free(words_path);
	if (!words) {
		return NULL; // no .words file: grid only
	}

	Dataset *dataset = dataset_from_words(analysis, words, count);
	labels_free_words(words, count);
	if (!dataset) {
		warnx("%s: word list skipped, it does not match the analysis",
		      image_path);
	}
	return dataset;
}

/*
 * Concatenates the grid and word datasets of an image (either can be
 * NULL) into one dataset, and frees them.
 */
static Dataset *merge_grid_words(Dataset *grid, Dataset *words) {
	if (!grid || !words) {
		return grid ? grid : words;
	}
	Dataset *parts[2] = {grid, words};
	Dataset *merged = dataset_concat(parts, 2);
	dataset_free(grid);
	dataset_free(words);
	return merged;
}

// Builds the dataset of an image: its grid labelled by the .txt file and
// its word list by the .words file, returns NULL if the image is unusable
static Dataset *image_dataset(const char *image_path) {
	char *label_path = label_path_of(image_path, ".txt");
	if (!label_path) {
		return NULL;
	}

	size_t rows = 0;
	size_t cols = 0;
	char *labels = labels_read_grid(label_path, &rows, &cols);
	free(label_path);
	if (!labels) {
		warnx("%s: skipped, no valid label file", image_path);
		return NULL;
	}

	struct matrix *matrix = load_binarised(image_path);
	if (!matrix) {
		free(labels);
		return NULL;
	}

	Dataset *dataset = NULL;
	size_t grid_letters = 0;
	size_t word_letters = 0;
	struct analysis *analysis = analysis_run(matrix);
	if (!analysis) {
		warnx("%s: the analysis found no grid", image_path);
	} else {
		Dataset *grid =
		    dataset_from_grid(analysis, labels, rows, cols);
		// the words are only used if the grid matches its labels
		Dataset *words = grid ? words_dataset(image_path, analysis)
				      : NULL;
		grid_letters = grid ? grid->size : 0;
		word_letters = words ? words->size : 0;
		dataset = merge_grid_words(grid, words);
		analysis_destroy(analysis);
	}

	// the matrix must outlive the analysis
	destroy_matrix(matrix);
	free(labels);

	if (dataset) {
		printf("%s: %zu letters (grid %zu, words %zu)\n", image_path,
		       dataset->size, grid_letters, word_letters);
	} else {
		warnx("%s: skipped, cannot build its dataset", image_path);
	}
	return dataset;
}

/*
 * Splits a comma-separated list of paths ("a.png,b.png") in place.
 * Returns the array of paths (to free, the strings stay in `list`) and sets
 * `count`. Empty names are ignored. NULL if the allocation fails.
 */
static char **split_paths(char *list, size_t *count) {
	size_t max = 1;
	for (const char *c = list; *c; c++) {
		max += *c == ',';
	}

	char **paths = malloc(max * sizeof(char *));
	if (!paths) {
		return NULL;
	}
	*count = 0;
	for (char *name = strtok(list, ","); name; name = strtok(NULL, ",")) {
		paths[(*count)++] = name;
	}
	return paths;
}

// Parses a positive integer argument, exits with an error if it is not one
static size_t parse_size(const char *text, const char *name) {
	char *end = NULL;
	unsigned long value = strtoul(text, &end, 10);

	if (*text == '\0' || *end != '\0' || value == 0) {
		errx(EXIT_FAILURE, "%s must be a positive integer: %s", name,
		     text);
	}
	return (size_t)value;
}

// Parses a positive learning rate, exits with an error if it is not one
static double parse_rate(const char *text) {
	char *end = NULL;
	double value = strtod(text, &end);

	if (*text == '\0' || *end != '\0' || value <= 0.0) {
		errx(EXIT_FAILURE, "learning_rate must be positive: %s", text);
	}
	return value;
}

// Prints the global recognition rate, then the rate of every letter
static void print_results(const char *title, double rate,
			  const size_t *correct, const size_t *total,
			  size_t size) {
	size_t recognized = 0;
	for (int k = 0; k < LETTER_OUTPUT_SIZE; k++) {
		recognized += correct[k];
	}
	printf("\nRecognition on %s: %.2f %% (%zu/%zu)\n", title,
	       rate * 100.0, recognized, size);
	printf("\nLetter  recognized  rate\n");

	for (int k = 0; k < LETTER_OUTPUT_SIZE; k++) {
		if (total[k] == 0) {
			printf("  %c        0/0       -\n", 'A' + k);
		} else {
			printf("  %c     %3zu/%-3zu   %6.1f %%\n", 'A' + k,
			       correct[k], total[k],
			       100.0 * (double)correct[k] /
				   (double)total[k]);
		}
	}
}

/* Warns if a test image is also used for the training. */
static void warn_if_training(const char *test, char **images, size_t count) {
	for (size_t i = 0; i < count; i++) {
		if (strcmp(test, images[i]) == 0) {
			warnx("%s is also a training image: its test result "
			      "means nothing",
			      test);
		}
	}
}

/*
 * Evaluates the network on every test image (tests[i] is NULL if the image
 * could not be used), then on all of them together if there are several.
 */
static void evaluate_tests(NeuralNetwork *network, char **paths,
			   Dataset **tests, size_t count) {
	size_t correct[LETTER_OUTPUT_SIZE];
	size_t total[LETTER_OUTPUT_SIZE];
	Dataset **valid = malloc(count * sizeof(Dataset *));
	size_t nb_valid = 0;

	for (size_t i = 0; i < count; i++) {
		if (!tests[i]) {
			warnx("test image %s: skipped, it could not be used",
			      paths[i]);
			continue;
		}
		if (valid) {
			valid[nb_valid++] = tests[i];
		}
		double rate =
		    letter_evaluate(network, tests[i], correct, total);
		char title[512];
		snprintf(title, sizeof(title), "the test image %s", paths[i]);
		print_results(title, rate, correct, total, tests[i]->size);
	}

	if (nb_valid > 1) {
		Dataset *all = dataset_concat(valid, nb_valid);
		if (all) {
			double rate =
			    letter_evaluate(network, all, correct, total);
			print_results("all the test images", rate, correct,
				      total, all->size);
			dataset_free(all);
		}
	}
	free(valid);
}

int main(int argc, char **argv) {
	size_t hidden_size = LETTER_HIDDEN_SIZE;
	size_t epochs = DEFAULT_EPOCHS;
	double learning_rate = DEFAULT_LEARNING_RATE;
	size_t batch_size = DEFAULT_BATCH_SIZE;
	char *test_list = NULL;
	int augment = 0;

	int option;
	while ((option = getopt(argc, argv, "n:e:r:b:t:ach")) != -1) {
		switch (option) {
		case 'n':
			hidden_size = parse_size(optarg, "hidden_size");
			break;
		case 'e':
			epochs = parse_size(optarg, "epochs");
			break;
		case 'r':
			learning_rate = parse_rate(optarg);
			break;
		case 'b':
			batch_size = parse_size(optarg, "batch_size");
			break;
		case 't':
			test_list = optarg;
			break;
		case 'a':
			augment |= AUGMENT_BOLD;
			break;
		case 'c':
			augment |= AUGMENT_NARROW;
			break;
		case 'h':
			usage(argv[0], EXIT_SUCCESS);
			break;
		default:
			usage(argv[0], EXIT_FAILURE);
		}
	}

	// the arguments left after the options are the images
	char **images = argv + optind;
	size_t nb_images = (size_t)(argc - optind);
	int default_training = nb_images == 0;
	char default_test[] = DEFAULT_TEST;
	if (default_training) {
		images = default_images;
		nb_images = NB_DEFAULT_IMAGES;
		augment = AUGMENT_BOLD | AUGMENT_NARROW;
		if (!test_list) {
			test_list = default_test;
		}
	}

	// same seed every run, so that two trainings can be compared
	srand(SEED);

	// an image that fails is skipped, the others are still used
	Dataset **parts = malloc(nb_images * sizeof(Dataset *));
	if (!parts) {
		errx(EXIT_FAILURE, "cannot allocate the datasets");
	}
	size_t nb_parts = 0;
	for (size_t i = 0; i < nb_images; i++) {
		Dataset *part = image_dataset(images[i]);
		if (part) {
			parts[nb_parts++] = part;
		}
	}

	// test datasets, built now so that their warnings come first
	char **test_paths = NULL;
	size_t nb_tests = 0;
	Dataset **tests = NULL;
	if (test_list) {
		test_paths = split_paths(test_list, &nb_tests);
		tests = calloc(nb_tests > 0 ? nb_tests : 1, sizeof(Dataset *));
		if (!test_paths || !tests) {
			errx(EXIT_FAILURE, "cannot allocate the tests");
		}
		for (size_t i = 0; i < nb_tests; i++) {
			warn_if_training(test_paths[i], images, nb_images);
			tests[i] = image_dataset(test_paths[i]);
		}
	}
	IMG_Quit();

	if (nb_parts == 0) {
		free(parts);
		errx(EXIT_FAILURE, "no usable image, nothing to train on");
	}

	Dataset *dataset = dataset_concat(parts, nb_parts);
	for (size_t i = 0; i < nb_parts; i++) {
		dataset_free(parts[i]);
	}
	free(parts);
	if (!dataset) {
		errx(EXIT_FAILURE, "cannot build the training dataset");
	}
	printf("Training on %zu of the %zu images\n", nb_parts, nb_images);

	// the network learns on the augmented set, but the rate on the training
	// data is measured on the real letters only
	Dataset *train_set = dataset;
	if (augment) {
		train_set = dataset_augment(dataset, augment);
		if (!train_set) {
			dataset_free(dataset);
			errx(EXIT_FAILURE, "cannot augment the dataset");
		}
		printf("Augmented with%s%s letters: %zu examples\n",
		       augment & AUGMENT_BOLD ? " bold" : "",
		       augment & AUGMENT_NARROW ? " narrow" : "",
		       train_set->size);
	}

	NeuralNetwork *network = neural_network_create(
	    LETTER_INPUT_SIZE, hidden_size, LETTER_OUTPUT_SIZE);
	if (!network) {
		errx(EXIT_FAILURE, "cannot create the network");
	}

	printf("\nNetwork %d -> %zu -> %d, %zu epochs, learning rate %g, "
	       "batch size %zu, %zu examples\n",
	       LETTER_INPUT_SIZE, hidden_size, LETTER_OUTPUT_SIZE, epochs,
	       learning_rate, batch_size, train_set->size);

	clock_t start = clock();
	neural_network_train(network, train_set, epochs, learning_rate,
			     batch_size);
	printf("Training time: %.1f s\n",
	       (double)(clock() - start) / CLOCKS_PER_SEC);

	size_t correct[LETTER_OUTPUT_SIZE];
	size_t total[LETTER_OUTPUT_SIZE];
	double rate = letter_evaluate(network, dataset, correct, total);
	print_results("the training data", rate, correct, total,
		      dataset->size);

	if (test_list) {
		evaluate_tests(network, test_paths, tests, nb_tests);
	}

	// the default training replaces the network of the application, the
	// others get one file per hidden size, e.g. letters_64.txt
	char save_path[64];
	if (default_training) {
		snprintf(save_path, sizeof(save_path), "%s",
			 LETTER_NETWORK_PATH);
	} else {
		snprintf(save_path, sizeof(save_path),
			 SAVE_DIR "/letters_%zu.txt", hidden_size);
	}
	if (neural_network_save(network, save_path) == -1) {
		warnx("cannot save the network to %s", save_path);
	} else {
		printf("\nNetwork saved to %s\n", save_path);
	}

	for (size_t i = 0; i < nb_tests; i++) {
		dataset_free(tests[i]);
	}
	free(tests);
	free(test_paths);
	neural_network_destroy(network);
	if (train_set != dataset) {
		dataset_free(train_set);
	}
	dataset_free(dataset);
	return EXIT_SUCCESS;
}
