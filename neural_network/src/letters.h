#ifndef LETTERS_H
#define LETTERS_H

#include "matrix.h"
#include "neural_network.h"

#define LETTER_SIDE 28
#define LETTER_INPUT_SIZE (LETTER_SIDE * LETTER_SIDE)
#define LETTER_HIDDEN_SIZE 300
#define LETTER_OUTPUT_SIZE 26

// Network loaded by the application.
#define LETTER_NETWORK_PATH "neural_network/saves/letters_128.txt"

// Creates a neural network with the rights layers to recognize letters
NeuralNetwork *letter_network_create(void);

// Transform the letter image as a matrix into a list of double 
// to send to the network
int letter_matrix_to_input(const struct matrix *image, double *input);

// Creates the vector that contain the exact result of the 
// network for a letter
int letter_to_expected(char letter, double *expected);

// Returns the letter the network has in output
char letter_from_output(const double *output);

// Do the forward pass for a letter matrix and put the confidence inside 
// the parameter "confidence"
char letter_recognize(NeuralNetwork *network, const struct matrix *image,
		      double *confidence);

// Evaluates the efficiency of the neural network for a given dataset
double letter_evaluate(NeuralNetwork *network, const Dataset *dataset,
		       size_t correct[LETTER_OUTPUT_SIZE],
		       size_t total[LETTER_OUTPUT_SIZE]);

#endif
