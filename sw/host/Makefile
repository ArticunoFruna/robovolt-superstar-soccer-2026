# Compila el juego para el PC (sin hardware) y corre los escenarios de prueba.
#   make            compila
#   make tour       partida del bot -> out/tour.mp4, out/tour.wav y capturas
#   make music      canciones internas -> out/song_XX.wav
#   make balance    estadísticas de dificultad
SRC_DIR := ../app/src
SRCS := $(wildcard $(SRC_DIR)/gfx/*.c $(SRC_DIR)/game/*.c $(SRC_DIR)/audio/*.c $(SRC_DIR)/gen/*.c) \
        hal_host.c main_host.c
CFLAGS := -std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter -I$(SRC_DIR) -I. -DHOST_BUILD
OUT := out

robovolt_host: $(SRCS) $(wildcard $(SRC_DIR)/*/*.h) host.h
	$(CC) $(CFLAGS) -o $@ $(SRCS) -lm

$(OUT):
	mkdir -p $(OUT)

tour: robovolt_host | $(OUT)
	rm -f $(OUT)/f*.ppm
	./robovolt_host tour $(OUT)
	ffmpeg -loglevel error -y -framerate 30 -i $(OUT)/f%06d.ppm -i $(OUT)/tour.wav \
	    -vf "scale=512:512:flags=neighbor" -c:v libx264 -pix_fmt yuv420p -c:a aac -shortest $(OUT)/tour.mp4
	for f in $(OUT)/[0-9]*.ppm; do ffmpeg -loglevel error -y -i $$f -vf "scale=384:384:flags=neighbor" $${f%.ppm}.png; done
	rm -f $(OUT)/f*.ppm $(OUT)/[0-9]*.ppm

music: robovolt_host | $(OUT)
	./robovolt_host music $(OUT)

balance: robovolt_host
	./robovolt_host balance

clean:
	rm -rf robovolt_host $(OUT)

.PHONY: tour music balance clean
