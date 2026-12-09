#include <stddef.h>
#include <stdint.h>

extern void smt_quest_draw_details(void);
extern void smt_quest_draw_list(void);
extern int smt_quest_update(void);

extern unsigned char *smt_quest_menu;
extern int smt_champion_story_flag(unsigned);
extern const unsigned char *smt_challenge_quest_row(unsigned);
extern const unsigned char *smt_challenge_quest_state(unsigned);
extern int smt_game_key(unsigned, unsigned);
extern void smt_menu_sound(unsigned);
extern void smt_game_text(unsigned, uint32_t, const char *, float, float, float, float, float);
extern void smt_game_sprite(unsigned, unsigned, unsigned, int, int, unsigned);
extern void smt_draw_quad(unsigned, unsigned, unsigned, unsigned, int, int, unsigned, unsigned, unsigned, unsigned);
extern void smt_game_help(const char *, unsigned);
extern void smt_bottom_bar_set(unsigned, unsigned, unsigned, unsigned);
extern const int16_t *smt_quest_layout_elem(unsigned, unsigned);
extern int smt_quest_scroll_keys(void *, int);
extern int smt_quest_scroll_touch(void *, const void *, void *, int, int, int, uint8_t *, int, int);
extern uint32_t smt_quest_row_status(unsigned, int, int, unsigned, unsigned);
extern void smt_free_buf(void *);
extern void smt_quest_load_details(unsigned, unsigned);

enum { LISTED = 1, ACCEPTED = 2, COMPLETED = 8 };

static const uint8_t champion_quests[] = {
    116, 117, 120, 123, 124, 125, 133, 134, 140,
    146, 150, 154, 157, 184, 185, 187, 195, 218,
};

static unsigned quest_state(unsigned id) {
    return *smt_challenge_quest_state(id);
}

enum {
    QUEST_LIST_MODE = 2,
    QUEST_MODE_OFFSET = 4,
    CHALLENGE_TAB_OFFSET = 0x5c4,
    CHALLENGE_SCROLL_OFFSET = 0x660,
    CHALLENGE_IDS_OFFSET = 0x78a,
    VISIBLE_ROWS = 10,
    QUEST_COUNT = sizeof(champion_quests),
};

typedef struct {
    unsigned active;
    unsigned selection;   // low 16: cursor (0..visible-1), high 16: first visible index
    unsigned x_held;
    unsigned drawing;
} Checklist;
#define CHECKLIST ((volatile Checklist *)0x4effe4)
_Static_assert(offsetof(Checklist, drawing) == 0x0c, "Drawing assembly offset");
_Static_assert(0x4effe4 + sizeof(Checklist) <= 0x4f0000, "Checklist state exceeds writable tail");

// Tracker is only available in Burroughs -> Quests on the Challenge Quest tab (menu[0x5c4] == 0).
static unsigned char *checklist_menu(void) {
    unsigned char *menu = smt_quest_menu;
    if (!menu || *(const uint32_t *)(menu + QUEST_MODE_OFFSET) != QUEST_LIST_MODE ||
        menu[CHALLENGE_TAB_OFFSET] != 0)
        return 0;
    return smt_champion_story_flag(565) ? menu : 0;
}

// Pack font (2 or 3) into low byte of RGBA color (alpha is always 0xff) so all 4 args stay in registers.
__attribute__((noinline, noclone)) static void draw_text(int x, int y, uint32_t fc, const char *s) {
    __asm__("");
    smt_game_text(fc & 7u, (fc & ~0xffu) | 0xffu, s, (float)x, (float)y, 0.f, 0.f, 1.f);
}

__attribute__((noinline, noclone)) static void sync_quest(unsigned char *menu, unsigned id) {
    __asm__("");
    if (!(quest_state(id) & (ACCEPTED | COMPLETED))) {
        smt_game_help("Unaccepted.", 0x000000ffu);
        return;
    }
    void **slot = (void **)(menu + 0x5e0);
    if (*slot) {
        if (!menu[0x5f7]) smt_free_buf(*slot);
        *slot = 0;
    }
    smt_quest_load_details(id, 1);
}

