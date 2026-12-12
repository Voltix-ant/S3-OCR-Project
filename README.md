# S3-OCR-Project

## User Interface module

This module handles the graphical interface of the application, built
with SDL2 to ensure performance and memory safety.

### Architecture & Features

- **Responsive layout.** The window is resizable (`SDL_WINDOW_RESIZABLE`).
The control panel and preview zones are calculated using dynamic formulas to
adapt to any screen.
- **Preview ratio preservation.** The `get_fitted_rect` function allows the
preview image and text textures to keep their original proportions.
- **Custom buttons.** Button text is rendered via pre-loaded PNG images
to bypass `SDL_ttf` constraints.
- **Buttons' behavior.** The event loop relies on an `update_buttons` function
returning the clicked button's index, centralizing execution logic in the
`main` function.
- **Manual rotation slider.** Manual image rotation uses `double` precision for
fluid, sub-degree adjustments.
- **Preview / Result view switching.** Two toggle buttons (`Preview` and `Result`)
positioned below the preview frame allow switching between the input image (with
rotation slider and alignment grid) and the solved output image (displayed static
and unrotated).
- **Context-aware button states.** Button interactivity (`is_active`) updates
automatically according to the current state: `Save image` and `Result` remain
disabled until an analysis completes, while `Auto rotate` and `Start analysis`
lock when viewing the result.
- **Solved image export.** Clicking `Save image` exports the full-resolution
solved `SDL_Surface` (`res_img`) directly to `result.png` via `IMG_SavePNG`,
preserving native image dimensions regardless of window scaling.

## Pretreatment module

This module prepares the raw input images for the neural network by correcting
lighting, noise, and alignment.

### Features

- **Color-aware Grayscale (`grayscale`):** Blends standard perceptual luminance
(`0.299 R + 0.587 G + 0.114 B`) with the minimum RGB channel (`min(R, G, B)`).
Colored word lists (e.g., red or blue ink on white backgrounds) are mapped to
dark gray values so they do not fade or erode during binarization.
- **Bradley-Roth Adaptive Thresholding (`adaptive_threshold`):** Binarizes the
image using an integral image to compute local window means (`half_zone = w / 32`).
Pixels are classified as ink only when they satisfy both a relative threshold
(`r < local_mean * 0.88`) and a minimum absolute contrast (`local_mean - r >= 25.0`),
preventing paper creases and soft shadows from becoming noise while keeping faint
characters intact.
- **BFS Connected-Component Denoising (`denoise_binarized`):** Runs a
Breadth-First Search (BFS) over black connected components to evaluate pixel
area, bounding box dimensions (`bw`, `bh`), and ink density (`area / (bw * bh)`).
Removes isolated speckles (`area < 18`), outer grid borders, thin horizontal or
vertical grid dashes, and low-density grid intersections (`density < 0.15`)
without erasing thin letters such as `I` or `T`.
- **Optional Gaussian Blur (`gaussian_blur`):** Implements a $3 \times 3$
smoothing kernel (`[1 2 1; 2 4 2; 1 2 1] / 16`) for noisy inputs (disabled by
default in the main pipeline so thin grid lines do not bleed into adjacent
characters).
- **Bilinear Rotation & Matrix Conversion (`rotate_surface`, `surface_to_matrix`):**
Rotates `SDL_Surface` buffers by arbitrary angles using bilinear interpolation
and converts processed surfaces into `struct matrix` structures for the analysis
module.

## Analysis module

This module takes a preprocessed image of a word search puzzle and finds the
letter grid and the word list. For each letter, it provides a 28x28 image that
can be given to the neural network. It does **not** call the neural network
itself.

### Requirements

- The input image must be **binarised** and **correctly rotated**.
- It is given as a `struct matrix` (defined in `analysis/src/matrix.h`), where
  `0` is a black pixel (ink) and `255` a white pixel.
- Current limits: one grid per image, one word per line in the word list,
  simple images (no title, instructions or illustration).

### Usage

1. Include the header `analysis/src/analysis.h`.
2. Call `analysis_run(mat)` with the matrix of the image. It returns a
   `struct analysis *` (called `a` below), or `NULL` if the analysis failed
   (for example if no grid was found).
3. Read the results with the functions below, always by giving `a` as the
   first parameter. Do not read the fields of the struct directly.
4. When you are done, call `analysis_destroy(a)`.

