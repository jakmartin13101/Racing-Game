# PC preview of the Wii game (Linux, software OpenGL through OSMesa): see pc/pc_main.c.
#   make -C pc            builds pc/preview
#   pc/preview sim        races every track headless and prints the results (run from wii/)
#   pc/preview shots DIR  renders screenshots into DIR as .ppm (run from wii/)
SRC := $(filter-out ../source/wii_%.c,$(wildcard ../source/*.c)) pc_gfx.c pc_main.c
preview: $(SRC) $(wildcard ../source/*.h)
	$(CC) -O2 -g -std=gnu99 -Wall -Wno-unused-function -o $@ $(SRC) -lOSMesa -lGL -lm
clean:
	rm -f preview
