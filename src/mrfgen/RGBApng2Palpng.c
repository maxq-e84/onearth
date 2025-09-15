/*
* Licensed under the Apache License, Version 2.0 (the "License");
* you may not use this file except in compliance with the License.
* You may obtain a copy of the License at
*
* http://www.apache.org/licenses/LICENSE-2.0
*
* Unless required by applicable law or agreed to in writing, software
* distributed under the License is distributed on an "AS IS" BASIS,
* WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
* See the License for the specific language governing permissions and
* limitations under the License.
*/

/*
  gcc -O3 RGBApng2Palpng.c -o RGBApng2Palpng -lpng

  NOTE: this currently only outputs a palette PNG.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <png.h>

/* from gif.h */
typedef unsigned char byte;

/* from hdf.h */
#define FALSE 0
#define TRUE (!FALSE)

#define MAXNAMELENGTH 200

/* Face it, if more than 100 image colors are not the the color table you've obviously got the wrong table! */
#define MAX_NOT_FOUND 100

/* Fixes PNG issue with libpng > 1.4 */
#define png_infopp_NULL (png_infopp)NULL
#define int_p_NULL (int*)NULL

enum {COLOR, GRAYSCALE};

/* Structure to hold command line arguments */
typedef struct {
    char input_file[MAXNAMELENGTH];
    char output_file[MAXNAMELENGTH];
    char lut_file[MAXNAMELENGTH];
    int fill_value;
    int verbose;
} args_t;

/* Structure to hold color information */
typedef struct {
    int red[256];
    int green[256];
    int blue[256];
    int alpha[256];
} palette_t;

/* Structure to hold PNG file information */
typedef struct {
    png_structp png_ptr;
    png_infop info_ptr;
    png_uint_32 width;
    png_uint_32 height;
    int bit_depth;
    int color_type;
    int interlace_type;
    int bytes_per_pixel;
    byte *image_data;
    png_bytepp row_pointers;
} png_info_t;

/**
 * Print usage information and exit
 */
void print_usage_and_exit(void) {
    fprintf(stderr, "Usage: RGBApng2Palpng [-v] -lut=<ColorMap file (must contain RGBA)> -fill=<LUT index value> -of=<output palette PNG file> <input RGBA PNG file>\n");
    exit(-1);
}

/**
 * Parse command line arguments
 */
void parse_arguments(int argc, char *argv[], args_t *args) {
    int j;
    
    /* Initialize arguments structure */
    memset(args, 0, sizeof(args_t));
    args->fill_value = -1;
    
    if (argc < 2) {
        print_usage_and_exit();
    }

    /* Parse all arguments in one pass */
    for (j = 1; j < argc; j++) {
        if (strcmp(argv[j], "-v") == 0) {
            args->verbose = TRUE;
            if (args->verbose) {
                fprintf(stderr, "Verbose mode requested.\n");
            }
        } else if (strncmp(argv[j], "-of=", 4) == 0) {
            if (sscanf(argv[j], "-of=%199s", args->output_file) != 1) {
                fprintf(stderr, "Cannot read output file\n");
                exit(-1);
            }
            if (args->verbose) {
                fprintf(stderr, "Output file: %s\n", args->output_file);
            }
        } else if (strncmp(argv[j], "-lut=", 5) == 0) {
            if (sscanf(argv[j], "-lut=%199s", args->lut_file) != 1) {
                fprintf(stderr, "Cannot parse LUT name\n");
                exit(-1);
            }
            if (args->verbose) {
                fprintf(stderr, "Color LUT: %s\n", args->lut_file);
            }
        } else if (strncmp(argv[j], "-fill=", 6) == 0) {
            if (sscanf(argv[j], "-fill=%d", &args->fill_value) != 1) {
                fprintf(stderr, "Cannot read user fill value\n");
                exit(-1);
            }
            if (args->fill_value < 0 || args->fill_value > 255) {
                fprintf(stderr, "User fill value must be between 0 and 255\n");
                exit(-1);
            }
            if (args->verbose) {
                fprintf(stderr, "User fill value: %d\n", args->fill_value);
            }
        } else if (strcmp(argv[j], "-") == 0 && strlen(args->output_file) == 0) {
            strcpy(args->output_file, "stdout");
            if (args->verbose) {
                fprintf(stderr, "Output file: %s\n", args->output_file);
            }
        } else if (strlen(args->input_file) == 0) {
            strncpy(args->input_file, argv[j], MAXNAMELENGTH - 1);
            args->input_file[MAXNAMELENGTH - 1] = '\0';
            if (args->verbose) {
                fprintf(stderr, "Input file: %s\n", args->input_file);
            }
        }
    }

    /* Validate required arguments */
    if (strlen(args->input_file) == 0 || strlen(args->output_file) == 0 ||
        strlen(args->lut_file) == 0 || args->fill_value < 0) {
        fprintf(stderr, "Unable to get all arguments\n");
        exit(-1);
    }
}

