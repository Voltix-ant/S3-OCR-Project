#ifndef LINK_H
#define LINK_H

#include <stddef.h>
#include "analysis/src/analysis.h"
#include "neural_network/src/neural_network.h"
#include "common/src/word_result.h"

struct found_word *solve_analysis(const struct analysis *a,
	NeuralNetwork *net, size_t *nb_words);

#endif
