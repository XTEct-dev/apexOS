#include <cstddef>
#include <cstdint>
#include <limine.h>

#define APEXOS_BETA 1

#define BLACK  0x000000
#define WHITE  0xFFFFFF
#define GREEN  0xFFFFFF
#define GREY   0xFFFFFF
#define RED    0xFFFFFF
#define BLUE   0xFFFFFF
#define YELLOW 0xFFFFFF

#define SCALE 2
#define CHAR_W 12
#define LINE_H 18
#define MAX_INPUT 128

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start_marker[] = LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end_marker[] = LIMINE_REQUESTS_END_MARKER;

static limine_framebuffer* fb = nullptr;
static std::size_t cursor_x = 16;
static std::size_t cursor_y = 16;

static char username[16] = "USER";
static char input[MAX_INPUT];
static std::size_t input_length = 0;
static bool waiting_for_name = false;

static bool shift_down = false;
static bool caps_lock = false;

// TRIUI terminal state.
static constexpr int TRI_TERM_LINES = 10;
static constexpr int TRI_TERM_COLS = 64;
static char tri_term_output[TRI_TERM_LINES][TRI_TERM_COLS];
static std::uint32_t tri_term_colors[TRI_TERM_LINES];
static int tri_term_line = 0;
static int tri_term_col = 0;
static char tri_term_input[MAX_INPUT];
static std::size_t tri_term_input_length = 0;
static bool tri_term_capture = false;
static int tri_focused_window = -1;

static const std::uint8_t font[36][5] = {
    {0x7E,0x11,0x11,0x11,0x7E}, // A
    {0x7F,0x49,0x49,0x49,0x36}, // B
    {0x3E,0x41,0x41,0x41,0x22}, // C
    {0x7F,0x41,0x41,0x22,0x1C}, // D
    {0x7F,0x49,0x49,0x49,0x41}, // E
    {0x7F,0x09,0x09,0x09,0x01}, // F
    {0x3E,0x41,0x49,0x49,0x7A}, // G
    {0x7F,0x08,0x08,0x08,0x7F}, // H
    {0x00,0x41,0x7F,0x41,0x00}, // I
    {0x20,0x40,0x41,0x3F,0x01}, // J
    {0x7F,0x08,0x14,0x22,0x41}, // K
    {0x7F,0x40,0x40,0x40,0x40}, // L
    {0x7F,0x02,0x0C,0x02,0x7F}, // M
    {0x7F,0x04,0x08,0x10,0x7F}, // N
    {0x3E,0x41,0x41,0x41,0x3E}, // O
    {0x7F,0x09,0x09,0x09,0x06}, // P
    {0x3E,0x41,0x51,0x21,0x5E}, // Q
    {0x7F,0x09,0x19,0x29,0x46}, // R
    {0x46,0x49,0x49,0x49,0x31}, // S
    {0x01,0x01,0x7F,0x01,0x01}, // T
    {0x3F,0x40,0x40,0x40,0x3F}, // U
    {0x1F,0x20,0x40,0x20,0x1F}, // V
    {0x7F,0x20,0x18,0x20,0x7F}, // W
    {0x63,0x14,0x08,0x14,0x63}, // X
    {0x03,0x04,0x78,0x04,0x03}, // Y
    {0x61,0x51,0x49,0x45,0x43}, // Z

    {0x3E,0x51,0x49,0x45,0x3E}, // 0
    {0x00,0x42,0x7F,0x40,0x00}, // 1
    {0x42,0x61,0x51,0x49,0x46}, // 2
    {0x21,0x41,0x45,0x4B,0x31}, // 3
    {0x18,0x14,0x12,0x7F,0x10}, // 4
    {0x27,0x45,0x45,0x45,0x39}, // 5
    {0x3C,0x4A,0x49,0x49,0x30}, // 6
    {0x01,0x71,0x09,0x05,0x03}, // 7
    {0x36,0x49,0x49,0x49,0x36}, // 8
    {0x06,0x49,0x49,0x29,0x1E}  // 9
};

static void hcf() {
    for (;;) {
        asm volatile("cli; hlt");
    }
}

static std::uint32_t pack_color(std::uint32_t color) {
    std::uint32_t r = (color >> 16) & 255;
    std::uint32_t g = (color >> 8) & 255;
    std::uint32_t b = color & 255;

    auto channel = [](std::uint32_t value,
                      std::uint8_t size,
                      std::uint8_t shift) -> std::uint32_t {
        if (size == 0) return 0;
        std::uint64_t max = (1ULL << size) - 1;
        return static_cast<std::uint32_t>(
            ((value * max + 127) / 255) << shift
        );
    };

    return channel(r, fb->red_mask_size, fb->red_mask_shift) |
           channel(g, fb->green_mask_size, fb->green_mask_shift) |
           channel(b, fb->blue_mask_size, fb->blue_mask_shift);
}

static void pixel(std::size_t x, std::size_t y,
                  std::uint32_t color) {
    if (!fb || x >= fb->width || y >= fb->height) return;

    volatile std::uint32_t* address =
        reinterpret_cast<volatile std::uint32_t*>(
            reinterpret_cast<std::uintptr_t>(fb->address) +
            y * fb->pitch + x * 4
        );

    *address = pack_color(color);
}

static void rectangle(std::size_t x, std::size_t y,
                      std::size_t w, std::size_t h,
                      std::uint32_t color) {
    for (std::size_t yy = y; yy < y + h; yy++) {
        for (std::size_t xx = x; xx < x + w; xx++) {
            pixel(xx, yy, color);
        }
    }
}

static int font_index(char c) {
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= '0' && c <= '9') return 26 + c - '0';
    return -1;
}

static std::uint8_t punctuation(char c, int col) {
    static const std::uint8_t question[5] = {0x02,0x01,0x51,0x09,0x06};
    static const std::uint8_t colon[5]    = {0x00,0x36,0x36,0x00,0x00};
    static const std::uint8_t period[5]   = {0x00,0x60,0x60,0x00,0x00};
    static const std::uint8_t comma[5]    = {0x00,0x40,0x20,0x00,0x00};
    static const std::uint8_t dash[5]     = {0x08,0x08,0x08,0x08,0x08};
    static const std::uint8_t underscore[5] = {0x40,0x40,0x40,0x40,0x40};
    static const std::uint8_t slash[5]    = {0x20,0x10,0x08,0x04,0x02};
    static const std::uint8_t equal[5]    = {0x14,0x14,0x14,0x14,0x14};
    static const std::uint8_t less[5]     = {0x08,0x14,0x22,0x41,0x00};
    static const std::uint8_t greater[5]  = {0x00,0x41,0x22,0x14,0x08};
    static const std::uint8_t exclaim[5] = {0x00,0x00,0x5F,0x00,0x00};

    const std::uint8_t blank[5] = {0,0,0,0,0};
    const std::uint8_t* p = blank;

    switch (c) {
        case ':': p = colon; break;
        case '.': p = period; break;
        case ',': p = comma; break;
        case '-': p = dash; break;
        case '_': p = underscore; break;
        case '/': p = slash; break;
        case '=': p = equal; break;
        case '<': p = less; break;
        case '>': p = greater; break;
        case '!': p = exclaim; break;
        default: break;
    }

    return p[col];
}