/**
 * PNG error handling helper with setjmp
 */
#define PNG_ERROR_CHECK(png_ptr, action, error_msg) \
    if (setjmp(png_jmpbuf(png_ptr))) { \
        fprintf(stderr, "Error during PNG %s\n", error_msg); \
        action; \
        exit(-1); \
    }

/**
 * Load PNG file information
 */
void load_png_file(const char *filename, png_info_t *png_info, int verbose) {
    FILE *fp;
    png_uint_32 rowbytes;
    png_uint_32 i;

    if ((fp = fopen(filename, "rb")) == NULL) {
        fprintf(stderr, "Unable to open input file: %s\n", filename);
        exit(-1);
    }

    /* Create PNG read structures */
    png_info->png_ptr = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png_info->png_ptr == NULL) {
        fclose(fp);
        fprintf(stderr, "Could not allocate PNG read struct\n");
        exit(-1);
    }

    png_info->info_ptr = png_create_info_struct(png_info->png_ptr);
    if (png_info->info_ptr == NULL) {
        fclose(fp);
        png_destroy_read_struct(&png_info->png_ptr, png_infopp_NULL, png_infopp_NULL);
        fprintf(stderr, "Could not allocate input PNG info struct\n");
        exit(-1);
    }

    PNG_ERROR_CHECK(png_info->png_ptr, {
        png_destroy_read_struct(&png_info->png_ptr, &png_info->info_ptr, png_infopp_NULL);
        fclose(fp);
    }, "read setup");

    /* Set up the input control */
    png_init_io(png_info->png_ptr, fp);
    png_read_info(png_info->png_ptr, png_info->info_ptr);

    /* Get image information */
    png_get_IHDR(png_info->png_ptr, png_info->info_ptr, &png_info->width, &png_info->height,
                 &png_info->bit_depth, &png_info->color_type, &png_info->interlace_type,
                 int_p_NULL, int_p_NULL);

    if (verbose) {
        fprintf(stderr, "Width: %d\n", png_info->width);
        fprintf(stderr, "Height: %d\n", png_info->height);
        fprintf(stderr, "Bit Depth: %d\n", png_info->bit_depth);
        
        const char *color_type_names[] = {
            "Gray (0)", "Unknown", "RGB (2)", "Palette (3)", "Gray Alpha (4)", "Unknown", "RGB Alpha (6)"
        };
        if (png_info->color_type <= 6) {
            fprintf(stderr, "Color Type: %s\n", color_type_names[png_info->color_type]);
        } else {
            fprintf(stderr, "Unknown Color Type: %d\n", png_info->color_type);
        }
        
        fprintf(stderr, "Interlace Type: %s\n", 
                png_info->interlace_type == 0 ? "None (0)" : 
                png_info->interlace_type == 1 ? "Adam7 (1)" : "Unknown");
    }

    /* Validate color type */
    if (png_info->color_type != PNG_COLOR_TYPE_RGB && png_info->color_type != PNG_COLOR_TYPE_RGB_ALPHA) {
        fprintf(stderr, "Color Type must be RGB or RGBA.\n");
        exit(-1);
    }

    /* Determine bytes per pixel */
    switch(png_info->color_type) {
        case PNG_COLOR_TYPE_GRAY:      png_info->bytes_per_pixel = 1; break;
        case PNG_COLOR_TYPE_PALETTE:   png_info->bytes_per_pixel = 1; break;
        case PNG_COLOR_TYPE_RGB:       png_info->bytes_per_pixel = 3; break;
        case PNG_COLOR_TYPE_RGB_ALPHA: png_info->bytes_per_pixel = 4; break;
        case PNG_COLOR_TYPE_GRAY_ALPHA:png_info->bytes_per_pixel = 2; break;
        default:
            fprintf(stderr, "Unknown Color Type: %d\n", png_info->color_type);
            exit(-1);
    }

    if (verbose) {
        fprintf(stderr, "Bytes per Pixel: %d\n", png_info->bytes_per_pixel);
    }

    /* Allocate memory for image data */
    rowbytes = png_get_rowbytes(png_info->png_ptr, png_info->info_ptr);
    if (verbose) {
        fprintf(stderr, "Number of bytes per row: %d\n", rowbytes);
    }

    png_info->image_data = (byte *)malloc(rowbytes * png_info->height);
    if (png_info->image_data == NULL) {
        png_destroy_read_struct(&png_info->png_ptr, &png_info->info_ptr, NULL);
        fclose(fp);
        fprintf(stderr, "Could not allocate memory for image data\n");
        exit(-1);
    }

    png_info->row_pointers = (png_bytepp)malloc(png_info->height * sizeof(png_bytep));
    if (png_info->row_pointers == NULL) {
        png_destroy_read_struct(&png_info->png_ptr, &png_info->info_ptr, NULL);
        free(png_info->image_data);
        fclose(fp);
        fprintf(stderr, "Could not allocate memory for row pointers\n");
        exit(-1);
    }

    /* Set up row pointers */
    for (i = 0; i < png_info->height; ++i) {
        png_info->row_pointers[i] = png_info->image_data + i * rowbytes;
    }

    /* Read the image */
    png_read_image(png_info->png_ptr, png_info->row_pointers);
    png_read_end(png_info->png_ptr, NULL);
    
    /* Clean up read structures */
    png_destroy_read_struct(&png_info->png_ptr, &png_info->info_ptr, png_infopp_NULL);
    fclose(fp);
}

