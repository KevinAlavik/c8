#define _POSIX_C_SOURCE 199309L
#include <SDL2/SDL.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define MEMORY_SIZE 4096
#define ROM_START 0x200
#define DISPLAY_XS 64 // Display width
#define DISPLAY_YS 32 // Display height
#define SCALE 10
#define FRAME_DURATION_NS 16666667L // target frame duration
#define DT_RATE                                                                \
    60 // 60Hz, timer subtracts 1 from DT at a rate of 60Hz,
       // when it becomes 0 it deactivates.

// The sound timer also decrements at a rate of 60Hz, tho as long as ST's value
// is greater than zero the buzzer will sound.

#define GET_LOW(value, bits) ((value) & ((1U << (bits)) - 1))
#define GET_NIBBLE(value, shift) (((value) >> (shift)) & 0xF)

struct c8 {
    uint8_t memory[MEMORY_SIZE];
    uint16_t stack[16];

    uint8_t v[16]; // V0 -> VF registers
    uint16_t i;    // Special I register
    uint8_t dt;    // Delay timer register
    uint8_t st;    // Sound timer register

    // "pseudo-registers"
    uint16_t pc; // Program counter
    uint8_t sp;  // Stack pointer, points to the top of the stack

    // for display and keyboard
    uint8_t framebuffer[DISPLAY_XS]
                       [DISPLAY_YS]; // in reality each pixel only takes 1bit,
                                     // but this interpreter is lazly made.
    uint8_t key[16];                 // key[i] = 0 (up) or 1 (down)
};

static uint8_t sprites[16][5] = {
    /* "0" */ {0xF0, 0x90, 0x90, 0x90, 0xF0},
    /* "1" */ {0x20, 0x60, 0x20, 0x20, 0x70},
    /* "2" */ {0xF0, 0x10, 0xF0, 0x80, 0xF0},
    /* "3" */ {0xF0, 0x10, 0xF0, 0x10, 0xF0},
    /* "4" */ {0x90, 0x90, 0xF0, 0x10, 0x10},
    /* "5" */ {0xF0, 0x80, 0xF0, 0x10, 0xF0},
    /* "6" */ {0xF0, 0x80, 0xF0, 0x90, 0xF0},
    /* "7" */ {0xF0, 0x10, 0x20, 0x40, 0x40},
    /* "8" */ {0xF0, 0x90, 0xF0, 0x90, 0xF0},
    /* "9" */ {0xF0, 0x90, 0xF0, 0x10, 0xF0},
    /* "A" */ {0xF0, 0x90, 0xF0, 0x90, 0x90},
    /* "B" */ {0xE0, 0x90, 0xE0, 0x90, 0xE0},
    /* "C" */ {0xF0, 0x80, 0x80, 0x80, 0xF0},
    /* "D" */ {0xE0, 0x90, 0x90, 0x90, 0xE0},
    /* "E" */ {0xF0, 0x80, 0xF0, 0x80, 0xF0},
    /* "F" */ {0xF0, 0x80, 0xF0, 0x80, 0x80}};