```c
struct matrix *mat = /* binarised and rotated image */;
struct analysis *a = analysis_run(mat);
if (!a) {
    /* analysis failed */
}

/* ... use a ... */

analysis_destroy(a);
destroy_matrix(mat);   /* the analysis does not own the matrix */
```

### Functions

#### Letter grid

| Function | Description |
|---|---|
| `analysis_grid_rows(a)` | Number of rows of the letter grid |
| `analysis_grid_cols(a)` | Number of columns of the letter grid |
| `analysis_grid_letter(a, y, x)` | 28x28 image of the letter at row `y`, column `x` |
| `analysis_grid_box(a, y, x)` | Position of this letter in the original image |

#### Words

All the word lists found in the image are seen as **one single list**, from
top to bottom.

| Function | Description |
|---|---|
| `analysis_nb_words(a)` | Number of words detected |
| `analysis_word_len(a, i)` | Number of letters of the word of index `i` |
| `analysis_word_letter(a, i, j)` | 28x28 image of the letter of index `j` in the word of index `i` |
| `analysis_word_box(a, i, j)` | Position of this letter in the original image |

#### Debug

`analysis_save_debug(a, s)` saves two images with the detected areas drawn on
them: `macro_zones.png` (grid and word list zones) and `letter_grid.png` (one
rectangle per letter). `s` is the `SDL_Surface` of the image, already rotated
the same way as the matrix given to `analysis_run`. It returns `0` on success
and `-1` on error.

### Things to know

- **Indices start at 0.** There is no bounds checking : `y < analysis_grid_rows(a)`,
  `x < analysis_grid_cols(a)`, `i < analysis_nb_words(a)` and
  `j < analysis_word_len(a, i)` must be respected.
- **Free the letter images.** `analysis_grid_letter()` and
  `analysis_word_letter()` return a new `struct matrix` each time. Free it with
  `destroy_matrix()` once it has been given to the neural network.
- **28x28 format.** The letter is resized keeping its aspect ratio (a thin
  letter like `I` stays thin) and centered in the 28x28 matrix, with a margin
  around it. Pixels are in grey levels, black ink (`0`) on white background
  (`255`).
- **The matrix must stay valid.** The matrix given to `analysis_run()` is not
  copied : it must not be destroyed before `analysis_destroy(a)`.
- **Letter positions.** `analysis_grid_box()` and `analysis_word_box()` return a
  `struct box` (defined in `components.h`) with the coordinates of the letter
  in the image, `x1`, `y1`, `x2`, `y2` included. It is useful to draw the solved
  grid on the image.
- **Warnings.** If a row of the grid does not have the same number of letters as
  the others, a warning is printed. It usually means a letter was missed or split
  in two.

## Neural network module

A multilayer perceptron with one hidden layer (sigmoid), a softmax output and
a cross-entropy loss, trained by mini-batch gradient descent. Layer sizes are
parameters: the proof of concept uses 2 → 4 → 2, the letter recognizer uses
784 → n → 26 (one input per pixel of the 28x28 letters of the analysis
module, one output per letter of the alphabet).

### Files

| File | Content |
|---|---|
| `neural_network.c/h` | Network creation, forward pass, backpropagation, training |
| `activation.c/h`, `loss.c/h` | Sigmoid, softmax and cross-entropy |
| `gradient.c/h` | Gradient of every weight and bias, summed over a batch |
| `neural_save.c/h` | Saving and loading a network |
| `letters.c/h` | Letter recognition on top of the generic network |
| `dataset.c/h` | Training examples built from the analysis of an image |
| `train_main.c` | Training program of the letter network (`./train`) |
| `neural_network_main.c` | XNOR proof of concept (`./neural_network_test`) |

### Recognizing a letter

The application loads the trained network once, then calls
`letter_recognize` on every 28x28 letter returned by the analysis module:

```c
#include "neural_network/src/letters.h"
#include "neural_network/src/neural_save.h"

NeuralNetwork *net = neural_network_load(LETTER_NETWORK_PATH);

struct matrix *img = analysis_grid_letter(a, row, col);
double confidence;
char letter = letter_recognize(net, img, &confidence); // 'A' to 'Z'
destroy_matrix(img);

neural_network_destroy(net);
```