/**
 * Parse XML colormap file 
 */
void parse_xml_colormap(FILE *lut, palette_t *palette, int verbose) {
    int size = 1024, pos, c, j = 0;
    char *buffer = (char *)malloc(size);
    const char *entry_key = "ColorMapEntry";
    const char *rgb_key = "rgb=";
    const char *transparent_str = "transparent=\"true\"";
    
    do { /* read all lines in file */
        pos = 0;
        do { /* read one line */
            c = fgetc(lut);
            if (c != EOF) buffer[pos++] = (char)c;
            if (pos >= size - 1) { /* increase buffer length - leave room for 0 */
                size *= 2;
                buffer = (char*)realloc(buffer, size);
            }
        } while (c != EOF && c != '\n');
        buffer[pos] = 0;

        char *entry = strstr(buffer, entry_key);
        char *rgb = strstr(buffer, rgb_key);
        
        /* GIBS colormap RGB values */
        if (rgb != NULL && entry != NULL) {
            char rgb_string[16];  /* Increased buffer size to fix overflow */
            int rgb_length = strlen(rgb);
            int rgb_pos = pos - rgb_length;
            
            /* Copy RGB values, ensuring we don't overflow */
            int copy_len = (15 < rgb_length - 5) ? 15 : rgb_length - 5;
            memcpy(rgb_string, &buffer[rgb_pos + 5], copy_len);
            rgb_string[copy_len] = '\0';
            
            /* Parse RGB string into int values */
            int rgb_array[3] = {0, 0, 0};
            int i = 0;
            char *rgb_values = strtok(rgb_string, ",");
            while (rgb_values != NULL && i < 3) {
                rgb_array[i++] = strtol(rgb_values, NULL, 10);
                rgb_values = strtok(NULL, ",");
            }
            
            palette->red[j] = rgb_array[0];
            palette->green[j] = rgb_array[1];
            palette->blue[j] = rgb_array[2];
            palette->alpha[j] = strstr(entry, transparent_str) != NULL ? 0 : 255;
            
            if (verbose) {
                fprintf(stderr, "RGBA: %d %d %d %d \n", 
                        palette->red[j], palette->green[j], palette->blue[j], palette->alpha[j]);
            }
            j++;
        }
    } while (c != EOF && j < 256);
    
    /* Fill remaining palette entries with transparent black */
    for (; j < 256; j++) {
        palette->red[j] = palette->green[j] = palette->blue[j] = palette->alpha[j] = 0;
        if (verbose) {
            fprintf(stderr, "RGBA: %d %d %d %d \n", 
                    palette->red[j], palette->green[j], palette->blue[j], palette->alpha[j]);
        }
    }
    
    free(buffer);
}

/**
 * Parse plain text colormap file
 */
