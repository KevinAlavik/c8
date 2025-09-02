#include <stdint.h>
#include <stdio.h>
#include <sys/types.h>

#define MEMORY_SIZE 4096
#define ROM_START 0x200
#define DISPLAY_XS 64 // Display width
#define DISPLAY_YS 32 // Display height
#define DT_RATE                                                                \
    60 // 60Hz, timer subtracts 1 from DT at a rate of 60Hz,
       // when it becomes 0 it deactivates.

// The sound timer also decrements at a rate of 60Hz, tho as long as ST's value
// is greater than zero the buzzer will sound.

#define GET_LOW(value, bits) ((value) & ((1U << (bits)) - 1))

struct c8 {
    uint8_t memory[MEMORY_SIZE];
    uint8_t v[16]; // V0 -> VF registers
    uint16_t i;    // Special I register
    uint8_t dt;    // Delay timer register
    uint8_t st;    // Sound timer register

    // "pseudo-registers"
    uint16_t pc; // Program counter
    uint8_t sp;  // Stack pointer, points to the top of the stack
};

static uint8_t keyboard[4][4] = {
    {'1', '2', '3', 'C'},
    {'4', '5', '6', 'D'},
    {'7', '8', '9', 'E'},
    {'A', '0', 'B', 'F'},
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

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <rom>\n", argv[0]);
        return 1;
    }

    struct c8 chip = {0};

    char* rom = argv[1];
    printf("c8: A single file CHIP-8 emulator written in C99\n");
    printf("info: Loading ROM at \"%s\"\n", rom);

    FILE* f = fopen(rom, "rb");
    if (!f) {
        perror("failed to open ROM");
        return 1;
    }

    size_t size = fread(&chip.memory[ROM_START], 1, MEMORY_SIZE - ROM_START, f);
    fclose(f);

    printf("info: ROM loaded, %zu bytes\n", size);
    chip.pc = ROM_START;

    while (chip.pc < ROM_START + size) {
        uint16_t opcode =
            (chip.memory[chip.pc] << 8) | chip.memory[chip.pc + 1];
        chip.pc += 2;

        // Handle opcodes based on first nibble
        switch (opcode & 0xF000) {
        case 0x0000:
            switch (opcode) {
            case 0x00E0:
                printf("info: CLS (ignored): Unimplemented\n");
                break;
            default:
                printf("info: SYS (ignored) -> 0x%03X\n", opcode & 0x0FFF);
            }
            break;
        case 0x6000:                            // LD Vx, byte
            uint8_t x = (opcode & 0x0F00) >> 8; // second nibble = register
            uint8_t kk = opcode & 0x00FF;       // last byte = immediate value
            chip.v[x] = kk;
            printf("LD V%X, 0x%02X\n", x, kk);
            break;
        default:
            printf("Unhandled opcode: 0x%04X\n", opcode);
            break;
        }
    }

    dump_chip(&chip);
}