void handle_opcode(struct c8* chip, uint16_t opcode) {
    uint16_t nnn = 0;
    uint8_t x = 0;
    uint8_t y = 0;
    uint8_t kk = 0;
    uint16_t sum = 0;
    uint16_t last = 0;
    switch (opcode & 0xF000) {
    case 0x0000:
        switch (opcode) {
        case 0x00E0: // 00E0 - CLS
            for (int x = 0; x < DISPLAY_XS; x++) {
                for (int y = 0; y < DISPLAY_YS; y++) {
                    chip->framebuffer[x][y] = 0;
                }
            }
            printf("CLS\n");
            break;
        case 0x00EE: // 00EE - RET
            printf("RET\n");
            chip->pc = chip->stack[--chip->sp];
            break;
        default:
            printf("info: SYS (ignored): Unsupported\n");
        }
        break;
    case 0x1000: // 1nnn - JP addr
        nnn = GET_LOW(opcode, 12);
        chip->pc = nnn;
        printf("JP 0x%03X\n", nnn);
        break;
    case 0x2000: // 2nnn - CALL addr
        nnn = GET_LOW(opcode, 12);
        chip->stack[chip->sp++] = chip->pc;
        chip->pc = nnn;
        printf("CALL 0x%03X\n", nnn);
        break;
    case 0x3000: // 3xkk - SE Vx, Byte
        x = GET_NIBBLE(opcode, 8);
        kk = GET_LOW(opcode, 8);
        if (chip->v[x] == kk)
            chip->pc += 2;
        printf("SE V%X, 0x%02X\n", x, kk);
        break;
    case 0x4000: // 4xkk - SNE Vx, Byte
        x = GET_NIBBLE(opcode, 8);
        kk = GET_LOW(opcode, 8);
        if (chip->v[x] != kk)
            chip->pc += 2;
        printf("SNE V%X, 0x%02X\n", x, kk);
        break;
    case 0x5000: // 5xy0 - SE Vx, Vy
        x = GET_NIBBLE(opcode, 8);
        y = GET_NIBBLE(opcode, 4);
        if (chip->v[x] == chip->v[y])
            chip->pc += 2;
        printf("SE V%X, V%X\n", x, y);
        break;
    case 0x6000: // 6xkk - LD Vx, byte
        x = GET_NIBBLE(opcode, 8);
        kk = GET_LOW(opcode, 8);
        chip->v[x] = kk;
        printf("LD V%X, 0x%02X\n", x, kk);
        break;
    case 0x7000: // 7xkk - ADD Vx, byte
        x = GET_NIBBLE(opcode, 8);
        kk = GET_LOW(opcode, 8);
        chip->v[x] = chip->v[x] + kk;
        printf("ADD V%X, 0x%02X\n", x, kk);
        break;
    case 0x8000:
        x = GET_NIBBLE(opcode, 8);
        y = GET_NIBBLE(opcode, 4);
        uint8_t kind = GET_NIBBLE(
            opcode,
            0); // 8xyN, where N is "kind" (0, 1, 2, 3, 4, 5, 6, 7, E)
        switch (kind) {
        case 0: // 8xy0 - LD Vx, Vy
            chip->v[x] = chip->v[y];
            printf("LD V%X, V%X\n", x, y);
            break;
        case 1: // 8xy1 - OR Vx, Vy
            chip->v[x] |= chip->v[y];
            printf("OR V%X, V%X\n", x, y);
            break;
        case 2: // 8xy2  AND Vx, Vy
            chip->v[x] &= chip->v[y];
            printf("AND V%X, V%X\n", x, y);
            break;
        case 3: // 8xy3 - XOR Vx, Vy
            chip->v[x] ^= chip->v[y];
            printf("XOR V%X, V%X\n", x, y);
            break;
        case 4: // 8xy4 - AND Vx, Vy
            sum = chip->v[x] + chip->v[y];
            chip->v[0xF] = (sum > 0xFF);
            chip->v[x] = sum & 0xFF;
            printf("AND V%X, V%X\n", x, y);
            break;
        case 5: // 8xy5 - SUB Vx, Vy
            chip->v[0xF] = (chip->v[x] > chip->v[y]) ? 1 : 0;
            chip->v[x] -= chip->v[y];
            printf("SUB V%X, V%X\n", x, y);
            break;
        case 6: // 8xy6 - SHR Vx {, Vy}
            chip->v[0xF] = chip->v[x] & 0x1;
            chip->v[x] >>= 1;
            printf("SHR V%X\n", x);
            break;
        case 7: // 8xy7 - SUBN Vx, Vy
            chip->v[0xF] = (chip->v[y] > chip->v[x]) ? 1 : 0;
            chip->v[x] = chip->v[y] - chip->v[x];
            printf("SUBN V%X, V%X\n", x, y);
            break;
        case 0xE: // 8xyE - SHL Vx {, Vy}
            chip->v[0xF] = (chip->v[x] & 0x80) >> 7;
            chip->v[x] <<= 1;
            printf("SHL V%X\n", x);
            break;
        default:
            printf("Unhandled 8xyN instruction: 8xy%X (%04X)\n", kind, opcode);
            break;
        }
        break;
    case 0x9000: // 9xy0 - SNE Vx, Vy
        x = GET_NIBBLE(opcode, 8);
        y = GET_NIBBLE(opcode, 4);
        if (chip->v[x] != chip->v[y])
            chip->pc += 2;
        printf("SNE V%X, V%X\n", x, y);
        break;
    case 0xA000: // Annn - LD I, addr
        nnn = GET_LOW(opcode, 12);
        chip->i = nnn;
        printf("LD I, 0x%03X\n", nnn);
        break;
    case 0xB000: // Bnnn - JP V0, addr
        nnn = GET_LOW(opcode, 12);
        chip->pc = nnn + chip->v[0];
        printf("JP V0, 0x%03X\n", nnn);
        break;
    case 0xC000: // Cxkk - RND Vx, byte
        x = GET_NIBBLE(opcode, 8);
        kk = GET_LOW(opcode, 8);
        chip->v[x] = (rand() % 256) & kk;
        printf("RND V%X, 0x%02X -> 0x%02X\n", x, kk, chip->v[x]);
        break;
    case 0xD000: // Dxyn - DRW Vx, Vy, nibble
    {
        x = GET_NIBBLE(opcode, 8);
        y = GET_NIBBLE(opcode, 4);
        uint8_t n = GET_LOW(opcode, 4); // height of sprite
        uint8_t vx = chip->v[x] % DISPLAY_XS;
        uint8_t vy = chip->v[y] % DISPLAY_YS;

        chip->v[0xF] = 0; // reset VF (collision flag)

        for (uint8_t row = 0; row < n && (vy + row) < DISPLAY_YS; ++row) {
            if (chip->i + row >= MEMORY_SIZE)
                break;
            uint8_t sprite_byte = chip->memory[chip->i + row];
            for (uint8_t col = 0; col < 8 && (vx + col) < DISPLAY_XS; ++col) {
                if ((sprite_byte & (0x80 >> col)) != 0) {
                    uint8_t px = (vx + col) % DISPLAY_XS;
                    uint8_t py = (vy + row) % DISPLAY_YS;
                    if (chip->framebuffer[px][py] == 1) {
                        chip->v[0xF] = 1;
                    }
                    chip->framebuffer[px][py] ^= 1;
                }
            }
        }
        printf("DRW V%X, V%X, 0x%X\n", x, y, n);
    } break;
    case 0xE000: {
        x = GET_NIBBLE(opcode, 8);
        last = GET_LOW(opcode, 8);
        switch (last) {
        case 0x9E:                            // Ex9E - SKP Vx
            if (chip->key[chip->v[x]] != 0) { // key is pressed
                chip->pc += 2;
            }
            printf("SKP V%X\n", x);
            break;
        case 0xA1:                            // ExA1 - SKNP Vx
            if (chip->key[chip->v[x]] == 0) { // key is not pressed
                chip->pc += 2;
            }
            printf("SKNP V%X\n", x);
            break;
        default:
            printf("Unhandled Exkk instruction: Ex%02X (%04X)\n", last, opcode);
            break;
        }
    } break;
    case 0xF000: {
        x = GET_NIBBLE(opcode, 8);
        last = GET_LOW(opcode, 8);
        switch (last) {
        case 0x07: // Fx07 - LD Vx, DT
            chip->v[x] = chip->dt;
            printf("LD V%X, DT -> %u\n", x, chip->v[x]);
            break;
        case 0x0A: { // Fx0A - LD Vx, K
            int pressed = -1;
            for (int i = 0; i < 16; i++) {
                if (chip->key[i]) {
                    pressed = i;
                    break;
                }
            }
            if (pressed == -1) {
                // No key pressed yet, repeat this instruction next cycle
                chip->pc -= 2;
            } else {
                chip->v[x] = pressed;
                printf("Key pressed: V%X = %u\n", x, pressed);
            }
            break;
        }
        case 0x15: // Fx15 - LD DT, Vx
            chip->dt = chip->v[x];
            printf("LD DT, V%X -> %u\n", x, chip->dt);
            break;
        case 0x18: // Fx18 - LD ST, Vx
            chip->st = chip->v[x];
            printf("LD ST, V%X -> %u\n", x, chip->st);
            break;
        case 0x1E: // Fx1E - ADD I, Vx
            chip->i += chip->v[x];
            printf("ADD I, V%X -> I = 0x%03X\n", x, chip->i);
            break;
        case 0x29: // Fx29 - LD F, Vx
            chip->i =
                chip->v[x] * 5; // Each sprite is 5 bytes, sprites start at 0x0
            printf("LD F, V%X -> I = 0x%03X\n", x, chip->i);
            break;
        case 0x33: // Fx33 - LD B, Vx (BCD)
            chip->memory[chip->i] = chip->v[x] / 100;
            chip->memory[chip->i + 1] = (chip->v[x] / 10) % 10;
            chip->memory[chip->i + 2] = chip->v[x] % 10;
            printf("LD B, V%X -> [%03X,%03X,%03X] = [%u,%u,%u]\n", x, chip->i,
                   chip->i + 1, chip->i + 2, chip->memory[chip->i],
                   chip->memory[chip->i + 1], chip->memory[chip->i + 2]);
            break;
        case 0x55: // Fx55 - LD [I], V0..Vx
            for (int i_reg = 0; i_reg <= x; i_reg++)
                chip->memory[chip->i + i_reg] = chip->v[i_reg];
            printf("LD [I], V0..V%X\n", x);
            break;
        case 0x65: // Fx65 - LD V0..Vx, [I]
            for (int i_reg = 0; i_reg <= x; i_reg++)
                chip->v[i_reg] = chip->memory[chip->i + i_reg];
            printf("LD V0..V%X, [I]\n", x);
            break;
        default:
            break;
        }
    } break;
    default:
        printf("Unhandled opcode: 0x%04X\n", opcode);
        break;
    }
}