void parse_text_colormap(FILE *lut, palette_t *palette, int verbose) {
    int j, red, green, blue, alpha;
    
    for (j = 0; j < 256; j++) {
        if (fscanf(lut, "%d %d %d %d", &red, &green, &blue, &alpha) != 4) {
            fprintf(stderr, "Cannot read color index %d in LUT file\n", j);
            exit(-1);
        }
        
        palette->red[j] = red;
        palette->green[j] = green;
        palette->blue[j] = blue;
        palette->alpha[j] = alpha;
        
        if (verbose) {
            fprintf(stderr, "RGBA: %d %d %d %d \n", red, green, blue, alpha);
        }
    }
}

/**
 * Load colormap from file
 */
void load_colormap(const char *filename, palette_t *palette, int verbose) {
    FILE *lut;
    size_t filename_len = strlen(filename);
    
    /* Initialize palette with grayscale values */
    for (int j = 0; j < 256; j++) {
        palette->red[j] = palette->green[j] = palette->blue[j] = j;
        palette->alpha[j] = 255;
    }
    
    lut = fopen(filename, "r");
    if (lut == NULL) {
        fprintf(stderr, "Cannot open LUT file %s.\n", filename);
        exit(-1);
    }
    
    /* Check if this is an XML file */
    if (filename_len > 4 && strcmp(filename + filename_len - 4, ".xml") == 0) {
        if (verbose) {
            fprintf(stderr, "Opening colormap file %s\n", filename);
        }
        parse_xml_colormap(lut, palette, verbose);
    } else {
        parse_text_colormap(lut, palette, verbose);
    }
    
    fclose(lut);
}

/**
 * Convert RGB image to palette indices
 */
byte* convert_to_palette(const png_info_t *png_info, const palette_t *palette, 
                        int fill_value, int *colors_not_found) {
    byte *palette_image;
    int red_not_found[MAX_NOT_FOUND], green_not_found[MAX_NOT_FOUND], blue_not_found[MAX_NOT_FOUND];
    int num_not_found = 0;
    png_uint_32 i, j;
    int idx, red, green, blue, k;
    int found;

    /* Allocate palette image */
    palette_image = (byte *) malloc(png_info->height * png_info->width * sizeof(byte));
    if (palette_image == NULL) {
        fprintf(stderr, "Could not allocate memory for palette image\n");
        exit(-1);
    }

    /* Convert each pixel */
    for (i = 0; i < png_info->height; i++) {
        for (j = 0; j < png_info->width; j++) {
            idx = i * png_info->width + j;
            
            /* Extract RGB values from image data */
            red = png_info->image_data[i * png_info->width * png_info->bytes_per_pixel + j * png_info->bytes_per_pixel];
            green = png_info->image_data[i * png_info->width * png_info->bytes_per_pixel + j * png_info->bytes_per_pixel + 1];
            blue = png_info->image_data[i * png_info->width * png_info->bytes_per_pixel + j * png_info->bytes_per_pixel + 2];

            /* Find matching color in palette */
            found = FALSE;
            for (k = 0; k < 256; k++) {
                if (red == palette->red[k] && green == palette->green[k] && blue == palette->blue[k]) {
                    palette_image[idx] = (unsigned char) k;
                    found = TRUE;
                    break;
                }
            }
            
            /* Handle color not found in palette */
            if (!found) {
                palette_image[idx] = (unsigned char) fill_value;
                
                /* Track unique colors not found (up to MAX_NOT_FOUND) */
                if (num_not_found < MAX_NOT_FOUND) {
                    int already_tracked = FALSE;
                    for (k = 0; k < num_not_found; k++) {
                        if (red == red_not_found[k] && green == green_not_found[k] && blue == blue_not_found[k]) {
                            already_tracked = TRUE;
                            break;
                        }
                    }
                    if (!already_tracked) {
                        red_not_found[num_not_found] = red;
                        green_not_found[num_not_found] = green;
                        blue_not_found[num_not_found] = blue;
                        num_not_found++;
                    }
                }
            }
        }
    }

    /* Report colors not found */
    if (num_not_found > 0) {
        fprintf(stderr, "%d Colors in image not found in color table\n", num_not_found);
        for (k = 0; k < num_not_found; k++) {
            fprintf(stderr, "%3d %3d %3d\n", red_not_found[k], green_not_found[k], blue_not_found[k]);
        }
    }
    
    *colors_not_found = num_not_found;
    return palette_image;
}

/**
 * Write palette PNG file
 */
