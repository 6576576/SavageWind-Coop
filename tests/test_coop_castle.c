// Standalone unit test for runtime/coop/castle.inc (#159):
//  1) castle_sync_blight_dies() repairs Clear_Remains<X>==1 && Die_PGanon<X>==0 so Sanctum BossRoom0
//     skips Blight Ganons already cleared via Shared Progression (and defers while coop_save_busy()).
//  2) castle_arena_boss() and castle_enemy_radius() cover Calamity Ganon, Dark Beast Ganon, and Blights
//     while leaving regular enemies untouched.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOG(...) ((void)0)
#define GUEST_LO 0x100000000ull
#define GUEST_HI 0x800000000ull

typedef struct { uint64_t x[31]; } Cpu;
static struct { uint64_t event_mgr; } g_site;

static bool in_guest(uint64_t a) { return a >= GUEST_LO && a < GUEST_HI; }
static uint64_t LD64(uint64_t a) { (void)a; return 0; }
static uint64_t player_info_ptr(void) { return 0; }
static bool local_in_world(void) { return true; }
static uint64_t fake_now = 10000000000ull;
static uint64_t plat_now_ns(void) { return fake_now; }
static void named_add(const char *n, uint32_t h, uint64_t s) { (void)n; (void)h; (void)s; }
static bool event_start(Cpu *c, uint64_t a, const char *f, const char *e) {
    (void)c; (void)a; (void)f; (void)e;
    return false;
}

static bool fake_save_busy;
static bool coop_save_busy(void) { return fake_save_busy; }

#define FAKE_GDT_MAX 32
static struct { char name[64]; int val; } fake_gdt[FAKE_GDT_MAX];
static int fake_gdt_n, fake_gdt_sets;

static void fake_gdt_reset(void) { fake_gdt_n = 0; fake_gdt_sets = 0; }
static void fake_gdt_put(const char *name, int val) {
    for (int i = 0; i < fake_gdt_n; i++)
        if (!strcmp(fake_gdt[i].name, name)) { fake_gdt[i].val = val; return; }
    assert(fake_gdt_n < FAKE_GDT_MAX);
    snprintf(fake_gdt[fake_gdt_n].name, sizeof fake_gdt[0].name, "%s", name);
    fake_gdt[fake_gdt_n++].val = val;
}
static int gdt_get_bool(const char *name) {
    for (int i = 0; i < fake_gdt_n; i++)
        if (!strcmp(fake_gdt[i].name, name)) return fake_gdt[i].val;
    return 0;
}
static bool gdt_set_bool(Cpu *c, const char *name, bool val) {
    (void)c;
    fake_gdt_sets++;
    fake_gdt_put(name, val ? 1 : 0);
    return true;
}

#include "coop/castle.inc"

int main(void) {
    Cpu cpu = {0};

    // 1. Arena boss classifier & radius
    assert(castle_arena_boss("Enemy_Ganon"));
    assert(castle_arena_boss("Enemy_GanonBeast"));
    assert(castle_arena_boss("Enemy_SiteBoss_Bow_Castle"));
    assert(castle_arena_boss("Enemy_SiteBoss_Spear"));
    assert(castle_arena_boss("Enemy_SiteBoss_Sword"));
    assert(castle_arena_boss("Enemy_SiteBoss_Lsword"));
    assert(!castle_arena_boss("Enemy_Bokoblin_Junior"));
    assert(!castle_arena_boss("Enemy_Lynel_Junior"));
    assert(!castle_arena_boss("Enemy_Guardian_A"));
    assert(!castle_arena_boss(NULL));

    assert(castle_enemy_radius("Enemy_Ganon", 40.0f) == 250.0f);
    assert(castle_enemy_radius("Enemy_GanonBeast", 40.0f) == 700.0f);
    assert(castle_enemy_radius("Enemy_SiteBoss_Bow_Castle", 40.0f) == 250.0f);
    assert(castle_enemy_radius("Enemy_Bokoblin_Junior", 40.0f) == 40.0f);

    // 2. Clear_Remains<X> == 1 with Die_PGanon<X> == 0 (the #159 save state) must repair Die_PGanon<X>,
    //    while leaving uncleared beasts untouched and deferring while coop_save_busy() is true.
    fake_gdt_reset();
    fake_gdt_put("Clear_RemainsWind", 1);
    fake_gdt_put("Die_PGanonWind", 0);
    fake_gdt_put("Clear_RemainsWater", 1);
    fake_gdt_put("Die_PGanonWater", 0);
    fake_gdt_put("Clear_RemainsFire", 1);
    fake_gdt_put("Die_PGanonFire", 1);
    fake_gdt_put("Clear_RemainsElectric", 0);
    fake_gdt_put("Die_PGanonElectric", 0);

    fake_save_busy = true;
    castle_sync_blight_dies(&cpu);
    assert(fake_gdt_sets == 0);
    assert(gdt_get_bool("Die_PGanonWind") == 0);
    assert(gdt_get_bool("Die_PGanonWater") == 0);

    fake_save_busy = false;
    castle_sync_blight_dies(&cpu);
    assert(fake_gdt_sets == 2);
    assert(gdt_get_bool("Die_PGanonWind") == 1);
    assert(gdt_get_bool("Die_PGanonWater") == 1);
    assert(gdt_get_bool("Die_PGanonFire") == 1);
    assert(gdt_get_bool("Die_PGanonElectric") == 0);

    // Idempotent on second call
    castle_sync_blight_dies(&cpu);
    assert(fake_gdt_sets == 2);

    printf("PASS test_coop_castle: Blight Die_PGanon repair, save-busy deferral, and arena boss BATTLE_HOLD\n");
    return 0;
}