void dump_chip(const struct c8* chip) {
    printf("=== CHIP-8 State Dump ===\n");
    printf("PC: 0x%03X  SP: 0x%02X  I: 0x%03X  DT: %u  ST: %u\n", chip->pc,
           chip->sp, chip->i, chip->dt, chip->st);

    printf("V Registers:\n");
    for (int i = 0; i < 16; ++i) {
        printf("V%X: 0x%02X  ", i, chip->v[i]);
        if (i % 8 == 7)
            printf("\n");
    }

    printf("Memory [0x000-0x1FF]:\n");
    for (int i = 0; i < 512; ++i) {
        printf("%02X ", chip->memory[i]);
        if ((i + 1) % 16 == 0)
            printf("\n");
    }

    printf("=========================\n");
}

static uint8_t sdl_keymap(SDL_Keycode key) {
    switch (key) {
    case SDLK_1:
        return 0x1;
    case SDLK_2:
        return 0x2;
    case SDLK_3:
        return 0x3;
    case SDLK_4:
        return 0xC;
    case SDLK_q:
        return 0x4;
    case SDLK_w:
        return 0x5;
    case SDLK_e:
        return 0x6;
    case SDLK_r:
        return 0xD;
    case SDLK_a:
        return 0x7;
    case SDLK_s:
        return 0x8;
    case SDLK_d:
        return 0x9;
    case SDLK_f:
        return 0xE;
    case SDLK_z:
        return 0xA;
    case SDLK_x:
        return 0x0;
    case SDLK_c:
        return 0xB;
    case SDLK_v:
        return 0xF;
    default:
        return 0xFF;
    }
}

