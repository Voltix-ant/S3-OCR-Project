#include "ui/src/ui.h"
#include "pretreatment/src/pretreatment.h"
#include "common/src/matrix.h"
#include "analysis/src/analysis.h"
#include "analysis/src/debug_draw.h"

// Automatic rotation :
#include "analysis/src/deskew.h"
#include "analysis/src/orientation.h"

#include "neural_network/src/letters.h"
#include "neural_network/src/neural_save.h"
#include "link/src/link.h"
#include "render/src/solution_image.h"

int main(int argc, char *argv[])
{
	if (argc < 2 || argc > 3)
	{
			printf("Usage: ./ocr image_path [network_path]\n");
			printf("Default network: %s\n", LETTER_NETWORK_PATH);
			return 1;
	}


    // App window and renderer creation
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    if (init_window(&window, &renderer) != 0) return 1;
    SDL_SetWindowMinimumSize(window, 960, 540);
    int win_w = 1920;
    int win_h = 1080;
    
	// Creation of the zones
   	SDL_Rect panel = create_panel_rect(win_w, win_h);
 	SDL_Rect preview = create_preview_rect(win_w, win_h);
    
    // Creation of the buttons and the rotation device
    RotationDevice slider = create_rotation_device(panel);

	// Loading image in SDL_Surface
	SDL_Surface *img = IMG_Load(argv[1]);
	if (!img)
	{
		printf("Error: failed to load image: %s\n", IMG_GetError());
    	terminate(window, renderer);
		IMG_Quit();
		return 1;
	}

	SDL_Surface *og_img = SDL_ConvertSurfaceFormat(
		img,
		SDL_PIXELFORMAT_ARGB8888,
		0
		);
	SDL_FreeSurface(img);

	if (!og_img)
	{
		printf("Error: failed image conversion: %s\n", SDL_GetError());
    	terminate(window, renderer);
		IMG_Quit();
		return 1;
	}

    // Create a surface for the display
    SDL_Surface *display_img = SDL_DuplicateSurface(og_img);
    SDL_Surface *work_img = SDL_DuplicateSurface(og_img);
	// Application of the pretreatment functions
	grayscale(work_img); // not binarised for better rotation
    save_result(work_img,"1-grayscale.png");
	// gaussian_blur(work_img);
    // save_result(work_img,"2-gaussian_blur.png");
	SDL_Surface *res_img = NULL; // no result yet

	// VIEW MODE: preview mode = 0, result mode = 1
	int view_mode = 0;

	// Creation of the rendering texture
	SDL_Texture *display_tex = SDL_CreateTextureFromSurface(renderer, display_img);
	if (!display_tex)
	{
		printf("Error: couldn't create image texture\n");
    	terminate(window, renderer);
		IMG_Quit();
		return 1;
	}

	SDL_Texture *res_tex = NULL;
	int res_w = 0;
	int res_h = 0;

	// Letter recognition network, given as the 2nd argument or the default
	// one (NULL: every letter is recognized as '?')
	const char *network_path = argc > 2 ? argv[2] : LETTER_NETWORK_PATH;
	NeuralNetwork *letter_network = neural_network_load(network_path);
	if (letter_network &&
	    (letter_network->input_size != LETTER_INPUT_SIZE ||
	     letter_network->output_size != LETTER_OUTPUT_SIZE))
	{
		// e.g. xnor.txt: a valid network, but not a letter network
		printf("Warning: %s is not a letter network\n", network_path);
		neural_network_destroy(letter_network);
		letter_network = NULL;
	}
	if (!letter_network)
		printf("Warning: cannot load %s, letter recognition disabled\n",
		       network_path);
	else
		printf("Letter network loaded from %s (%zu hidden neurons)\n",
		       network_path, letter_network->hidden_size);

    // Retrieving image dimensions
    int img_w, img_h;
    SDL_QueryTexture(display_tex, NULL, NULL, &img_w, &img_h);

	// Creating all the interface's buttons
	int nb_buttons = 5;
	Button buttons[nb_buttons];
	// "Save image" button
	buttons[0].is_active = 0; // Saving an image can only be done after analysis
	buttons[0].is_hovered = 0;
	buttons[0].text = IMG_LoadTexture(renderer, "ui/assets/save_image.png");

	// "Auto rotate" button
	buttons[1].is_active = 1;
	buttons[1].is_hovered = 0;
	buttons[1].text = IMG_LoadTexture(renderer, "ui/assets/auto_rotate.png");

	// "Start analysis" button
	buttons[2].is_active = 1;
	buttons[2].is_hovered = 0;
	buttons[2].text = IMG_LoadTexture(renderer, "ui/assets/start_analysis.png");

	// "Switch to preview" button
	buttons[3].is_active = 0;
	buttons[3].is_hovered = 0;
	buttons[3].text = IMG_LoadTexture(renderer, "ui/assets/preview.png");

	// "Switch to result" button
	buttons[4].is_active = 0;
	buttons[4].is_hovered = 0;
	buttons[4].text = IMG_LoadTexture(renderer, "ui/assets/result.png");

	update_buttons_pos(buttons, panel, preview); // initialize button positions

	// MAIN LOOP
	int running = 1;
	while (running)
	{
		SDL_Event event;
		while (SDL_PollEvent(&event))
		{
			// Retrieval of the events
			if (event.type == SDL_QUIT) running = 0;
            else if (event.type == SDL_WINDOWEVENT &&
                    event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)
            {
                win_w = event.window.data1;
                win_h = event.window.data2;

	        	// Update the zones according to the new window dimensions
   	        	panel = create_panel_rect(win_w, win_h);
 	        	preview = create_preview_rect(win_w, win_h);

                // Update the slider's position 
                slider.axis.x = panel.x + panel.w / 10;
                slider.axis.y = panel.y + panel.h / 4;
                slider.axis.w = panel.w * 8 / 10;

                int mx = slider.axis.x + (
					(int)slider.axis.w*(slider.angle+180)/360
				);
                slider.cursor.x = mx - slider.cursor.w / 2;
                slider.cursor.y = slider.axis.y - 14;

				update_buttons_pos(buttons, panel, preview);
            }

			// Update slider and buttons
            update_slider(&slider, &event);
			int btn_index = update_buttons(buttons, nb_buttons, &event);
			if (btn_index == 0) // SAVE IMAGE
			{
				if (res_img)
				{
					if (IMG_SavePNG(res_img, "result.png"))
					{
						printf("Error saving image: %s\n", IMG_GetError());
					}
					else
					{
						printf("Saved result to \"result.png\".\n");
					}
				}
			} else if (btn_index == 1) // AUTO ROTATE
            {
                SDL_Surface *auto_rot = SDL_DuplicateSurface(work_img);
                adaptive_threshold(auto_rot);
                denoise_binarized(auto_rot);
                
                struct matrix *mat = surface_to_matrix(auto_rot);

                // determine deskew angle (between -45° and 45°)
                double deskew_angle = find_deskew_angle(mat);
                // printf("Deskew angle : %.2f\n",deskew_angle);
                // Apply to the slider
                slider.angle = deskew_angle*-1;
                int mx = slider.axis.x + (
                    (int)slider.axis.w*(slider.angle+180)/360
                );
                slider.cursor.x = mx - slider.cursor.w / 2;

                // rotate the deskew angle to check the orientation :
                SDL_Surface *auto_rot2 = rotate_surface(work_img, slider.angle);
                adaptive_threshold(auto_rot2);
                denoise_binarized(auto_rot2);
                // Translate it to a matrix
                struct matrix *mat2 = surface_to_matrix(auto_rot2);
                
                
                // Analysis for text orientation
                struct analysis *a = analysis_run_quiet(mat2);
                if (!a) {
                    errx(1,"Analysis failed...");
                }
                int orientation = find_orientation(letter_network,a);
                if (orientation >= 0) {
				    slider.angle = normalize_angle(
                            slider.angle + 90.0 * orientation);
                    int mx = slider.axis.x + (
                        (int)slider.axis.w*(slider.angle+180)/360
                    );
                    slider.cursor.x = mx - slider.cursor.w / 2;
                }

                analysis_destroy(a);
                destroy_matrix(mat);
                destroy_matrix(mat2);
	            SDL_FreeSurface(auto_rot);
	            SDL_FreeSurface(auto_rot2);

			} else if (btn_index == 2) // START ANALYSIS
			{
				// Rotate the surface
                SDL_Surface *rot = rotate_surface(work_img, slider.angle);

                save_result(rot,"3-rotation.png");
                adaptive_threshold(rot);
                denoise_binarized(rot);
                // Translate it to a matrix
                struct matrix *mat = surface_to_matrix(rot);
                // Save an image of the rotated version
                save_result(rot,"4-binarized.png");

                // run analysis
                struct analysis *a = analysis_run(mat);
                if (!a) {
                    errx(1,"Analysis failed...");
                }
                // Save debug images
                analysis_save_debug(a, rot);
				size_t nb_words = 0;
				struct found_word *words = solve_analysis(a,
					letter_network, &nb_words);

				SDL_FreeSurface(res_img);
                res_img = rotate_surface(og_img, slider.angle);
				
                draw_solution(res_img, a, words, nb_words);
				free(words);

                save_result(res_img,"8-result.png");
				res_w = res_img->w;
				res_h = res_img->h;
				SDL_DestroyTexture(res_tex);
				res_tex = SDL_CreateTextureFromSurface(renderer, res_img);

				// Switching automatically to result mode
				buttons[0].is_active = 1;
				buttons[1].is_active = 0;
				buttons[2].is_active = 0;
				buttons[3].is_active = 1;
				buttons[4].is_active = 0;
				view_mode = 1;

				analysis_destroy(a);
				destroy_matrix(mat);
			}
			else if (btn_index == 3) // switch to preview mode
			{
				buttons[0].is_active = 0;
				buttons[1].is_active = 1;
				buttons[2].is_active = 1;
				buttons[3].is_active = 0;
				buttons[4].is_active = 1;
				view_mode = 0;
			}
			else if (btn_index == 4) // switch to result mode
			{
				buttons[0].is_active = 1;
				buttons[1].is_active = 0;
				buttons[2].is_active = 0;
				buttons[3].is_active = 1;
				buttons[4].is_active = 0;
				view_mode = 1;
			}
		}
		// RENDERING
		// NOTE: remember to get the current window size
		// to adapt the rendering scales

    	// Setting the background to very dark grey
   		SDL_SetRenderDrawColor(renderer, 30, 30, 50, 255);
   		SDL_RenderClear(renderer);

        // Display panel and preview zones
        display_panel(renderer, panel);
        display_preview(renderer, preview);

        // Display buttons and slider
		display_buttons(renderer, buttons, nb_buttons);
        display_slider(renderer, slider);

		// Display of the preview OR result image
		if (view_mode == 0)
		{
			SDL_Rect fitted_preview = get_fitted_rect(preview, img_w, img_h);
			SDL_RenderSetClipRect(renderer, &preview);
			SDL_RenderCopyEx(
				renderer,
				display_tex,
				NULL,
				&fitted_preview,
				(double)slider.angle,
				NULL,
				SDL_FLIP_NONE
				);
			display_preview_grid(renderer, preview);
		}
		else if (view_mode == 1 && res_tex)
		{
			SDL_Rect fitted_result = get_fitted_rect(preview, res_w, res_h);
			SDL_RenderCopy(renderer, res_tex, NULL, &fitted_result);
		}
        SDL_RenderSetClipRect(renderer, NULL);

		SDL_RenderPresent(renderer);

        SDL_Delay(1000/60);
    }

	for (int i = 0; i < nb_buttons; i++) SDL_DestroyTexture(buttons[i].text);
	SDL_DestroyTexture(display_tex);
	SDL_DestroyTexture(res_tex);
	IMG_Quit();
	SDL_FreeSurface(display_img);
	SDL_FreeSurface(og_img);
	SDL_FreeSurface(work_img);
	SDL_FreeSurface(res_img);
	neural_network_destroy(letter_network);
    terminate(window, renderer);

    return 0;
}
