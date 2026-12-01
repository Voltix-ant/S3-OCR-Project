#ifndef ORIENTATION_H
#define ORIENTATION_H

#include <stdlib.h>
#include "components.h"
#include "analysis.h"
#include "neural_network/src/letters.h"
#include "neural_network/src/neural_save.h"

int find_orientation(NeuralNetwork *net, const struct analysis *a);
double normalize_angle(double angle);

#endif
