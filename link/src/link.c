#include <stdio.h>
#include <stdlib.h>
#include "link.h"
#include "common/src/matrix.h"
#include "neural_network/src/letters.h"
#include "grid_solver/src/grid.h"
#include "grid_solver/src/solver.h"


// Frees an array of n strings
static void free_lines(char **lines, size_t n){
	if (!lines){
		return;}
	for (size_t i= 0; i < n; i++){
		free(lines[i]);}
	free(lines);
}



// Gives the letter to the network and destroys it
static char read_letter(NeuralNetwork *net, struct matrix *img){
	char c = letter_recognize(net, img, NULL);
	destroy_matrix(img);
	return c;
}



// Recognizes letters and returns a str by line
static char **read_grid_letters(const struct analysis *a, NeuralNetwork *net){
	size_t rows = analysis_grid_rows(a);
	size_t cols =analysis_grid_cols(a);
	char **lines = calloc(rows, sizeof(char *));
	if (!lines){
		return NULL;}
	for (size_t y = 0; y < rows; y++){
		lines[y] = malloc(cols+ 1);
		if (!lines[y]){
			free_lines(lines, rows);
			return NULL;}
		for (size_t x =0; x < cols; x++){
			lines[y][x] = read_letter(net,
				analysis_grid_letter(a, y, x));}
		lines[y][cols] = '\0';}
	return lines;
}



// Writes rows in a txt file each on one line.
static int write_grid_file(const char *path, char **lines, size_t rows){
	FILE *f = fopen(path, "w");
	if (!f){
		return -1;}
	for (size_t y=0; y < rows; y++){
		fprintf(f, "%s\n", lines[y]);}
	fclose(f);
	return 0;
}



// Recognizes words of the list and returns strings of them
static char **read_words(const struct analysis *a, NeuralNetwork *net,
	size_t nb){
	char **words = calloc(nb, sizeof(char *));
	if (!words){
		return NULL;}
	for (size_t i = 0; i < nb; i++){
		size_t len = analysis_word_len(a, i);
		words[i] = malloc(len +1);
		if (!words[i]){
			free_lines(words, nb);
			return NULL;}
		for (size_t j = 0; j < len; j++){
			words[i][j] = read_letter(net,
				analysis_word_letter(a, i, j));}
		words[i][len] = '\0';}
	return words;
}



// Build grid file, loads and solves
struct found_word *solve_analysis(const struct analysis *a,
	NeuralNetwork *net, size_t *nb_words){
	*nb_words = 0;
	const char *path = "grid_tmp.txt";
	size_t nb = analysis_nb_words(a);
	size_t g_rows = analysis_grid_rows(a);
	char **lines = read_grid_letters(a, net);
	if (!lines){
		return NULL;}
	int err = write_grid_file(path, lines, g_rows);
	free_lines(lines, g_rows);
	if (err == -1){
		return NULL;}
	int rows = 0;
	int cols = 0;
	char **grid = get_grid(path, &rows, &cols);
	remove(path);
	if (!grid){
		return NULL;}
	char **words = read_words(a, net, nb);
	struct found_word *res = calloc(nb, sizeof(struct found_word));
	if (!words || !res){
		free_lines(words, nb);
		free(res);
		free_grid(grid, rows);
		return NULL;}
	for (size_t i = 0; i < nb; i++){
		struct Position start;
		struct Position end;
		res[i].found = solve(grid, rows, cols, words[i], &start, &end);
		if (res[i].found){
			res[i].r1 = (size_t)start.y;
			res[i].c1= (size_t)start.x;
			res[i].r2 = (size_t)end.y;
			res[i].c2 =(size_t)end.x;
			printf("%s : (%d,%d)(%d,%d)\n", words[i],
				start.x, start.y, end.x, end.y);}
		else{
			printf("%s : Not found\n", words[i]);}}
	free_lines(words, nb);
	free_grid(grid, rows);
	*nb_words = nb;
	return res;
}