static void draw_character(std::size_t x, std::size_t y,
                           char c, std::uint32_t color) {
    if (c == ' ') {
        rectangle(x, y, CHAR_W, LINE_H, BLACK);
        return;
    }

    int index = font_index(c);

    for (int col = 0; col < 6; col++) {
        for (int row = 0; row < 8; row++) {
            bool on = false;

            if (col < 5 && row < 7) {
                std::uint8_t bits = index >= 0
                    ? font[index][col]
                    : punctuation(c, col);

                on = (bits >> row) & 1;
            }

            rectangle(x + col * SCALE, y + row * SCALE,
                      SCALE, SCALE, on ? color : BLACK);
        }
    }
}

static void scroll_screen() {
    const std::size_t rows = fb->height - LINE_H;

    for (std::size_t y = 0; y < rows; y++) {
        for (std::size_t x = 0; x < fb->width; x++) {
            volatile std::uint32_t* dst =
                reinterpret_cast<volatile std::uint32_t*>(
                    reinterpret_cast<std::uintptr_t>(fb->address) +
                    y * fb->pitch + x * 4
                );

            volatile std::uint32_t* src =
                reinterpret_cast<volatile std::uint32_t*>(
                    reinterpret_cast<std::uintptr_t>(fb->address) +
                    (y + LINE_H) * fb->pitch + x * 4
                );

            *dst = *src;
        }
    }

    rectangle(0, rows, fb->width, LINE_H, BLACK);
    cursor_y = rows;
}

static void tri_term_newline() {
    if (tri_term_line < TRI_TERM_LINES - 1) {
        tri_term_line++;
    } else {
        for (int i = 1; i < TRI_TERM_LINES; i++) {
            for (int j = 0; j < TRI_TERM_COLS; j++)
                tri_term_output[i - 1][j] = tri_term_output[i][j];
            tri_term_colors[i - 1] = tri_term_colors[i];
        }
        for (int j = 0; j < TRI_TERM_COLS; j++)
            tri_term_output[TRI_TERM_LINES - 1][j] = 0;
    }

    tri_term_col = 0;
    for (int j = 0; j < TRI_TERM_COLS; j++)
        tri_term_output[tri_term_line][j] = 0;
}

static void tri_term_put(char c, std::uint32_t color) {
    if (c == '\n') {
        tri_term_newline();
        return;
    }

    if (c == '\b') {
        if (tri_term_col > 0) {
            tri_term_col--;
            tri_term_output[tri_term_line][tri_term_col] = 0;
        }
        return;
    }

    if (tri_term_col >= TRI_TERM_COLS - 1)
        tri_term_newline();

    tri_term_output[tri_term_line][tri_term_col++] = c;
    tri_term_output[tri_term_line][tri_term_col] = 0;
    tri_term_colors[tri_term_line] = color;
}

static void tri_term_clear() {
    for (int i = 0; i < TRI_TERM_LINES; i++) {
        for (int j = 0; j < TRI_TERM_COLS; j++)
            tri_term_output[i][j] = 0;
        tri_term_colors[i] = 0xFFFFFF;
    }
    tri_term_line = 0;
    tri_term_col = 0;
}

static void newline() {
    if (tri_term_capture) {
        tri_term_newline();
        return;
    }

    cursor_x = 16;
    cursor_y += LINE_H;

    if (cursor_y + LINE_H >= fb->height) {
        scroll_screen();
    }
}

static void put_char(char c, std::uint32_t color = WHITE) {
    if (tri_term_capture) {
        tri_term_put(c, color);
        return;
    }

    if (c == '\n') {
        newline();
        return;
    }

    if (c == '\b') {
        if (cursor_x > 16) {
            cursor_x -= CHAR_W;
            rectangle(cursor_x, cursor_y, CHAR_W, LINE_H, BLACK);
        }
        return;
    }

    if (cursor_x + CHAR_W >= fb->width) {
        newline();
    }

    draw_character(cursor_x, cursor_y, c, color);
    cursor_x += CHAR_W;
}

static void print(const char* s, std::uint32_t color = WHITE) {
    while (*s) put_char(*s++, color);
}

static void println(const char* s, std::uint32_t color = WHITE) {
    print(s, color);
    newline();
}

static bool equal(const char* a, const char* b) {
    while (*a && *b) {
        char x = *a++;
        char y = *b++;

        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;

        if (x != y) return false;
    }

    return *a == *b;
}

static void copy_name(const char* s) {
    std::size_t i = 0;

    while (s[i] && i < sizeof(username) - 1) {
        username[i] = s[i];
        i++;
    }

    username[i] = 0;
}

static void prompt() {
    print("<", GREEN);
    print(username, GREEN);
    print(": ", GREEN);
}

static void banner() {
    println("APEXOS  Vb1.0  THIS IS NOT A RELEASE  BETA  1.0  TEST 1", GREEN);
    println("TYPE HELP FOR AVAILABLE CMDS", WHITE);
    println("TYPE NAME TO RENAME YOUR USER", WHITE);
}

static void clear_screen() {
    rectangle(0, 0, fb->width, fb->height, BLACK);
    cursor_x = 16;
    cursor_y = 16;
}

static void show_help() {
    println("APEXOS COMMAND LIST", GREEN);
    println("-------------------", GREY);
    println("HELP       - SHOW COMMANDS");
    println("CLEAR      - CLEAR SCREEN");
    println("CLS        - CLEAR SCREEN");
    println("ABOUT      - ABOUT APEXOS");
    println("VERSION    - SHOW VERSION");
    println("VER        - SHOW VERSION");
    println("NAME       - RENAME YOUR USER");
    println("WHOAMI     - SHOW YOUR USERNAME");
    println("ECHO       - PRINT TEXT");
    println("BANNER     - SHOW APEXOS BANNER");
    println("LS         - LIST VIRTUAL FILES");
    println("CAT        - READ A VIRTUAL FILE");
    println("PWD        - SHOW CURRENT LOCATION");
    println("UNAME      - SYSTEM INFORMATION");
    println("MOTD       - MESSAGE OF THE DAY");
    println("CREDITS    - APEXOS CREDITS");
    println("REBOOT     - RESTART THE VM");
    println("SHUTDOWN   - STOP THE VM");
    println("TRIUI      - OPEN THE TRIUI DESKTOP");
#if APEXOS_BETA
    println("DEV        - BETA DEVELOPER COMMANDS", YELLOW);
#endif
}