| Function | Description |
|---|---|
| `letter_recognize(net, img, &conf)` | Letter of a 28x28 image (`0` = ink, `255` = background), and its probability in `conf` (can be `NULL`). Returns `'?'` if the image is not 28x28 or if `net` is `NULL` or is not a 784 → n → 26 network |
| `letter_matrix_to_input(img, input)` | Converts a 28x28 image into 784 values: `1.0` for ink, `0.0` for background |
| `letter_to_expected(c, expected)` | One-hot vector of 26 values for the letter `c` |
| `letter_from_output(output)` | Letter with the highest of the 26 outputs |
| `letter_evaluate(net, dataset, correct, total)` | Recognition rate on a dataset (0 to 1), and per letter if `correct` and `total` are not `NULL` |

- `LETTER_NETWORK_PATH` (in `letters.h`) is the network loaded by default by
  the application: `neural_network/saves/letters_default.txt`, the only
  network kept in the repository. Another network trained with `./train` can
  be given as second argument:

  ```sh
  ./ocr img_test/lvl2-img2.png                                   # default
  ./train -n 64 -a -c img_training_dataset/*.png                 # letters_64.txt
  ./ocr img_test/lvl2-img2.png neural_network/saves/letters_64.txt
  ```

  The paths are relative: run the application from the repository root.
- If the file cannot be loaded, the application prints a warning and keeps
  running: every letter is then recognized as `'?'`.

### Training the letter network

```sh
make train
./train                                           # default network (run from the repository root)
./train [-n hidden_size] [-e epochs] [-r learning_rate] [-b batch_size] \
        [-t test.png,test2.png] [-a] [-c] [image.png ...]
./train -n 64 -a -c -t img_test/lvl2-img2.png img_training_dataset/*.png
./train -h                                        # help
```

Default values: 128 hidden neurons, 30 epochs, learning rate 0.5, batches of
16. Each image needs its labels in a `.txt` file of the same name
(`img_training_dataset/lvl1-img2.png` → `img_training_dataset/lvl1-img2.txt`).

**Default network.** `./train` without image trains the network of the
application: all the images of `img_training_dataset/`, with both
augmentations (`-a` and `-c`), tested on `img_test/lvl2-img2.png` (unless
`-t` is given), and saved to `neural_network/saves/letters_default.txt`,
which replaces the network loaded by `./ocr`. The seed is fixed, so this
gives back exactly the network of the repository.

**Other trainings.** With images on the command line, the network is saved
to `neural_network/saves/letters_<hidden_size>.txt` and the default network is
not touched. These files are not kept in the repository (see `.gitignore`).

The program:

1. loads each image and applies the same pretreatment as `main.c`
   (grayscale, gaussian blur, straightening like the "Auto rotate" button,
   adaptive threshold, denoise). The orientation step of "Auto rotate"
   (upside-down grids) is not done, as it needs the network being trained;
2. runs the analysis on it and builds one example per letter of the grid,
   labelled by its `.txt` file, and one per letter of the word list if the
   image has a `.words` file. An image that cannot be opened, has no valid
   label file or whose grid does not match its labels is skipped with a
   warning;
3. trains a new network on the letters of all the remaining images (the
   random seed is fixed, so two runs with the same arguments give the same
   result);
4. prints the training time, the recognition rate on the training data and
   the rate of every letter, then the same for each test image given with
   `-t` (comma-separated) and for all the test images together;
5. saves the network (see above for the file name).

The test images are never used for the training: their rate shows how the
network recognizes letters it has never seen, which the rate on the training
data cannot show. A test image that cannot be used is reported and skipped.

With `-a`, every training letter is also given to the network in a bolder
version (`letter_dilate`: each pixel takes the darkest value of itself and
its 4 neighbours, so the strokes grow by one pixel on each side). This
teaches the network bold fonts it has never seen, like the monospace bold
font of `lvl2-img2`. The training set is twice as large, so the training is
twice as long.

With `-c`, every training letter is also given in a narrower version
(`letter_squeeze`: its width is multiplied by 0.75, then it is resized and
centered like `letter_to_28`). In a monospace font every letter has the same
width, so wide letters like M, W or O are compressed: without this, the
network confuses them with H, N and D. `-a` and `-c` can be combined
(`-a -c`: three times more examples).

The test images and the rate on the training data always use the real
letters only.

Only `letters_default.txt` is kept in the repository (see `.gitignore`): a
300 neuron network is about 6 MB of text.