// Symmetric in-place swap of Challenge scroll fields {rows, total, cursor, first, disabled}.
// When init != 0, initializes buf with the tracker's scroll state before swapping.
__attribute__((noinline)) static uint32_t *scroll_swap(
    unsigned char *menu, uint32_t *buf, unsigned init, unsigned packed) {
    uint32_t *sc = (uint32_t *)(menu + CHALLENGE_SCROLL_OFFSET);
    if (init) {
        buf[0] = VISIBLE_ROWS;
        buf[1] = QUEST_COUNT;
        buf[2] = packed & 0xffffu;
        buf[3] = packed >> 16;
        buf[4] = 0;
    }
    static const uint8_t idx[4] = {4, 7, 8, 9};
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t t = sc[idx[i]];
        sc[idx[i]] = buf[i];
        buf[i] = t;
    }
    unsigned char *d = (unsigned char *)sc + 0x62;
    uint32_t td = *d;
    *d = (unsigned char)buf[4];
    buf[4] = td;
    return sc;
}

int smt_champion_quests_update(void) {
    volatile Checklist *cl = CHECKLIST;
    unsigned char *bar = *(unsigned char **)0x43da2c;
    unsigned char *menu = checklist_menu();
    unsigned want = menu ? 4u : 0u;
    if (bar && bar[0x4a8] != want) smt_bottom_bar_set(5, want, want * 10u, 1);
    if (!menu) {
        cl->active = 0;
        return smt_quest_update();
    }

    unsigned active = cl->active;
    if (smt_game_key(10, 1) || (active && smt_game_key(1, 1))) {
        cl->active = active ^ 1;
        cl->selection = 0;
        uint32_t *sc = (uint32_t *)(menu + CHALLENGE_SCROLL_OFFSET);
        uint16_t *ids = (uint16_t *)(menu + CHALLENGE_IDS_OFFSET);
        sync_quest(menu, active ? ids[sc[8] + sc[9]] : champion_quests[0]);
        smt_menu_sound(0x100016du + active);
        return 0;
    }
    if (!active) return smt_quest_update();

    uint32_t sb[5];
    uint32_t *scroll = scroll_swap(menu, sb, 1, cl->selection);
    const int16_t *ti = (const int16_t *)(menu + 0x9f2);
    uint8_t tapped = 0;
    if (!smt_quest_scroll_touch(
            scroll, smt_quest_layout_elem(41, 193), menu + 0x9dc,
            ti[2], ti[0], ti[1], &tapped, 0, 1))
        smt_quest_scroll_keys(scroll, 1);
    unsigned next_packed = (scroll[8] & 0xffffu) | (scroll[9] << 16);
    scroll_swap(menu, sb, 0, 0);
    if (next_packed != cl->selection) {
        cl->selection = next_packed;
        sync_quest(menu, champion_quests[(next_packed & 0xffffu) + (next_packed >> 16)]);
    }
    return 0;
}

// Unscaled atlas slices from quest001.stex rendered via smt_draw_quad (native descriptor path).
__attribute__((used, noinline, noclone)) static void draw_champion_header(void) {
    static const uint8_t champ[9][5] = {
        { 0, 150, 10, 22, 0x09}, {23, 185,  0,  4, 0x09}, {27, 186,  0,  5, 0x09},
        {33, 212, 42,  7, 0x27}, {33, 212, 41,  3, 0x82}, {41, 182,  0,  2, 0x09},
        {44, 205, 40,  7, 0x09}, {52, 185,  0,  6, 0x09}, {60, 206, 10, 37, 0x09},
    };
    for (unsigned i = 0; i < 9; ++i) {
        const uint8_t *s = champ[i];
        unsigned w = s[3], h = s[4] & 15u, dy = s[4] >> 4;
        smt_draw_quad(41, 131, s[1] | ((unsigned)s[2] << 16), w | (h << 16),
                      111 + s[0], 2 + (int)dy, w, h, 111, 2);
    }
}

__attribute__((used)) static uint32_t draw_champion_avail(
    unsigned id, int px, int py, unsigned z, unsigned sel) {
    (void)id; (void)z;
    for (int s = 1; s >= 0; --s)
        draw_text(px + 4 + s, py + 2 + s, s ? 0x00000002u : 0xf4980002u, "Available");
    return sel ? 0xffffffffu : 0x000000ffu;
}