static void dev_command(const char* args) {
#if APEXOS_BETA
    if (equal(args, "INFO")) {
        println("APEXOS DEVELOPER INFORMATION", YELLOW);
        println("VERSION: VB1.0");
        println("CHANNEL: BETA");
        println("BOOTLOADER: LIMINE");
        println("DISPLAY: FRAMEBUFFER");
        println("INPUT: PS/2 KEYBOARD");
        println("SHELL: APEXOS BUILT-IN");
    } else if (equal(args, "HELP") || *args == 0) {
        println("BETA DEVELOPER COMMANDS", YELLOW);
        println("DEV HELP  - THIS LIST");
        println("DEV INFO  - SYSTEM DETAILS");
        println("DEV TEST  - SCREEN TEST");
        println("DEV COLOR - COLOR TEST");
    } else if (equal(args, "TEST")) {
        println("APEXOS BETA TEST", YELLOW);
        println("KEYBOARD: ENABLED", GREEN);
        println("TEXT OUTPUT: ENABLED", GREEN);
        println("FRAMEBUFFER: ENABLED", GREEN);
        println("SHELL: ENABLED", GREEN);
    } else if (equal(args, "COLOR")) {
        println("GREEN TEXT", GREEN);
        println("WHITE TEXT", WHITE);
        println("YELLOW TEXT", YELLOW);
        println("BLUE TEXT", BLUE);
        println("RED TEXT", RED);
    } else {
        println("UNKNOWN DEV COMMAND. TYPE DEV HELP.", RED);
    }
#else
    (void)args;
    println("DEV COMMANDS ARE NOT AVAILABLE IN THIS BUILD.", RED);
#endif
}

static void reboot_system() {
    println("REBOOTING...", YELLOW);

    for (volatile int i = 0; i < 1000000; i++) {
        asm volatile("pause");
    }

    asm volatile("cli");

    // Wait for the keyboard controller input buffer to empty.
    std::uint8_t status = 0x02;
    for (int i = 0; i < 100000; i++) {
        asm volatile("inb $0x64, %0" : "=a"(status));
        if (!(status & 0x02)) break;
    }

    // Request a system reset through the keyboard controller.
    asm volatile("outb %0, %1"
        :
        : "a"(static_cast<std::uint8_t>(0xFE)),
          "Nd"(static_cast<std::uint16_t>(0x64)));

    hcf();
}

static char keyboard_character(std::uint8_t code);
static void triui();

static void run_command(char* line) {
    while (*line == ' ') line++;

    if (*line == 0) return;

    char* args = line;

    while (*args && *args != ' ') args++;

    if (*args) {
        *args++ = 0;
        while (*args == ' ') args++;
    }

    if (tri_term_capture &&
        (equal(line, "TRIUI") || equal(line, "REBOOT") ||
         equal(line, "SHUTDOWN") || (equal(line, "NAME") && !*args))) {
        println("COMMAND NOT AVAILABLE INSIDE TRIUI TERMINAL.", RED);
        return;
    }

    if (equal(line, "HELP")) {
        show_help();
    } else if (equal(line, "CLEAR") || equal(line, "CLS")) {
        if (tri_term_capture) tri_term_clear();
        else clear_screen();
    } else if (equal(line, "ABOUT")) {
        println("APEXOS 2.0 - NEXT GENERATION FORK.");
        println("DEVELOPED BY XTECT-DEV.");
        println("ORIGINAL PROJECT BY PARGE-DEV.");
    } else if (equal(line, "VERSION") || equal(line, "VER")) {
        println("APEXOS 2.0 - ALPHA 1", GREEN);
    } else if (equal(line, "WHOAMI")) {
        println(username, GREEN);
    } else if (equal(line, "NAME")) {
        if (*args) {
            copy_name(args);
            print("USERNAME CHANGED TO ", GREEN);
            println(username, GREEN);
        } else {
            waiting_for_name = true;
            println("ENTER YOUR NEW USERNAME:", YELLOW);
        }
    } else if (equal(line, "ECHO")) {
        println(args);
    } else if (equal(line, "BANNER")) {
        banner();
    } else if (equal(line, "LS")) {
        println("README.TXT");
        println("COMMANDS.TXT");
        println("THESE ARE VIRTUAL FILES.");
    } else if (equal(line, "CAT")) {
        if (equal(args, "README.TXT")) {
            println("APEXOS 2.0 ALPHA 2", GREEN);
            println("A TEXT BASED OPERATING SYSTEM.");
            println("FORK DEVELOPER: XTECT-DEV.");
            println("ORIGINAL PROJECT: PARGE-DEV.");
            println("KERNEL: C++");
            println("BOOTLOADER: LIMINE");
            println("THANK YOU FOR TESTING APEXOS!");
        } else if (equal(args, "COMMANDS.TXT")) {
            println("APEXOS COMMANDS", GREEN);
            println("HELP - SHOW COMMANDS");
            println("ABOUT - ABOUT APEXOS");
            println("VERSION - SHOW VERSION");
            println("LS - LIST FILES");
            println("CAT - READ FILES");
            println("CREDITS - SHOW CREDITS");
            println("REBOOT - RESTART");
            println("SHUTDOWN - HALT");
            println("TRIUI - OPEN DESKTOP");
        } else {
            println("FILE NOT FOUND.", RED);
        }
    } else if (equal(line, "PWD")) {
        println("/");
    } else if (equal(line, "UNAME")) {
        bool all = false;
        bool sysname = false;
        bool nodename = false;
        bool release = false;
        bool version = false;
        bool machine = false;
        bool operating_system = false;
        bool help = false;
        bool version_info = false;

        while (*args == ' ') args++;

        if (!*args) {
            sysname = true;
        }

        while (*args) {
            while (*args == ' ') args++;
            if (!*args) break;

            char* option = args;
            while (*args && *args != ' ') args++;
            if (*args) *args++ = 0;

            if (equal(option, "--all") || equal(option, "-a")) {
                all = true;
            } else if (equal(option, "--kernel-name")) {
                sysname = true;
            } else if (equal(option, "--nodename")) {
                nodename = true;
            } else if (equal(option, "--kernel-release")) {
                release = true;
            } else if (equal(option, "--kernel-version")) {
                version = true;
            } else if (equal(option, "--machine")) {
                machine = true;
            } else if (equal(option, "--operating-system")) {
                operating_system = true;
            } else if (equal(option, "--help") || equal(option, "-h")) {
                help = true;
            } else if (equal(option, "--version") || equal(option, "-V")) {
                version_info = true;
            } else if (option[0] == '-' && option[1] && option[1] != '-') {
                for (int i = 1; option[i]; ++i) {
                    switch (option[i]) {
                        case 'a': all = true; break;
                        case 's': sysname = true; break;
                        case 'n': nodename = true; break;
                        case 'r': release = true; break;
                        case 'v': version = true; break;
                        case 'm': machine = true; break;
                        case 'o': operating_system = true; break;
                        case 'h': help = true; break;
                        case 'V': version_info = true; break;
                        default:
                            print("UNAME: INVALID OPTION ", RED);
                            println(option, RED);
                            return;
                    }
                }
            } else {
                print("UNAME: INVALID OPTION ", RED);
                println(option, RED);
                return;
            }
        }

        if (help) {
            println("Print ApexOS system information.");
            println("Usage: uname [OPTION]...");
            println("  -a, --all               Show all information");
            println("  -s, --kernel-name       Kernel name");
            println("  -n, --nodename          Network node name");
            println("  -r, --kernel-release    Kernel release");
            println("  -v, --kernel-version    Kernel version");
            println("  -m, --machine           Machine hardware name");
            println("  -o, --operating-system  Operating system");
            println("  -h, --help              Show this help");
            println("  -V, --version           Show version");
        } else if (version_info) {
            println("uname (ApexOS) 2.0-alpha1");
        } else {
            if (all) {
                sysname = nodename = release = version =
                    machine = operating_system = true;
            }

            bool first = true;
            if (sysname) {
                if (!first) print(" ", WHITE);
                print("ApexOS", WHITE);
                first = false;
            }
            if (nodename) {
                if (!first) print(" ", WHITE);
                print("apexos", WHITE);
                first = false;
            }
            if (release) {
                if (!first) print(" ", WHITE);
                print("2.0-alpha1", WHITE);
                first = false;
            }
            if (version) {
                if (!first) print(" ", WHITE);
                print("#1 XTEct-DEV", WHITE);
                first = false;
            }
            if (machine) {
                if (!first) print(" ", WHITE);
                print("x86_64", WHITE);
                first = false;
            }
            if (operating_system) {
                if (!first) print(" ", WHITE);
                print("ApexOS", WHITE);
            }
            println("");
        }
    } else if (equal(line, "MOTD")) {
        println("WELCOME TO APEXOS BETA!");
        println("THANK YOU FOR TESTING.");
    } else if (equal(line, "CREDITS")) {
        println("APEXOS 2.0");
        println("FORK DEVELOPER: XTECT-DEV");
        println("ORIGINAL DEVELOPER: PARGE-DEV");
        println("BOOTLOADER: LIMINE");
        println("KERNEL: C++");
    } else if (equal(line, "DEV")) {
        dev_command(args);
    } else if (equal(line, "TRIUI")) {
        triui();
    } else if (equal(line, "REBOOT")) {
        reboot_system();
    } else if (equal(line, "SHUTDOWN")) {
        println("SHUTTING DOWN. YOU CAN CLOSE THE VM.", YELLOW);
        hcf();
    } else {
        print("UNKNOWN COMMAND: ", RED);
        println(line, RED);
        println("TYPE HELP TO SEE AVAILABLE COMMANDS.");
    }
}