static int beep_on = 0;
static SDL_mutex* fb_mutex = NULL;
static SDL_Texture* fb_tex = NULL;

void draw_framebuffer(SDL_Renderer* renderer, SDL_Texture* tex,
                      struct c8* chip) {
    if (fb_tex == NULL)
        fb_tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB888,
                                   SDL_TEXTUREACCESS_STREAMING, DISPLAY_XS,
                                   DISPLAY_YS);
    uint32_t pixels[DISPLAY_XS * DISPLAY_YS];
    for (int y = 0; y < DISPLAY_YS; y++) {
        for (int x = 0; x < DISPLAY_XS; x++) {
            pixels[y * DISPLAY_XS + x] =
                chip->framebuffer[x][y] ? 0xFFFFFFFF : 0x00000000;
        }
    }
    SDL_UpdateTexture(tex, NULL, pixels, DISPLAY_XS * sizeof(uint32_t));

    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, tex, NULL, NULL);
    SDL_RenderPresent(renderer);
}

void audio_callback(void* userdata, Uint8* stream, int len) {
    int16_t* buf = (int16_t*)stream;
    static uint32_t sample_counter = 0;
    const uint32_t samples_per_half_cycle = 44100 / 440 / 2;
    for (int i = 0; i < len / 2; i++) {
        if (beep_on) {
            buf[i] =
                ((sample_counter / samples_per_half_cycle) % 2) ? 3000 : -3000;
        } else {
            buf[i] = 0;
        }
        sample_counter++;
    }
}