If the pretreatment of `main.c` changes, `train_main.c` must be changed in the
same way, otherwise the network learns on letters that the application will
never see.

### Training and test images

| Folder | Content | Use |
|---|---|---|
| `img_training_dataset/` | `lvl1-img1`, `lvl1-img2`, `lvl1-img3`, `lvl2-img1`, with their `.txt` and `.words` | Training only |
| `img_test/` | `lvl2-img2` (with its `.txt` and `.words`) | Test only (`-t`) |
| `img_test/` | Copies of the other images, `other_1.png` | Images to try `./ocr` on |

- An image is either a training image or a test image, never both: a test
  image used for the training would give a meaningless result (`train` warns
  about it).
- `lvl2-img2` is the only image never used for the training: its rate shows
  how the network recognizes a font it has never seen.
- To add a training image, put it in `img_training_dataset/` with its `.txt`
  (and `.words`), add it to `default_images` in `train_main.c`, then run
  `./train` again.
  Keep the repository light: only images that bring new fonts or noise.

### Results (cross-validation on the level 1 images)

Each level 1 image is used once as test image, the network being trained on
the two others (`-e 30 -r 0.5 -b 16`, fixed seed). The three images have
different fonts, so the test rate measures letters of a font never seen.

| Hidden neurons | Test img1 (289) | Test img2 (144) | Test img3 (224) | All (657) | Training time |
|---|---|---|---|---|---|
| 64 | 98.27 % | 90.28 % | 96.43 % | 95.89 % | 4.0 s |
| 128 | 98.96 % | 91.67 % | 96.43 % | 96.50 % | 8.2 s |
| 192 | 98.96 % | 92.36 % | 96.43 % | 96.65 % | 12.2 s |
| 256 | 98.96 % | 91.67 % | 96.43 % | 96.50 % | 15.7 s |

The rate on the training data is 100 % in every case. Beyond 128 neurons the
test rate does not improve (1 letter of 657) while the training time keeps
growing: 128 is the default size. `lvl1-img2`, whose bold rounded font is the
furthest from the others, is the hardest to recognize.

### Results of the default network

Trained on the 1 055 letters (grids and word lists) of
`img_training_dataset/`, tested on the 244 letters of `img_test/lvl2-img2.png`
(monospace bold font, never seen):

| Training | Examples | Training time | Test `lvl2-img2` |
|---|---|---|---|
| No augmentation | 1 055 | 14.7 s | 85.25 % (208/244) |
| `-a` (bold) | 2 110 | 28.8 s | 87.70 % (214/244) |
| `-c` (narrow) | 2 110 | 30.8 s | 95.90 % (234/244) |
| `-a -c` (default network) | 3 165 | 46.0 s | 97.54 % (238/244) |

The 6 errors left are the 4 W (read as N), 1 I and 1 M. With 3 other seeds,
128 neurons and a learning rate of 0.5 give 97.27 % on average, the best of
the sizes (32, 64, 128) and rates (0.1, 0.5, 1) tried.

### Label files

Each training or test image `<name>.png` has a `<name>.txt` file next to it
with the letters of its grid: one line per row of the grid, every row with
the same number of letters.

```
PXUTSINIUPRVGBMDD
EHAASPOJPETBEQZLC
...
```

`labels_read_grid` accepts `\r\n` line endings and empty lines at the end of
the file, and refuses lines of different lengths or with other characters
than letters.

An image can also have a `<name>.words` file with its word list: one word
per line, in the order of the list on the image (top to bottom, then the
next list).

```
IMAGINE
RELAX
...
```

The words are only used if the grid of the image matches its labels. If the
analysis does not find the same number of words, the whole word list of the
image is skipped (the order of the words would be unsure); if only the length
of a word differs, that word alone is skipped. A warning tells which.

### Datasets

| Function | Description |
|---|---|
| `labels_read_grid(path, &rows, &cols)` | Reads a label file. Returns `rows * cols` letters (`grid[y * cols + x]`) to free, or `NULL` |
| `dataset_from_grid(a, labels, rows, cols)` | One example per letter of the grid found by the analysis. `NULL` if the grid found is not `rows` x `cols` |
| `labels_read_words(path, &count)` | Reads a `.words` file. Returns `count` words in uppercase, to free with `labels_free_words`, or `NULL` |
| `dataset_from_words(a, words, count)` | One example per letter of the word list found by the analysis. `NULL` if the number of words is not `count` |
| `dataset_concat(datasets, count)` | New dataset with a copy of all the examples, the sources can then be freed |
| `dataset_free(dataset)` | Frees a dataset created by the functions above (never a `Dataset` built by hand, like the XNOR one) |

