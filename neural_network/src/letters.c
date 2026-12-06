#include "letters.h"
#include <ctype.h>
#include <math.h>
#include <string.h>

NeuralNetwork *letter_network_create(void) {
	return neural_network_create(LETTER_INPUT_SIZE, LETTER_HIDDEN_SIZE,
				     LETTER_OUTPUT_SIZE);
}

int letter_matrix_to_input(const struct matrix *image, double *input) {
	if (!image || image->width != LETTER_SIDE ||
	    image->height != LETTER_SIDE) {
		return -1;
	}

	for (size_t y = 0; y < LETTER_SIDE; y++) {
		for (size_t x = 0; x < LETTER_SIDE; x++) {
			input[y * LETTER_SIDE + x] =
			    1.0 - image->data[y][x] / 255.0;
		}
	}
	return 0;
}

int letter_to_expected(char letter, double *expected) {
	if (!isalpha((unsigned char)letter)) {
		return -1;
	}
	int index = toupper((unsigned char)letter) - 'A';

	for (int k = 0; k < LETTER_OUTPUT_SIZE; k++) {
		expected[k] = k == index ? 1.0 : 0.0;
	}
	return 0;
}

/* Index of the highest of the LETTER_OUTPUT_SIZE outputs. */
static int best_output(const double *output) {
	int best = 0;

	for (int k = 1; k < LETTER_OUTPUT_SIZE; k++) {
		if (output[k] > output[best]) {
			best = k;
		}
	}
	return best;
}

char letter_from_output(const double *output) {
	return (char)('A' + best_output(output));
}

char letter_recognize(NeuralNetwork *network, const struct matrix *image,
		      double *confidence) {
	double input[LETTER_INPUT_SIZE];

	// a network of another shape (e.g. xnor.txt) would read out of bounds
	if (!network || network->input_size != LETTER_INPUT_SIZE ||
	    network->output_size != LETTER_OUTPUT_SIZE ||
	    letter_matrix_to_input(image, input) == -1) {
		return '?';
	}

	neural_network_forward(network, input);
	int best = best_output(network->output);

	if (confidence) {
		*confidence = network->output[best];
	}
	return (char)('A' + best);
}

double letter_evaluate(NeuralNetwork *network, const Dataset *dataset,
		       size_t correct[LETTER_OUTPUT_SIZE],
		       size_t total[LETTER_OUTPUT_SIZE]) {
	if (!network || !dataset || dataset->size == 0) {
		return 0.0;
	}

	size_t good[LETTER_OUTPUT_SIZE] = {0};
	size_t count[LETTER_OUTPUT_SIZE] = {0};
	size_t recognized = 0;

	for (size_t i = 0; i < dataset->size; i++) {
		const TrainingExample *example = &dataset->examples[i];

		neural_network_forward(network, example->input);
		char expected = letter_from_output(example->expected);
		char found = letter_from_output(network->output);

		count[expected - 'A']++;
		if (found == expected) {
			good[expected - 'A']++;
			recognized++;
		}
	}

	if (correct) {
		memcpy(correct, good, sizeof(good));
	}
	if (total) {
		memcpy(total, count, sizeof(count));
	}
	return (double)recognized / (double)dataset->size;
}

void letter_dilate(const double *input, double *output) {
	for (int y = 0; y < LETTER_SIDE; y++) {
		for (int x = 0; x < LETTER_SIDE; x++) {
			// the pixel and its 4 neighbours inside the image
			const int dy[5] = {0, -1, 1, 0, 0};
			const int dx[5] = {0, 0, 0, -1, 1};
			double ink = 0.0;

			for (int k = 0; k < 5; k++) {
				int ny = y + dy[k];
				int nx = x + dx[k];
				if (ny < 0 || ny >= LETTER_SIDE || nx < 0 ||
				    nx >= LETTER_SIDE) {
					continue;
				}
				double v = input[ny * LETTER_SIDE + nx];
				if (v > ink) {
					ink = v;
				}
			}
			output[y * LETTER_SIDE + x] = ink;
		}
	}
}

/* Value of the letter at the real position (x, y), interpolated between
 * the 4 nearest pixels (bilinear), 0 outside of the image. */
static double sample(const double *image, double x, double y) {
	int x0 = (int)floor(x);
	int y0 = (int)floor(y);
	double fx = x - x0;
	double fy = y - y0;
	double value = 0.0;

	for (int dy = 0; dy <= 1; dy++) {
		for (int dx = 0; dx <= 1; dx++) {
			int px = x0 + dx;
			int py = y0 + dy;
			if (px < 0 || px >= LETTER_SIDE || py < 0 ||
			    py >= LETTER_SIDE) {
				continue;
			}
			double wx = dx ? fx : 1.0 - fx;
			double wy = dy ? fy : 1.0 - fy;
			double weight = wx * wy;
			value += weight * image[py * LETTER_SIDE + px];
		}
	}
	return value;
}

void letter_squeeze(const double *input, double *output, double factor) {
	// box of the ink in the input
	int x1 = LETTER_SIDE, y1 = LETTER_SIDE, x2 = -1, y2 = -1;
	for (int y = 0; y < LETTER_SIDE; y++) {
		for (int x = 0; x < LETTER_SIDE; x++) {
			if (input[y * LETTER_SIDE + x] > 0.05) {
				x1 = x < x1 ? x : x1;
				x2 = x > x2 ? x : x2;
				y1 = y < y1 ? y : y1;
				y2 = y > y2 ? y : y2;
			}
		}
	}
	if (x2 < 0) {
		memcpy(output, input, LETTER_INPUT_SIZE * sizeof(double));
		return;
	}

	// narrower box, then the same resize and centering as letter_to_28
	double box_w = x2 - x1 + 1;
	double box_h = y2 - y1 + 1;
	double squeezed_w = box_w * factor;
	double longest = squeezed_w > box_h ? squeezed_w : box_h;
	double scale = LETTER_SIDE / longest;
	int new_w = (int)round(squeezed_w * scale);
	int new_h = (int)round(box_h * scale);
	new_w = new_w < 1 ? 1 : new_w;
	new_h = new_h < 1 ? 1 : new_h;
	int off_x = (LETTER_SIDE - new_w) / 2;
	int off_y = (LETTER_SIDE - new_h) / 2;

	for (int y = 0; y < LETTER_SIDE; y++) {
		for (int x = 0; x < LETTER_SIDE; x++) {
			int lx = x - off_x;
			int ly = y - off_y;
			if (lx < 0 || lx >= new_w || ly < 0 || ly >= new_h) {
				output[y * LETTER_SIDE + x] = 0.0; // margin
				continue;
			}
			// centre of this pixel, back in the input box
			double sx = x1 + (lx + 0.5) * box_w / new_w - 0.5;
			double sy = y1 + (ly + 0.5) * box_h / new_h - 0.5;
			output[y * LETTER_SIDE + x] = sample(input, sx, sy);
		}
	}
}
