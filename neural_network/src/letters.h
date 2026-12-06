#ifndef LETTERS_H
#define LETTERS_H

#include "matrix.h"
#include "neural_network.h"

#define LETTER_SIDE 28
#define LETTER_INPUT_SIZE (LETTER_SIDE * LETTER_SIDE)
#define LETTER_HIDDEN_SIZE 128
#define LETTER_OUTPUT_SIZE 26

// Network loaded by the application. (run it from the repository root)
#define LETTER_NETWORK_PATH "neural_network/saves/letters_128.txt"

// Returns a neural network with the right layer sizes to recognize letters
NeuralNetwork *letter_network_create(void);

// Transforms the letter image as a matrix into a list of double
// to send to the network, the image has to be in 28x28
int letter_matrix_to_input(const struct matrix *image, double *input);

// Creates the one hot vector that contains the expected values of the network's
// output for a given letter, returns -1 if there is an error
int letter_to_expected(char letter, double *expected);

// Returns the letter the network has in output
char letter_from_output(const double *output);

// Does the forward pass for a letter matrix and put the confidence inside
// the parameter "confidence", the image has to be in 28x28
// it returns an error return value '?' if a problem arise
// confidence can be NULL
char letter_recognize(NeuralNetwork *network, const struct matrix *image,
		      double *confidence);

// Evaluates the efficiency of the neural network for a given dataset
// returns a rate between 0 and 1, correct and total can be NULL
double letter_evaluate(NeuralNetwork *network, const Dataset *dataset,
		       size_t correct[LETTER_OUTPUT_SIZE],
		       size_t total[LETTER_OUTPUT_SIZE]);

// Writes into `output` a bolder version of the letter `input` (both are
// LETTER_INPUT_SIZE values, 1 = ink): every pixel takes the darkest value
// of itself and its 4 neighbours, so the strokes grow by one pixel on each
// side. Used to train the network on bold fonts it has never seen
void letter_dilate(const double *input, double *output);

// Writes into `output` a narrower version of the letter `input`: its width
// is multiplied by `factor` (0 < factor <= 1), then it is resized and
// centered like letter_to_28 does (longest side of 28 pixels), so that it
// looks like the narrow letters of a monospace font (M, W, O...). An empty
// image is copied as it is
void letter_squeeze(const double *input, double *output, double factor);

#endif