void cpu_step(struct c8* chip) {
    uint16_t opcode =
        (chip->memory[chip->pc] << 8) | chip->memory[chip->pc + 1];
    chip->pc += 2;
    handle_opcode(chip, opcode);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <rom>\n", argv[0]);
        return 1;
    }

    struct c8 chip = {0};
    uint8_t a = 0;
    for (int i = 0; i < 16; i++) {
        memcpy(&(chip.memory)[a], sprites[i], 5);
        a += 5;
    }
    FILE* f = fopen(argv[1], "rb");
    if (!f) {
        perror("ROM open failed");
        return 1;
    }
    fread(&chip.memory[ROM_START], 1, MEMORY_SIZE - ROM_START, f);
    fclose(f);
    chip.pc = ROM_START;
    srand(time(NULL));

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) < 0) {
        fprintf(stderr, "SDL Init Error: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window* window = SDL_CreateWindow(
        "c8 emulator", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        DISPLAY_XS * SCALE, DISPLAY_YS * SCALE, SDL_WINDOW_SHOWN);

    SDL_Renderer* renderer =
        SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);

    SDL_AudioSpec want, have;
    SDL_memset(&want, 0, sizeof(want));
    want.freq = 44100;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 2048;
    want.callback = audio_callback;
    SDL_AudioDeviceID audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    SDL_PauseAudioDevice(audio_dev, 0);

#define CPU_HZ 400
    uint32_t last_time = SDL_GetTicks();
    uint32_t timer_accumulator = 0;
    const float ms_per_cycle = 1000.0f / CPU_HZ;

    uint32_t last_timer_tick = 0;
    uint32_t last_frame_tick = 0;
    const uint32_t frame_delay = 1000 / 60; // 60 FPS

    SDL_Texture* fb_tex =
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB888,
                          SDL_TEXTUREACCESS_STREAMING, DISPLAY_XS, DISPLAY_YS);

    int running = 1;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT)
                running = 0;
            else if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) {
                uint8_t k = sdl_keymap(event.key.keysym.sym);
                if (k != 0xFF)
                    chip.key[k] = event.type == SDL_KEYDOWN;
            }
        }

        uint32_t now = SDL_GetTicks();
        float delta_ms = now - last_time;
        last_time = now;

        timer_accumulator += delta_ms;
        while (timer_accumulator >= ms_per_cycle) {
            cpu_step(&chip);
            timer_accumulator -= ms_per_cycle;
        }

        if (now - last_timer_tick >= 1000 / 60) {
            if (chip.dt > 0)
                chip.dt--;
            if (chip.st > 0)
                chip.st--;
            last_timer_tick = now;

            beep_on = chip.st > 0;
        }

        if (now - last_frame_tick >= frame_delay) {
            uint32_t pixels[DISPLAY_XS * DISPLAY_YS];
            for (int y = 0; y < DISPLAY_YS; y++) {
                for (int x = 0; x < DISPLAY_XS; x++) {
                    pixels[y * DISPLAY_XS + x] =
                        chip.framebuffer[x][y] ? 0xFFFFFFFF : 0x00000000;
                }
            }

            SDL_UpdateTexture(fb_tex, NULL, pixels,
                              DISPLAY_XS * sizeof(uint32_t));
            SDL_RenderClear(renderer);
            SDL_RenderCopy(renderer, fb_tex, NULL, NULL);
            SDL_RenderPresent(renderer);

            last_frame_tick = now;
        }
    }

    dump_chip(&chip);
    SDL_CloseAudioDevice(audio_dev);
    SDL_DestroyTexture(fb_tex);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