static std::uint8_t inb(std::uint16_t port) {
    std::uint8_t value;
    asm volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void outb(std::uint16_t port, std::uint8_t value) {
    asm volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static bool wait_input_clear() {
    for (int i = 0; i < 100000; i++) {
        if (!(inb(0x64) & 0x02)) return true;
        asm volatile("pause");
    }
    return false;
}

static bool wait_aux_output() {
    for (int i = 0; i < 100000; i++) {
        std::uint8_t status = inb(0x64);
        if ((status & 0x21) == 0x21) return true;
        asm volatile("pause");
    }
    return false;
}

static std::uint8_t mouse_response = 0;
static bool mouse_write(std::uint8_t value) {
    if (!wait_input_clear()) return false;
    outb(0x64, 0xD4);
    if (!wait_input_clear()) return false;
    outb(0x60, value);

    for (int i = 0; i < 1000000; i++) {
        std::uint8_t status = inb(0x64);
        if (status & 0x01) {
            std::uint8_t response = inb(0x60);
            return ((status & 0x20) && response == 0xFA);
        }
        asm volatile("pause");
    }
    return false;
}

static int mouse_initialize() {
    if (!wait_input_clear()) return 1;
    outb(0x64, 0xAD); // Disable keyboard port.

    if (!wait_input_clear()) return 2;
    outb(0x64, 0xA7); // Disable mouse port.

    // Discard stale controller output.
    for (int i = 0; i < 32; i++) {
        if (!(inb(0x64) & 0x01)) break;
        (void)inb(0x60);
    }

    if (!wait_input_clear()) return 3;
    outb(0x64, 0x20); // Read configuration byte.

    bool got_config = false;
    std::uint8_t config = 0;
    for (int i = 0; i < 100000; i++) {
        if (inb(0x64) & 0x01) {
            config = inb(0x60);
            got_config = true;
            break;
        }
        asm volatile("pause");
    }
    if (!got_config) return 4;

    config &= static_cast<std::uint8_t>(~0x03);
    config &= static_cast<std::uint8_t>(~0x30);

    if (!wait_input_clear()) return 5;
    outb(0x64, 0x60);
    if (!wait_input_clear()) return 5;
    outb(0x60, config);

    if (!wait_input_clear()) return 6;
    outb(0x64, 0xAE); // Re-enable keyboard port.

    if (!wait_input_clear()) return 7;
    outb(0x64, 0xA8); // Enable mouse port.

    if (!mouse_write(0xF6)) return 100 + mouse_response;
    if (!mouse_write(0xF4)) return 6;

    return 0;
}

// PIT channel 2 provides a roughly accurate delay without requiring interrupts.
static void delay_ten_seconds() {
    const std::uint8_t original = inb(0x61);

    for (int tick = 0; tick < 1000; tick++) {
        // Gate low while programming a 10 ms one-shot countdown.
        outb(0x61, static_cast<std::uint8_t>(original & ~0x03));
        outb(0x43, 0xB0); // Channel 2, low/high byte, mode 0.
        const std::uint16_t divisor = 11932;
        outb(0x42, static_cast<std::uint8_t>(divisor & 0xFF));
        outb(0x42, static_cast<std::uint8_t>(divisor >> 8));
        outb(0x61, static_cast<std::uint8_t>((original & ~0x02) | 0x01));

        bool finished = false;
        for (int spin = 0; spin < 2000000; spin++) {
            if (inb(0x61) & 0x20) {
                finished = true;
                break;
            }
            asm volatile("pause");
        }

        // If the PIT is unavailable, don't get stuck in the startup screen.
        if (!finished) break;
    }

    outb(0x61, original);
}

static void ui_text(std::size_t x, std::size_t y,
                    const char* s, std::uint32_t color) {
    while (*s) {
        char c = *s++;
        if (c != ' ') {
            int index = font_index(c);
            for (int col = 0; col < 5; col++) {
                std::uint8_t bits = index >= 0
                    ? font[index][col]
                    : punctuation(c, col);
                for (int row = 0; row < 7; row++) {
                    if ((bits >> row) & 1) {
                        rectangle(x + col * 2, y + row * 2, 2, 2, color);
                    }
                }
            }
        }
        x += 12;
    }
}

static void ui_number(std::size_t x, std::size_t y,
                       std::size_t value, std::uint32_t color) {
    char digits[21];
    int count = 0;
    do {
        digits[count++] = '0' + value % 10;
        value /= 10;
    } while (value && count < 20);
    char output[21];
    for (int i = 0; i < count; i++) output[i] = digits[count - 1 - i];
    output[count] = '\0';
    ui_text(x, y, output, color);
}


static void ui_draw_cursor(std::size_t x, std::size_t y) {
    // Small outlined arrow cursor.
    for (std::size_t row = 0; row < 15; row++) {
        std::size_t width = row / 2 + 1;
        for (std::size_t col = 0; col < width; col++) {
            pixel(x + col, y + row, 0x101010);
        }
    }
    for (std::size_t row = 1; row < 13; row++) {
        std::size_t width = row / 2;
        for (std::size_t col = 1; col < width; col++) {
            pixel(x + col, y + row, 0xFFFFFF);
        }
    }
}


static std::uint32_t cursor_background[15][15];
static std::size_t old_cursor_x = 0;
static std::size_t old_cursor_y = 0;
static bool cursor_saved = false;

static void ui_move_cursor(std::size_t x, std::size_t y) {
    if (cursor_saved) {
        for (std::size_t row = 0; row < 15; row++) {
            for (std::size_t col = 0; col < 15; col++) {
                pixel(old_cursor_x + col, old_cursor_y + row,
                      cursor_background[row][col]);
            }
        }
    }

    for (std::size_t row = 0; row < 15; row++) {
        for (std::size_t col = 0; col < 15; col++) {
            std::size_t px = x + col;
            std::size_t py = y + row;
            if (px >= fb->width || py >= fb->height) {
                cursor_background[row][col] = 0;
                continue;
            }

            volatile std::uint32_t* address =
                reinterpret_cast<volatile std::uint32_t*>(
                    reinterpret_cast<std::uintptr_t>(fb->address) +
                    py * fb->pitch + px * 4
                );
            cursor_background[row][col] = *address;
        }
    }

    old_cursor_x = x;
    old_cursor_y = y;
    cursor_saved = true;
    ui_draw_cursor(x, y);
}

static void ui_draw_icon(std::size_t x, std::size_t y,
                         const char* label, int kind) {
    rectangle(x + 8, y + 4, 42, 34, 0x101820);
    rectangle(x + 10, y + 6, 38, 30, 0xD8E7F5);

    if (kind == 0) {
        rectangle(x + 15, y + 11, 28, 18, 0x3979B9);
        rectangle(x + 18, y + 14, 22, 12, 0xA9D7F5);
        rectangle(x + 26, y + 30, 6, 3, 0x555555);
    } else if (kind == 1) {
        rectangle(x + 15, y + 11, 28, 22, 0x202830);
        rectangle(x + 18, y + 14, 22, 15, 0xD8E7F5);
        ui_text(x + 20, y + 17, ">_", 0x17365D);
    } else if (kind == 3) {
        // Pixel-style HTML5 shield.
        rectangle(x + 16, y + 10, 26, 3, 0xE44D26);
        rectangle(x + 14, y + 13, 30, 5, 0xE44D26);
        rectangle(x + 16, y + 18, 26, 5, 0xE44D26);
        rectangle(x + 18, y + 23, 22, 4, 0xE44D26);
        rectangle(x + 20, y + 27, 18, 4, 0xE44D26);
        rectangle(x + 22, y + 31, 14, 3, 0xE44D26);
        rectangle(x + 29, y + 14, 10, 3, 0xFFFFFF);
        rectangle(x + 25, y + 19, 14, 3, 0xFFFFFF);
        rectangle(x + 27, y + 24, 9, 3, 0xFFFFFF);
    } else {
        rectangle(x + 15, y + 11, 28, 22, 0xE5C65A);
        rectangle(x + 19, y + 15, 20, 14, 0xFFF3B0);
        rectangle(x + 23, y + 18, 12, 2, 0x7A6420);
        rectangle(x + 23, y + 23, 12, 2, 0x7A6420);
    }

    ui_text(x, y + 44, label, 0xFFFFFF);
}



struct TriWindow {
    int id;
    std::size_t x;
    std::size_t y;
    std::size_t width;
    std::size_t height;
};

static constexpr int MAX_TRI_WINDOWS = 8;
static TriWindow tri_windows[MAX_TRI_WINDOWS];
static int tri_window_count = 0;

static std::size_t tri_window_width() {
    return fb->width > 560 ? 520 : fb->width - 40;
}

static std::size_t tri_window_height() {
    return fb->height > 420 ? 300 : fb->height - 100;
}

static void tri_open_window(int id) {
    if (tri_window_count >= MAX_TRI_WINDOWS) return;

    std::size_t w = tri_window_width();
    std::size_t h = tri_window_height();

    std::size_t x = 35 + (tri_window_count * 28);
    std::size_t y = 35 + (tri_window_count * 24);

    if (x + w > fb->width) x = fb->width - w;
    if (y + h > fb->height - 42) y = fb->height - 42 - h;

    tri_windows[tri_window_count++] = {id, x, y, w, h};
    tri_focused_window = id;
}

static void tri_raise_window(int index) {
    if (index < 0 || index >= tri_window_count) return;

    TriWindow selected = tri_windows[index];

    for (int i = index; i < tri_window_count - 1; ++i)
        tri_windows[i] = tri_windows[i + 1];

    tri_windows[tri_window_count - 1] = selected;
}

static void tri_close_window(int index) {
    if (index < 0 || index >= tri_window_count) return;

    for (int i = index; i < tri_window_count - 1; ++i)
        tri_windows[i] = tri_windows[i + 1];

    --tri_window_count;
}

static void ui_draw_window(const TriWindow& window) {
    int window_id = window.id;
    std::size_t x = window.x;
    std::size_t y = window.y;

    if (!window_id) return;

    std::size_t max_w = window.width;
    std::size_t max_h = window.height;

    if (max_w < 180 || max_h < 120) return;

    rectangle(x + 5, y + 5, max_w, max_h, 0x101820);
    rectangle(x, y, max_w, max_h, 0xD8E0E8);
    rectangle(x + 2, y + 2, max_w - 4, max_h - 4, 0xF0F3F7);
    rectangle(x + 2, y + 2, max_w - 4, 28, 0x244A70);

    const char* title =
        window_id == 1 ? "MY COMPUTER" :
        window_id == 2 ? "TRIUI TERMINAL" :
        window_id == 3 ? "ABOUT TRIUI" :
                         "HTML VIEWER";

    ui_text(x + 12, y + 9, title, 0xFFFFFF);

    rectangle(x + max_w - 25, y + 7, 14, 14, 0xB74747);
    ui_text(x + max_w - 22, y + 9, "X", 0xFFFFFF);

    if (window_id == 1) {
        ui_text(x + 20, y + 55, "APEXOS COMPUTER", 0x17365D);
        ui_text(x + 20, y + 85, "SYSTEM: APEXOS", 0x202830);
        ui_text(x + 20, y + 110, "BOOT: LIMINE", 0x202830);
        ui_text(x + 20, y + 135, "ARCH: X86 64", 0x202830);
    } else if (window_id == 2) {
        // Terminal display.
        rectangle(x + 7, y + 34, max_w - 14, max_h - 41, 0x080C10);

        for (int i = 0; i <= tri_term_line; i++) {
            ui_text(x + 14, y + 42 + i * 18,
                    tri_term_output[i],
                    tri_term_colors[i] ? tri_term_colors[i] : 0xFFFFFF);
        }

        char prompt_line[MAX_INPUT + 3] = "> ";
        std::size_t n = tri_term_input_length;
        if (n > MAX_INPUT - 1) n = MAX_INPUT - 1;

        for (std::size_t i = 0; i < n; i++)
            prompt_line[i + 2] = tri_term_input[i];

        prompt_line[n + 2] = 0;

        ui_text(x + 14, y + max_h - 25, prompt_line, 0xFFFFFF);
    } else if (window_id == 3) {
        ui_text(x + 20, y + 55, "TRIUI DESKTOP", 0x17365D);
        ui_text(x + 20, y + 85, "MADE FOR APEXOS", 0x202830);
        ui_text(x + 20, y + 110, "FORK: XTECT-DEV", 0x202830);
    } else if (window_id == 4) {
        ui_text(x + 20, y + 55, "APEXOS HTML VIEWER", 0xE44D26);
        ui_text(x + 20, y + 90, "HTML APP RUNTIME", 0x202830);
        ui_text(x + 20, y + 120, "VIEWER WINDOW READY", 0x202830);
        ui_text(x + 20, y + 155, "HTML RENDERER: IN DEVELOPMENT", 0x555555);
    }

    // Visible bottom-right resize handle.
    rectangle(x + max_w - 14, y + max_h - 14, 10, 10, 0x54718A);
    rectangle(x + max_w - 11, y + max_h - 11, 7, 7, 0xF0F3F7);
    rectangle(x + max_w - 5, y + max_h - 5, 3, 3, 0x54718A);
}

static void ui_draw_desktop(bool start_menu,
                            std::size_t mouse_x, std::size_t mouse_y,
                            int mouse_status, int draw_count) {
    bool mouse_available = (mouse_status == 0);

    rectangle(0, 0, fb->width, fb->height, 0x17365D);
    rectangle(0, 0, fb->width, 5, 0x4F86B5);
    rectangle(0, 5, fb->width, 2, 0x75A9D2);

    ui_text(24, 18, "TRIUI DESKTOP", 0xFFFFFF);
    ui_text(220, 18, mouse_available ? "MOUSE INIT OK" : "MOUSE ERROR:", 0xFFFFFF);
    if (!mouse_available) ui_number(430, 18, mouse_status, 0xFFFFFF);

    ui_text(24, 35, "WIDTH:", 0xFFFFFF);
    ui_number(100, 35, fb->width, 0xFFFFFF);
    ui_text(24, 52, "HEIGHT:", 0xFFFFFF);
    ui_number(100, 52, fb->height, 0xFFFFFF);

    ui_draw_icon(22, 55, "COMPUTER", 0);
    ui_draw_icon(22, 135, "TERMINAL", 1);
    ui_draw_icon(22, 215, "ABOUT", 2);
    ui_draw_icon(112, 55, "HTML", 3);

    // Draw windows from back to front.
    if (draw_count > tri_window_count) draw_count = tri_window_count;

    for (int i = 0; i < draw_count; ++i) {
        ui_draw_window(tri_windows[i]);
    }

    const std::size_t bar_y = fb->height - 42;
    rectangle(0, bar_y, fb->width, 42, 0x101820);
    rectangle(0, bar_y, fb->width, 2, 0x54718A);
    rectangle(10, bar_y + 7, 88, 28, 0x315F88);
    rectangle(12, bar_y + 9, 84, 24, 0x3979B9);
    ui_text(28, bar_y + 16, "START", 0xFFFFFF);
    ui_text(fb->width > 130 ? fb->width - 112 : 8,
            bar_y + 16, "APEXOS", 0xFFFFFF);

    if (start_menu) {
        std::size_t menu_y = bar_y > 230 ? bar_y - 190 : 8;
        rectangle(8, menu_y, 205, 190, 0x101820);
        rectangle(10, menu_y + 2, 201, 186, 0xE7EDF3);
        rectangle(10, menu_y + 2, 201, 30, 0x244A70);
        ui_text(22, menu_y + 12, "TRIUI MENU", 0xFFFFFF);
        ui_text(22, menu_y + 52, "COMPUTER", 0x202830);
        ui_text(22, menu_y + 82, "TERMINAL", 0x202830);
        ui_text(22, menu_y + 112, "ABOUT TRIUI", 0x202830);
        ui_text(22, menu_y + 152, "EXIT TRIUI", 0xB74747);
    }

    if (!mouse_available)
        ui_text(125, bar_y + 16, "NO PS2 MOUSE", 0xFFFFFF);

    cursor_saved = false;
    ui_move_cursor(mouse_x, mouse_y);
}

static void ui_toggle_drag_outline(std::size_t x, std::size_t y,
                                   std::size_t w, std::size_t h) {
    if (!fb || w < 2 || h < 2) return;

    auto toggle_pixel = [](std::size_t px, std::size_t py) {
        if (px >= fb->width || py >= fb->height) return;

        volatile std::uint32_t* address =
            reinterpret_cast<volatile std::uint32_t*>(
                reinterpret_cast<std::uintptr_t>(fb->address) +
                py * fb->pitch + px * 4
            );

        *address ^= 0x00FFFFFF;
    };

    for (std::size_t i = 0; i < w; ++i) {
        toggle_pixel(x + i, y);
        toggle_pixel(x + i, y + h - 1);
    }

    for (std::size_t i = 1; i + 1 < h; ++i) {
        toggle_pixel(x, y + i);
        toggle_pixel(x + w - 1, y + i);
    }
}

static void triui() {
    clear_screen();
    rectangle(0, 0, fb->width, fb->height, 0x101820);
    ui_text(24, 24, "TRIUI IS STARTING", 0xFFFFFF);
    ui_text(24, 54, "PLEASE WAIT", 0xB8D7F0);
    delay_ten_seconds();

    int mouse_init_error = mouse_initialize();
    bool mouse_available = (mouse_init_error == 0);

    std::size_t mouse_x = fb->width / 2;
    std::size_t mouse_y = fb->height / 2;

    std::uint8_t packet[3] = {0, 0, 0};
    int packet_index = 0;

    bool left_was_down = false;
    bool start_menu = false;

    bool dragging = false;
    bool resizing = false;

    std::size_t drag_offset_x = 0;
    std::size_t drag_offset_y = 0;

    std::size_t resize_mouse_x = 0;
    std::size_t resize_mouse_y = 0;
    std::size_t resize_start_width = 0;
    std::size_t resize_start_height = 0;

    std::size_t win_w = tri_window_width();
    std::size_t win_h = tri_window_height();

    tri_window_count = 0;

    ui_draw_desktop(start_menu, mouse_x, mouse_y,
                    mouse_init_error, tri_window_count);

    for (;;) {
        std::uint8_t status = inb(0x64);

        if (!(status & 0x01)) {
            asm volatile("pause");
            continue;
        }

        std::uint8_t data = inb(0x60);

        if (status & 0x20) {
            if (!mouse_available) continue;

            if (packet_index == 0 && !(data & 0x08)) continue;
            packet[packet_index++] = data;

            if (packet_index == 3) {
                packet_index = 0;

                if (packet[0] & 0xC0) continue;

                int dx = packet[1];
                int dy = packet[2];

                if (packet[0] & 0x10) dx -= 256;
                if (packet[0] & 0x20) dy -= 256;

                long next_x = static_cast<long>(mouse_x) + dx;
                long next_y = static_cast<long>(mouse_y) - dy;

                if (next_x < 0) next_x = 0;
                if (next_y < 0) next_y = 0;

                if (next_x >= static_cast<long>(fb->width))
                    next_x = static_cast<long>(fb->width) - 1;
                if (next_y >= static_cast<long>(fb->height))
                    next_y = static_cast<long>(fb->height) - 1;

                mouse_x = static_cast<std::size_t>(next_x);
                mouse_y = static_cast<std::size_t>(next_y);

                bool left_down = (packet[0] & 0x01) != 0;
                bool clicked = left_down && !left_was_down;
                bool released = !left_down && left_was_down;
                left_was_down = left_down;

                if (released && (dragging || resizing)) {
                    TriWindow& w = tri_windows[tri_window_count - 1];

                    ui_toggle_drag_outline(
                        w.x, w.y, w.width, w.height
                    );

                    dragging = false;
                    resizing = false;

                    ui_draw_desktop(start_menu, mouse_x, mouse_y,
                                    mouse_init_error, tri_window_count);
                    continue;
                }

                if (clicked && !dragging) {
                    std::size_t bar_y = fb->height - 42;

                    if (mouse_y >= bar_y && mouse_x <= 105) {
                        start_menu = !start_menu;
                        ui_draw_desktop(start_menu, mouse_x, mouse_y,
                                        mouse_init_error, tri_window_count);
                        continue;
                    }

                    if (start_menu) {
                        std::size_t menu_y = bar_y > 230 ? bar_y - 190 : 8;

                        if (mouse_x >= 10 && mouse_x <= 210) {
                            if (mouse_y >= menu_y + 42 &&
                                mouse_y < menu_y + 75) {
                                tri_open_window(1);
                                start_menu = false;
                            } else if (mouse_y >= menu_y + 75 &&
                                       mouse_y < menu_y + 105) {
                                tri_open_window(2);
                                start_menu = false;
                            } else if (mouse_y >= menu_y + 105 &&
                                       mouse_y < menu_y + 140) {
                                tri_open_window(3);
                                start_menu = false;
                            } else if (mouse_y >= menu_y + 140 &&
                                       mouse_y < menu_y + 180) {
                                clear_screen();
                                tri_window_count = 0;
                                return;
                            }
                        }

                        start_menu = false;
                        ui_draw_desktop(start_menu, mouse_x, mouse_y,
                                        mouse_init_error, tri_window_count);
                        continue;
                    }

                    // Find the topmost window under the mouse.
                    int hit = -1;

                    for (int i = tri_window_count - 1; i >= 0; --i) {
                        TriWindow& w = tri_windows[i];

                        if (mouse_x >= w.x && mouse_x <= w.x + w.width &&
                            mouse_y >= w.y && mouse_y <= w.y + w.height) {
                            hit = i;
                            break;
                        }
                    }

                    if (hit >= 0) {
                        tri_raise_window(hit);
                        int top = tri_window_count - 1;
                        tri_focused_window = tri_windows[top].id;
                        TriWindow& w = tri_windows[top];

                        // Start resizing from the bottom-right corner.
                        if (mouse_x + 20 >= w.x + w.width &&
                            mouse_y + 20 >= w.y + w.height) {

                            resizing = true;
                            resize_mouse_x = mouse_x;
                            resize_mouse_y = mouse_y;
                            resize_start_width = w.width;
                            resize_start_height = w.height;

                            ui_draw_desktop(start_menu, mouse_x, mouse_y,
                                            mouse_init_error, tri_window_count - 1);

                            ui_toggle_drag_outline(
                                w.x, w.y, w.width, w.height
                            );
                            continue;
                        }

                        if (mouse_x >= w.x + w.width - 30 &&
                            mouse_x <= w.x + w.width &&
                            mouse_y >= w.y && mouse_y <= w.y + 30) {
                            tri_close_window(top);
                            tri_focused_window = tri_window_count > 0
                                ? tri_windows[tri_window_count - 1].id : -1;
                            ui_draw_desktop(start_menu, mouse_x, mouse_y,
                                            mouse_init_error, tri_window_count);
                            continue;
                        }

                        if (mouse_y >= w.y && mouse_y < w.y + 30) {
                            dragging = true;
                            drag_offset_x = mouse_x - w.x;
                            drag_offset_y = mouse_y - w.y;

                            // Hide the active window and draw its outline.
                            ui_draw_desktop(start_menu, mouse_x, mouse_y,
                                            mouse_init_error, tri_window_count - 1);

                            ui_toggle_drag_outline(w.x, w.y, w.width, w.height);
                            continue;
                        }

                        ui_draw_desktop(start_menu, mouse_x, mouse_y,
                                        mouse_init_error, tri_window_count);
                        continue;
                    }

                    tri_focused_window = -1;
                    // Desktop icons open additional independent windows.
                    if (mouse_x >= 20 && mouse_x <= 185 &&
                        mouse_y >= 55 && mouse_y <= 280) {
                        if (mouse_x <= 95) {
                            if (mouse_y <= 120)
                                tri_open_window(1);
                            else if (mouse_y >= 135 && mouse_y <= 200)
                                tri_open_window(2);
                            else if (mouse_y >= 215 && mouse_y <= 280)
                                tri_open_window(3);
                        } else if (mouse_x >= 110 && mouse_y <= 120) {
                            tri_open_window(4);
                        }

                        ui_draw_desktop(start_menu, mouse_x, mouse_y,
                                        mouse_init_error, tri_window_count);
                        continue;
                    }
                }

                if (resizing && left_down && tri_window_count > 0) {
                    TriWindow& w = tri_windows[tri_window_count - 1];

                    ui_toggle_drag_outline(
                        w.x, w.y, w.width, w.height
                    );

                    long dx = static_cast<long>(mouse_x) -
                              static_cast<long>(resize_mouse_x);
                    long dy = static_cast<long>(mouse_y) -
                              static_cast<long>(resize_mouse_y);

                    long nw = static_cast<long>(resize_start_width) + dx;
                    long nh = static_cast<long>(resize_start_height) + dy;

                    long max_w = static_cast<long>(fb->width - w.x);
                    long max_h = static_cast<long>(fb->height - 42 - w.y);

                    if (nw < 180) nw = 180;
                    if (nh < 120) nh = 120;
                    if (nw > max_w) nw = max_w;
                    if (nh > max_h) nh = max_h;

                    w.width = static_cast<std::size_t>(nw);
                    w.height = static_cast<std::size_t>(nh);

                    ui_toggle_drag_outline(
                        w.x, w.y, w.width, w.height
                    );

                    cursor_saved = false;
                    ui_move_cursor(mouse_x, mouse_y);

                } else if (dragging && left_down && tri_window_count > 0) {
                    TriWindow& w = tri_windows[tri_window_count - 1];

                    // Erase the previous outline.
                    ui_toggle_drag_outline(w.x, w.y, w.width, w.height);

                    long nx = static_cast<long>(mouse_x) -
                              static_cast<long>(drag_offset_x);
                    long ny = static_cast<long>(mouse_y) -
                              static_cast<long>(drag_offset_y);

                    long max_x = fb->width > win_w
                               ? static_cast<long>(fb->width - win_w) : 0;
                    long max_y = fb->height > 42 + win_h
                               ? static_cast<long>(fb->height - 42 - win_h) : 0;

                    if (nx < 0) nx = 0;
                    if (ny < 0) ny = 0;
                    if (nx > max_x) nx = max_x;
                    if (ny > max_y) ny = max_y;

                    w.x = static_cast<std::size_t>(nx);
                    w.y = static_cast<std::size_t>(ny);

                    // Draw the outline at the new position.
                    ui_toggle_drag_outline(w.x, w.y, w.width, w.height);
                    cursor_saved = false;
                    ui_move_cursor(mouse_x, mouse_y);
                } else if (!dragging) {
                    ui_move_cursor(mouse_x, mouse_y);
                }
            }
        } else {
            // ESC returns to the ApexOS shell.
            if (data == 0x01) {
                clear_screen();
                tri_window_count = 0;
                tri_focused_window = -1;
                return;
            }

            // Send keyboard input to the focused Terminal window.
            if (tri_focused_window == 2 && tri_window_count > 0 &&
                tri_windows[tri_window_count - 1].id == 2) {

                char c = keyboard_character(data);

                if (c == '\b') {
                    if (tri_term_input_length > 0) {
                        tri_term_input_length--;
                        tri_term_input[tri_term_input_length] = 0;
                    }
                } else if (c == '\n') {
                    tri_term_put('>', 0xFFFFFF);
                    tri_term_put(' ', 0xFFFFFF);

                    char command[MAX_INPUT];
                    for (std::size_t i = 0; i < tri_term_input_length; i++)
                        command[i] = tri_term_input[i];
                    command[tri_term_input_length] = 0;

                    tri_term_newline();
                    tri_term_input_length = 0;
                    tri_term_input[0] = 0;

                    if (command[0]) {
                        tri_term_capture = true;
                        run_command(command);
                        tri_term_capture = false;
                    }
                } else if (c >= 32 && c <= 126 &&
                           tri_term_input_length < MAX_INPUT - 1) {
                    tri_term_input[tri_term_input_length++] = c;
                    tri_term_input[tri_term_input_length] = 0;
                }

                ui_draw_desktop(start_menu, mouse_x, mouse_y,
                                mouse_init_error, tri_window_count);
            }
        }
    }
}

static char keyboard_character(std::uint8_t code) {
    if (code >= 0x80) {
        if (code == 0xAA || code == 0xB6) shift_down = false;
        return 0;
    }

    if (code == 0x2A || code == 0x36) {
        shift_down = true;
        return 0;
    }

    if (code == 0x3A) {
        caps_lock = !caps_lock;
        return 0;
    }

    if (code == 0x0E) return '\b';
    if (code == 0x1C) return '\n';
    if (code == 0x39) return ' ';

    const char* normal = nullptr;
    const char* shifted = nullptr;
    int index = -1;

    if (code >= 0x02 && code <= 0x0D) {
        normal = "1234567890-=";
        shifted = "!@#$%^&*()_+";
        index = code - 0x02;
    } else if (code >= 0x10 && code <= 0x1B) {
        normal = "qwertyuiop[]";
        shifted = "QWERTYUIOP{}";
        index = code - 0x10;
    } else if (code >= 0x1E && code <= 0x28) {
        normal = "asdfghjkl;'";
        shifted = "ASDFGHJKL:\"";
        index = code - 0x1E;
    } else if (code >= 0x2C && code <= 0x35) {
        normal = "zxcvbnm,./";
        shifted = "ZXCVBNM<>?";
        index = code - 0x2C;
    }

    if (normal && index >= 0) {
        char c = normal[index];

        if (c >= 'a' && c <= 'z') {
            if (shift_down != caps_lock) c -= 32;
        } else if (shift_down) {
            c = shifted[index];
        }

        return c;
    }

    return 0;
}

static void shell() {
    banner();
    newline();

    for (;;) {
        prompt();
        input_length = 0;

        for (;;) {
            while (!(inb(0x64) & 1)) {
                asm volatile("pause");
            }

            std::uint8_t code = inb(0x60);
            char c = keyboard_character(code);

            if (!c) continue;

            if (c == '\b') {
                if (input_length > 0) {
                    input_length--;
                    put_char('\b');
                }
                continue;
            }

            if (c == '\n') {
                newline();
                input[input_length] = 0;

                if (waiting_for_name) {
                    waiting_for_name = false;

                    if (input_length > 0) {
                        copy_name(input);
                        print("USERNAME CHANGED TO ", GREEN);
                        println(username, GREEN);
                    } else {
                        println("USERNAME NOT CHANGED.", RED);
                    }
                } else {
                    run_command(input);
                }

                break;
            }

            if (input_length < MAX_INPUT - 1) {
                input[input_length++] = c;
                put_char(c);
            }
        }
    }
}

extern "C" void __cxa_pure_virtual() { hcf(); }
extern "C" void __cxa_deleted_virtual() { hcf(); }
extern "C" void _init() {}
extern "C" void _fini() {}

extern "C" void kmain(void) {
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision)) hcf();

    if (framebuffer_request.response == nullptr) hcf();
    if (framebuffer_request.response->framebuffer_count < 1) hcf();

    fb = framebuffer_request.response->framebuffers[0];

    if (fb == nullptr || fb->address == nullptr || fb->bpp != 32) hcf();

    clear_screen();
    println("FORK BY XTEct-DEV ON GITHUB", 0xFFFFFF);
    println("MADE BY PARGE-DEV ON GITHUB", 0xFFFFFF);
    println(" ", WHITE);
    shell();
}
