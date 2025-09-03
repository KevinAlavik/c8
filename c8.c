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

/* === Core CHIP-8 functions === */
void handle_opcode(struct c8* chip, uint16_t opcode) {
    uint16_t nnn = 0;
    uint8_t x = 0;
    uint8_t y = 0;
    uint8_t kk = 0;
    uint16_t sum = 0;
    switch (opcode & 0xF000) {
    case 0x0000:
        switch (opcode) {
        case 0x00E0: // 00E0 - CLS
            printf("info: CLS (ignored): Unimplemented\n");
            break;
        case 0x00EE: // 00EE - RET
            printf("RET");
            chip->pc = chip->stack[--chip->sp];
            break;
        default:
            printf("info: SYS (ignored) -> 0x%03X\n", opcode & 0x0FFF);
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
            opcode, 2); // 8xyN, where N is "kind" (0, 1, 2, 3, 4, 5, 6, 7, E)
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
            printf("Unhandled 8xyN instruction: 8xy%X (8%X%X%X)\n", kind, x, y,
                   kind);
            break;
        }
        break;
    case 0x9000: // 9xy0 - SNE Vx, Vy
        x = GET_NIBBLE(opcode, 8);
        y = GET_NIBBLE(opcode, 4);
        break;
    default:
        printf("Unhandled opcode: 0x%04X\n", opcode);
        break;
    }
}

/* === Entry point === */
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
        handle_opcode(&chip, opcode);
        chip.pc += 2;
    }

    dump_chip(&chip);
}