__asm__(".pushsection .text.smt_champion_hooks,\"ax\"\n"
        ".arm\n"
        ".global smt_champion_header_sprite\n"
        ".type smt_champion_header_sprite,%function\n"
        "smt_champion_header_sprite:\n"
        "ldr ip, =0x4efff0\n"
        "ldr ip, [ip]\n"
        "cmp ip, #0\n"
        "beq smt_game_sprite\n"
        "b draw_champion_header\n"
        ".global smt_champion_row_status\n"
        ".type smt_champion_row_status,%function\n"
        "smt_champion_row_status:\n"
        "ldr ip, =0x4efff0\n"
        "ldr ip, [ip]\n"
        "cmp ip, #0\n"
        "beq smt_quest_row_status\n"
        "push {r0, r1, r2, r3, lr}\n"
        "bl smt_challenge_quest_state\n"
        "ldrb ip, [r0]\n"
        "pop {r0, r1, r2, r3, lr}\n"
        "tst ip, #10\n"
        "bne smt_quest_row_status\n"
        "tst ip, #1\n"
        "bne draw_champion_avail\n"
        "ldr r0, [sp]\n"
        "cmp r0, #0\n"
        "mvnne r0, #0\n"
        "moveq r0, #255\n"
        "bx lr\n"
        ".global smt_champion_quest_location\n"
        ".type smt_champion_quest_location,%function\n"
        "smt_champion_quest_location:\n"
        "ldr ip, =0x4efff0\n"
        "ldr ip, [ip]\n"
        "cmp ip, #0\n"
        "adrgt r1, 2f\n"
        "adrgt r2, smt_qmark\n"
        "ldr ip, =smt_quest_format_thumb\n"
        "bx ip\n"
        ".global smt_champion_detail_body\n"
        ".type smt_champion_detail_body,%function\n"
        "smt_champion_detail_body:\n"
        "ldr ip, =0x4efff0\n"
        "ldr ip, [ip]\n"
        "cmp ip, #0\n"
        "bxle lr\n"
        "mov ip, #0\n"
        "str ip, [sp, #152]\n"
        "b smt_quest_after_detail_body\n"
        ".global smt_champion_rank_hook\n"
        ".type smt_champion_rank_hook,%function\n"
        "smt_champion_rank_hook:\n"
        "ldr ip, =0x4eff88\n"
        "ldr ip, [ip]\n"
        "tst ip, #0x80\n"
        "movne r0, #100\n"
        "bxne lr\n"
        "b smt_champion_rank_raw\n"
        ".global smt_qmark\n"
        "smt_qmark: .asciz \"???\"\n"
        "2: .asciz \"%s\"\n"
        ".balign 4\n"
        ".ltorg\n"
        ".popsection\n");

__attribute__((noinline)) static void draw_view(int is_details) {
    void (*native_draw)(void) = is_details ? smt_quest_draw_details : smt_quest_draw_list;
    volatile Checklist *cl = CHECKLIST;
    unsigned char *menu = smt_quest_menu;
    if (!menu || !cl->active) {
        native_draw();
        return;
    }

    unsigned packed = cl->selection;
    unsigned id = champion_quests[(packed & 0xffffu) + (packed >> 16)];
    unsigned state = quest_state(id);
    unsigned unaccepted = !(state & (ACCEPTED | COMPLETED));

    uint16_t *ids = (uint16_t *)(menu + CHALLENGE_IDS_OFFSET);
    uint16_t old_ids[QUEST_COUNT];
    for (unsigned i = 0; i < QUEST_COUNT; ++i) {
        old_ids[i] = ids[i];
        ids[i] = champion_quests[i];
    }

    uint32_t sb[5];
    scroll_swap(menu, sb, 1, packed);
    cl->drawing = unaccepted ? id : (id | 0x80000000u);
    native_draw();
    cl->drawing = 0;
    scroll_swap(menu, sb, 0, 0);
    for (unsigned i = 0; i < QUEST_COUNT; ++i) ids[i] = old_ids[i];

    if (!is_details || !unaccepted) return;

    extern const char smt_qmark[];
    draw_text(242, 24, 0xffffff02u, smt_qmark);
    smt_game_sprite(2, 41, 35, 0, 0, 102);
    draw_text(92, 46, 0x00000003u, smt_qmark);

    static const uint8_t off[7] = {0, 0, 21, 37, 0, 52, 65};
    static const char locs[] =
        "Shinjuku Underground\0"
        "Shinjuku Assoc.\0"
        "Shibuya Assoc.\0"
        "Ginza Assoc.\0"
        "Ueno Assoc.";
    unsigned loc_off = off[smt_challenge_quest_row(id)[0x19c]];
    const char *hint = !loc_off ? "Talk to NPCs in this area."
                     : (state & LISTED) ? "Check the quest board."
                                        : "Clear prior quests first.";
    draw_text(24, 104, 0xc0000003u, locs + loc_off);
    draw_text(24, 130, 0x00000003u, hint);
}

void smt_champion_quests_draw_list(void) { draw_view(0); }
void smt_champion_quests_draw(void) { draw_view(1); }