The check of `dataset_from_grid` compares with `analysis_grid_cols`, which is
the length of the first row only. When the analysis prints `WARNING : row ...
has ... letters`, some letters of the image are shifted and its labels are
wrong: do not train on it.

### Proof of concept (XNOR)

```sh
make neuralnetwork
./neural_network_test   # run from the repository root
```

The program trains the network on the function not(A).not(B) + A.B for 2000
epochs, saves it to `neural_network/saves/xnor.txt`, reloads it and checks
that both networks give the same outputs.

### Generic network

| Function | Description |
|---|---|
| `neural_network_create(in, hidden, out)` | New network with Xavier-initialized weights, or `NULL` |
| `neural_network_train(net, dataset, epochs, rate, batch)` | Mini-batch training: the examples are shuffled at every epoch, then the weights are updated once per batch of `batch` examples (`1` = stochastic gradient descent). Call `srand` before for reproducible results |
| `neural_network_forward(net, input)` | Computes `net->hidden` and `net->output` |
| `neural_network_predict(net, input, output)` | Writes the output probabilities into `output` |
| `neural_network_save(net, path)` | Saves the network to a text file, returns `0` or `-1` |
| `neural_network_load(path)` | Loads a saved network of any size, or `NULL` if the file is invalid |
| `neural_network_destroy(net)` | Frees the network |

### Save file format

Text file: a version header `NN 1`, the three layer sizes, then the hidden
weights, hidden biases, output weights and output biases, written with 17
significant digits so that reloading is exact.

## Solver

### Build :
```
make solver
```

### Usage
```
./solver <grid_file> <word>
```
The grid file contains one row of letters per line, all rows of the same
length. The program prints the position of the first and last letters of
the word, `(x0,y0)(x1,y1)`, or `Not found`.

## Render Module

This module is used to generate the final image with the found words highlighted

### Usage

| Function | Description |
|---|---|
| `draw_solution(s, a, words, nb_words)` | Draw the solution on the surface `s` which must be oriented same as the surface used for the analysis `a`. It neads a list `words` of `struct found_word` defined in `common/src/word_result.h`, it also needs the size `nb_words` of the list |

## Link module

This module connects the analysis, the neural network and the solver. It is
called in `main.c` when the "Start analysis" button is pressed, once the image
has been rotated and analysed.

### Usage

1. Include the header `link/src/link.h`.
2. Call `solve_analysis(a, net, &nb_words)` with the result of `analysis_run`
   and the letter network loaded by `main.c`.
3. Give the returned list to `draw_solution`.
4. Free the list with `free()`.

### Functions

| Function | Description |
|---|---|
| `solve_analysis(a, net, &nb_words)` | Recognizes the grid and the words with the network, solves every word and returns a list of `struct found_word` of size `nb_words`, or `NULL` on error |

### Steps

1. Every letter of the grid (`analysis_grid_letter`) is given to
   `letter_recognize`, then its 28x28 matrix is destroyed.
2. The grid is written to a temporary file `grid_tmp.txt`, one row of
   uppercase letters per line, then loaded with `get_grid` and deleted.
3. Every word of the word list (`analysis_word_letter`) is recognized the same
   way.
4. `solve` is called for each word, and each result is printed in the
   terminal: `WORD : (x0,y0)(x1,y1)` or `WORD : Not found`.
5. The strings, the word list and the grid are freed before returning.

### Things to know

- **Same order as the analysis.** The list has one `struct found_word` per word
  of `analysis_nb_words(a)`: `words[i]` is the result of the word of index `i`,
  which is what `draw_solution` expects.
- **Fields.** `found` is `1` if the word was found, `0` otherwise. `r1`, `c1`
  are the row and column of the first letter, `r2`, `c2` those of the last
  letter.
- **Without network.** If the network could not be loaded, every letter is
  recognized as `'?'`: words made only of `'?'` are then reported as found.
- **Build.** The sources are in `link/src/` and are compiled with the whole
  project (`LINK_SRC` in the `Makefile`). They use the analysis, the neural
  network and the solver, so they are not part of the test targets of each
  module.