void write_palette_png(const char *filename, const byte *palette_image, 
                      const png_info_t *png_info, const palette_t *palette) {
    FILE *fd;
    png_structp png_ptr;
    png_infop info_ptr;
    png_colorp png_palette;
    unsigned char *png_trans;
    int k;

    /* Open output file */
    if (strcmp(filename, "stdout") == 0) {
        fd = stdout;
    } else {
        fd = fopen(filename, "wb");
        if (fd == NULL) {
            fprintf(stderr, "Cannot open file %s.\n", filename);
            exit(-1);
        }
    }

    /* Initialize write structure */
    png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png_ptr == NULL) {
        fprintf(stderr, "Could not allocate PNG write struct\n");
        exit(-1);
    }

    /* Initialize info structure */
    info_ptr = png_create_info_struct(png_ptr);
    if (info_ptr == NULL) {
        fprintf(stderr, "Could not allocate PNG info struct\n");
        png_destroy_write_struct(&png_ptr, (png_infopp)NULL);
        exit(-1);
    }

    PNG_ERROR_CHECK(png_ptr, {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        if (fd != stdout) fclose(fd);
    }, "init_io");

    png_init_io(png_ptr, fd);

    PNG_ERROR_CHECK(png_ptr, {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        if (fd != stdout) fclose(fd);
    }, "set header");

    /* Write header (8 bit colour depth) */
    png_set_IHDR(png_ptr, info_ptr, png_info->width, png_info->height,
                 8, PNG_COLOR_TYPE_PALETTE, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);

    /* Set up palette */
    png_palette = (png_colorp)malloc(256 * sizeof(png_color));
    if (png_palette == NULL) {
        fprintf(stderr, "Could not allocate memory for PNG palette\n");
        exit(-1);
    }
    
    for (k = 0; k < 256; k++) {
        png_palette[k].red = palette->red[k];
        png_palette[k].green = palette->green[k];
        png_palette[k].blue = palette->blue[k];
    }

    PNG_ERROR_CHECK(png_ptr, {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        free(png_palette);
        if (fd != stdout) fclose(fd);
    }, "set palette");

    png_set_PLTE(png_ptr, info_ptr, png_palette, 256);

    /* Set up transparency */
    png_trans = (unsigned char *)malloc(256 * sizeof(unsigned char));
    if (png_trans == NULL) {
        fprintf(stderr, "Could not allocate memory for PNG transparency\n");
        exit(-1);
    }
    
    for (k = 0; k < 256; k++) {
        png_trans[k] = palette->alpha[k];
    }

    PNG_ERROR_CHECK(png_ptr, {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        free(png_palette);
        free(png_trans);
        if (fd != stdout) fclose(fd);
    }, "set transparency");

    png_set_tRNS(png_ptr, info_ptr, png_trans, 256, NULL);

    PNG_ERROR_CHECK(png_ptr, {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        free(png_palette);
        free(png_trans);
        if (fd != stdout) fclose(fd);
    }, "write info");

    png_write_info(png_ptr, info_ptr);

    PNG_ERROR_CHECK(png_ptr, {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        free(png_palette);
        free(png_trans);
        if (fd != stdout) fclose(fd);
    }, "write row");

    /* Write image data row by row */
    for (k = 0; k < png_info->height; k++) {
        int row_idx = k * png_info->width;
        png_write_row(png_ptr, &palette_image[row_idx]);
    }

    PNG_ERROR_CHECK(png_ptr, {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        free(png_palette);
        free(png_trans);
        if (fd != stdout) fclose(fd);
    }, "write end");

    /* End write */
    png_write_end(png_ptr, NULL);

    /* Clean up */
    if (info_ptr != NULL) {
        png_free_data(png_ptr, info_ptr, PNG_FREE_ALL, -1);
    }
    if (png_ptr != NULL) {
        png_destroy_write_struct(&png_ptr, (png_infopp)NULL);
    }
    
    free(png_palette);
    free(png_trans);
    
    if (fd != stdout) {
        fclose(fd);
    }
}

int main(int argc, char *argv[])
{
    args_t args;
    palette_t palette;
    png_info_t png_info;
    byte *palette_image;
    int colors_not_found = 0;

    /* Parse command line arguments */
    parse_arguments(argc, argv, &args);

    /* Load input PNG file */
    load_png_file(args.input_file, &png_info, args.verbose);

    /* Load colormap */
    load_colormap(args.lut_file, &palette, args.verbose);

    /* Convert RGB image to palette indices */
    palette_image = convert_to_palette(&png_info, &palette, args.fill_value, &colors_not_found);

    /* Write output palette PNG */
    write_palette_png(args.output_file, palette_image, &png_info, &palette);

    /* Clean up */
    free(png_info.image_data);
    free(png_info.row_pointers);
    free(palette_image);

    return colors_not_found;
}
