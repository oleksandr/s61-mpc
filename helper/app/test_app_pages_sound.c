#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/app_pages_sound.h"
#include "s61_assert.h"
#include "screens.h"

typedef struct {
    char slots[SLOT_COUNT][APP_SLOT_TEXT_BYTES_MAX];
    bool seen[SLOT_COUNT];
} test_slot_capture_t;

static test_slot_capture_t g_capture;

static void test_slot_sink(void *ctx, uint16_t slot, const char *text)
{
    s61_assert(ctx != NULL);
    s61_assert(slot < SLOT_COUNT);
    s61_assert(text != NULL);

    test_slot_capture_t *cap = (test_slot_capture_t *)ctx;
    size_t len = strlen(text);
    if (len >= APP_SLOT_TEXT_BYTES_MAX) {
        len = APP_SLOT_TEXT_BYTES_MAX - 1u;
    }
    if (len > 0u) {
        (void)memcpy(cap->slots[slot], text, len);
    }
    cap->slots[slot][len] = '\0';
    cap->seen[slot] = true;
}

static void test_capture_reset(test_slot_capture_t *cap)
{
    s61_assert(cap != NULL);
    (void)memset(cap, 0, sizeof(*cap));
}

static void test_effects_slots_and_bounds(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);

    /* Negative space: out-of-range slot, page, and preset index. */
    s61_assert(app_pages_sound_select_slot(&state, APP_FX_SLOT_COUNT) == APP_SOUND_ERR_RANGE);
    s61_assert(app_pages_sound_set_page(&state, APP_SOUND_PAGE_COUNT) == APP_SOUND_ERR_RANGE);
    s61_assert(
        app_pages_sound_set_fx_slot(&state, 4u, "Delay", true, 0u, 10u) == APP_SOUND_ERR_RANGE);
    s61_assert(
        app_pages_sound_set_fx_slot(&state, 0u, "Delay", true, 10u, 10u) == APP_SOUND_ERR_RANGE);
    s61_assert(
        app_pages_sound_set_fx_presets(&state, 4u, "A", "B", "C") == APP_SOUND_ERR_RANGE);

    /* Positive space: populate slot 1 and select it. */
    s61_assert(app_pages_sound_select_slot(&state, 1u) == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_fx_slot(&state, 1u, "AIR Reverb", true, 2u, 12u) == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_fx_presets(&state, 1u, "Small Hall", "Large Hall", "Cathedral")
        == APP_SOUND_OK);
    app_pages_sound_set_bypass_all(&state, true);

    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);

    s61_assert(strcmp(g_capture.slots[S_PAGE], "effects") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_NAME + 0u], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_NAME + 1u], "AIR Reverb") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_PRESET + 3u], "Small Hall") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_PRESET + 4u], "Large Hall") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_PRESET + 5u], "Cathedral") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_NUMBER + 1u], "3") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_COUNT + 1u], "12") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_ON + 1u], "1") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_SLOT], "1") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_ALL], "0") == 0);
}

/* docs/controls.md, "Effects": knobs 1/3/5/7 show each slot's preset, knobs 2/4/6/8 its
 * on/off state. Only the bypass knobs are wired to FX_BYPASS; see app_pages_sound_fx_knob_turn's
 * comment for why preset knobs stay a no-op. */
static void test_fx_knob_turn_bypass_and_no_op(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);
    s61_assert(
        app_pages_sound_set_fx_slot(&state, 0u, "AIR Reverb", true, 0u, 0u) == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_fx_slot(&state, 3u, "Delay", false, 0u, 0u) == APP_SOUND_OK);

    uint8_t op = 0xFFu;
    uint8_t arg_a = 0xFFu;
    uint8_t arg_b = 0xFFu;

    /* Zero delta and out-of-range knobs are no-ops. */
    s61_assert(!app_pages_sound_fx_knob_turn(&state, 1u, 0, &op, &arg_a, &arg_b));
    s61_assert(!app_pages_sound_fx_knob_turn(&state, APP_SOUND_KNOB_COUNT, 1, &op, &arg_a, &arg_b));

    /* Knob 1 (index 0, slot 0's preset) is a no-op: nothing picks a different preset yet. */
    s61_assert(!app_pages_sound_fx_knob_turn(&state, 0u, 1, &op, &arg_a, &arg_b));

    /* Knob 2 (index 1, slot 0's bypass) flips an enabled slot off. */
    s61_assert(app_pages_sound_fx_knob_turn(&state, 1u, 1, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_FX_BYPASS);
    s61_assert(arg_a == 0u);
    s61_assert(arg_b == 0u);

    /* Knob 8 (index 7, slot 3's bypass) flips a disabled slot on; direction of delta does
     * not matter, only that the knob moved. */
    s61_assert(app_pages_sound_fx_knob_turn(&state, 7u, -1, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_FX_BYPASS);
    s61_assert(arg_a == 3u);
    s61_assert(arg_b == 1u);
}

static void test_browser_list_empty_and_scrolling(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);
    s61_assert(app_pages_sound_set_page(&state, APP_SOUND_PAGE_LIST) == APP_SOUND_OK);

    /* Negative space: empty list operations and invalid indices. */
    s61_assert(app_pages_sound_scroll_list(&state, 1) == APP_SOUND_ERR_EMPTY);
    s61_assert(app_pages_sound_switch_side(&state, APP_LIST_SIDE_RIGHT) == APP_SOUND_ERR_EMPTY);
    s61_assert(app_pages_sound_switch_side(&state, APP_LIST_SIDE_COUNT) == APP_SOUND_ERR_RANGE);
    s61_assert(app_pages_sound_set_list_kind(&state, APP_LIST_KIND_COUNT) == APP_SOUND_ERR_RANGE);
    s61_assert(app_pages_sound_set_list_tab(&state, APP_LIST_TAB_COUNT) == APP_SOUND_ERR_RANGE);

    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "fxlist") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_ROW], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_BAR], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_PICK], "-1") == 0);

    /* Populate left (7 rows of 28 total) and right (3 rows). */
    const char *left_items[APP_LIST_LEFT_ROWS] = {
        "/Reverb", "AIR Delay", "AIR Flanger", "AIR Chorus",
        "AIR Phaser", "AIR Filter", "AIR Limiter"
    };
    const char *right_items[3] = {"Warm", "Bright", "Dark"};

    s61_assert(app_pages_sound_set_list_kind(&state, APP_LIST_KIND_PLUGINS) == APP_SOUND_OK);
    s61_assert(app_pages_sound_set_list_tab(&state, 3u) == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_list_rows(&state, APP_LIST_SIDE_LEFT, left_items, 8u, 28u, 0u)
        == APP_SOUND_ERR_RANGE);
    s61_assert(
        app_pages_sound_set_list_rows(
            &state, APP_LIST_SIDE_LEFT, left_items, APP_LIST_LEFT_ROWS, 28u, 10u)
        == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_list_rows(&state, APP_LIST_SIDE_RIGHT, right_items, 3u, 3u, 0u)
        == APP_SOUND_OK);

    /* Bounds clamping on left side. */
    s61_assert(app_pages_sound_scroll_list(&state, -5) == APP_SOUND_OK);
    s61_assert(state.list.left_cursor_row == 0u);
    s61_assert(app_pages_sound_scroll_list(&state, 20) == APP_SOUND_OK);
    s61_assert(state.list.left_cursor_row == APP_LIST_LEFT_ROWS - 1u);

    /* Switch to right side and clamp. */
    s61_assert(app_pages_sound_switch_side(&state, APP_LIST_SIDE_RIGHT) == APP_SOUND_OK);
    s61_assert(app_pages_sound_scroll_list(&state, 10) == APP_SOUND_OK);
    s61_assert(state.list.right_cursor_row == 2u);
    s61_assert(app_pages_sound_scroll_list(&state, -1) == APP_SOUND_OK);
    s61_assert(state.list.right_cursor_row == 1u);

    /* Verify scrollbar bounds and rendered slots. */
    s61_assert(state.list.scrollbar_height_px >= APP_LIST_SCROLLBAR_MIN_PX);
    s61_assert(
        (uint16_t)state.list.scrollbar_top_px + (uint16_t)state.list.scrollbar_height_px
        <= APP_LIST_SCROLLBAR_PX_MAX);

    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "plugins") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_GROUP], "3") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_SIDE], "1") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_ROW], "6") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_PICK], "1") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_LIST + 0u], "/Reverb") == 0);
    s61_assert(strcmp(g_capture.slots[S_FX_ITEM + 1u], "Bright") == 0);
    s61_assert(g_capture.slots[S_FX_BAR][0] != '\0');
}

static void test_sound_knobs_and_focus(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);
    s61_assert(app_pages_sound_set_page(&state, APP_SOUND_PAGE_SOUND) == APP_SOUND_OK);

    /* Negative space: invalid knob index, bar > 1000, invalid focus. */
    s61_assert(
        app_pages_sound_set_knob(&state, APP_SOUND_KNOB_COUNT, "Cut", "50%", 500u, false)
        == APP_SOUND_ERR_RANGE);
    s61_assert(
        app_pages_sound_set_knob(&state, 0u, "Cut", "101%", 1001u, false)
        == APP_SOUND_ERR_RANGE);
    s61_assert(
        app_pages_sound_set_knob_focus(&state, APP_SOUND_KNOB_COUNT) == APP_SOUND_ERR_RANGE);

    /* Positive space: unipolar + bipolar knobs and focus. */
    s61_assert(
        app_pages_sound_set_knob(&state, 0u, "Cutoff", "1.2 kHz", 640u, false) == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_knob(&state, 1u, "Pan", "R12", 750u, true) == APP_SOUND_OK);
    s61_assert(app_pages_sound_set_knob_focus(&state, 1u) == APP_SOUND_OK);

    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);

    s61_assert(strcmp(g_capture.slots[S_PAGE], "sound") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_NAME + 0u], "Cutoff") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_VALUE + 0u], "1.2 kHz") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_BAR + 0u], "640") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_BAR + 1u], "b750") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_NAME + 2u], "") == 0);
    s61_assert(strcmp(g_capture.slots[S_FOCUS], "1") == 0);

    /* Clear focus. */
    s61_assert(app_pages_sound_set_knob_focus(&state, APP_SOUND_FOCUS_NONE) == APP_SOUND_OK);
    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_FOCUS], "") == 0);
}

static void test_projects_selector_and_encoder(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);

    /* Open Project Selector immediately shows seeded "Empty project". */
    app_pages_sound_open_projects(&state);
    s61_assert(state.active_page == APP_SOUND_PAGE_LIST);
    s61_assert(state.list.kind == APP_SOUND_LIST_PROJECTS);
    s61_assert(state.list.left_row_count == 1u);
    s61_assert(strcmp(state.list.left_rows[0], "Empty project") == 0);

    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_NAME], "Project") == 0);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Open") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Empty project") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "0") == 0);
    s61_assert(strcmp(g_capture.slots[S_BUTTON], "OPEN") == 0);

    /* Push on row 0 -> op=1 (Empty Project). */
    uint8_t op = 0u;
    uint8_t arg_a = 0u;
    uint8_t arg_b = 0u;
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_EMPTY_PROJECT);
    s61_assert(arg_a == 0u);
    s61_assert(arg_b == 0u);

    /* Populate recent projects, scroll to row 1, push -> op=2 (Open Project). */
    const char *projects[3] = {"Empty project", "LoFi Beat", "Synthwave"};
    s61_assert(
        app_pages_sound_set_list_rows(&state, APP_LIST_SIDE_LEFT, projects, 3u, 3u, 0u)
        == APP_SOUND_OK);
    s61_assert(app_pages_sound_encoder_turn(&state, 1) == APP_SOUND_OK);
    s61_assert(state.list.left_cursor_row == 1u);
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_OPEN_PROJECT);
    s61_assert(arg_a == 1u);
    s61_assert(arg_b == 1u);

    /* Re-opening projects while already open preserves cursor and rows. */
    app_pages_sound_open_projects(&state);
    s61_assert(state.list.left_cursor_row == 1u);
    s61_assert(strcmp(state.list.left_rows[1], "LoFi Beat") == 0);

    /* Non-project list push emits op=3 (Select Item). */
    const char *plugs[2] = {"Jura", "Hype"};
    s61_assert(app_pages_sound_set_list_kind(&state, APP_LIST_KIND_PLUGINS) == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_list_rows(&state, APP_LIST_SIDE_LEFT, plugs, 2u, 2u, 0u)
        == APP_SOUND_OK);
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_SELECT_ITEM);
    s61_assert(arg_a == APP_LIST_KIND_PLUGINS);
    s61_assert(arg_b == 1u);

    /* Effects page encoder turn and push. */
    s61_assert(app_pages_sound_set_page(&state, APP_SOUND_PAGE_EFFECTS) == APP_SOUND_OK);
    s61_assert(app_pages_sound_encoder_turn(&state, 2) == APP_SOUND_OK);
    s61_assert(state.selected_slot_index == 2u);
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_SELECT_ITEM);
    s61_assert(arg_a == 2u);
}

static void test_projects_catalog_scrolling_stays_on_screen(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);
    app_pages_sound_open_projects(&state);

    char catalog[20][APP_SOUND_TEXT_BYTES_MAX];
    (void)snprintf(catalog[0], APP_SOUND_TEXT_BYTES_MAX, "Empty project");
    for (uint8_t i = 1u; i < 20u; i++) {
        (void)snprintf(catalog[i], APP_SOUND_TEXT_BYTES_MAX, "Proj %u", (unsigned)i);
    }
    app_pages_sound_set_projects(
        &state,
        (const char (*)[APP_SOUND_TEXT_BYTES_MAX])catalog,
        20u);

    /* 20 catalog rows plus the trailing "Look on the drives" row: 21 reachable positions. */
    for (uint8_t step = 0u; step < 25u; step++) {
        s61_assert(state.list.left_cursor_row < APP_PROJECT_VISIBLE_ROWS);
        test_capture_reset(&g_capture);
        app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
        if (step < 20u) {
            s61_assert(strcmp(g_capture.slots[S_POPUP], catalog[step]) == 0);
        } else {
            s61_assert(strcmp(g_capture.slots[S_POPUP], "Look on the drives") == 0);
        }
        s61_assert(app_pages_sound_encoder_turn(&state, 1) == APP_SOUND_OK);
    }
    s61_assert(state.list.scroll_offset == (uint16_t)(21u - APP_PROJECT_VISIBLE_ROWS));
    s61_assert(state.list.left_cursor_row == (uint8_t)(APP_PROJECT_VISIBLE_ROWS - 1u));

    /* Pushing "Look on the drives" enters Browse locally: no RPC, folder 0 requested. */
    uint8_t op = 0u, arg_a = 0u, arg_b = 0u;
    s61_assert(!app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(state.project_view == APP_PROJECT_VIEW_BROWSE);
    s61_assert(state.browse_folder_number == 0u);
    s61_assert(state.browse_depth == 0u);

    /* Tilt left (project_back) leaves Browse for MAIN, back at the top of the list. */
    s61_assert(app_pages_sound_project_back(&state));
    s61_assert(state.project_view == APP_PROJECT_VIEW_MAIN);
    s61_assert(state.list.scroll_offset == 0u);
    s61_assert(state.list.left_cursor_row == 0u);
}

static void test_project_subviews_and_back_navigation(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);
    app_pages_sound_open_projects(&state);

    /* RPC op constants parity. */
    s61_assert(APP_SOUND_RPC_OP_SAVE_VERSION == 4u);
    s61_assert(APP_SOUND_RPC_OP_BROWSE_DRIVES == 5u);
    s61_assert(APP_SOUND_RPC_OP_FX_BYPASS == 6u);
    s61_assert(APP_SOUND_RPC_OP_FX_PRESET == 7u);

    /* Already in MAIN -> back returns false. */
    s61_assert(!app_pages_sound_project_back(&state));
    s61_assert(
        app_pages_sound_set_project_view(&state, APP_PROJECT_VIEW_COUNT)
        == APP_SOUND_ERR_RANGE);

    /* Demos sub-view. */
    const char demos[2][APP_SOUND_TEXT_BYTES_MAX] = {"Demo Beats", "Demo Keys"};
    app_pages_sound_set_project_demos(&state, demos, 2u);
    s61_assert(
        app_pages_sound_set_project_view(&state, APP_PROJECT_VIEW_DEMOS) == APP_SOUND_OK);
    s61_assert(app_pages_sound_encoder_turn(&state, 1) == APP_SOUND_OK);
    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "tools") == 0);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Demos") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Demo Keys") == 0);
    s61_assert(strcmp(g_capture.slots[S_POPUP], "Demo Keys") == 0);

    uint8_t op = 0u, arg_a = 0u, arg_b = 0u;
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_OPEN_PROJECT);
    s61_assert(arg_a == 1u);

    /* Back from DEMOS -> MAIN. */
    s61_assert(app_pages_sound_project_back(&state));
    s61_assert(state.project_view == APP_PROJECT_VIEW_MAIN);

    /* Templates sub-view. */
    const char templates[1][APP_SOUND_TEXT_BYTES_MAX] = {"8-Track Starter"};
    app_pages_sound_set_project_templates(&state, templates, 1u);
    s61_assert(
        app_pages_sound_set_project_view(&state, APP_PROJECT_VIEW_TEMPLATES) == APP_SOUND_OK);
    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Templates") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "8-Track Starter") == 0);
    s61_assert(app_pages_sound_project_back(&state));

    /* Confirm New: row 0 is safe default "Keep this project" (returns to MAIN),
     * row 1 is "Save new version first..." (SAVE_VERSION), row 2 is "New project" (EMPTY). */
    s61_assert(
        app_pages_sound_set_project_view(&state, APP_PROJECT_VIEW_CONFIRM_NEW)
        == APP_SOUND_OK);
    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "New project?") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Keep this project") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Save new version first...") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 2u], "New project") == 0);
    s61_assert(strcmp(g_capture.slots[S_BUTTON], "BACK") == 0);
    s61_assert(!app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(state.project_view == APP_PROJECT_VIEW_MAIN);

    s61_assert(
        app_pages_sound_set_project_view(&state, APP_PROJECT_VIEW_CONFIRM_NEW)
        == APP_SOUND_OK);
    s61_assert(app_pages_sound_encoder_turn(&state, 1) == APP_SOUND_OK);
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_SAVE_VERSION);

    s61_assert(app_pages_sound_encoder_turn(&state, 1) == APP_SOUND_OK);
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_EMPTY_PROJECT);

    /* Memory warn sub-view: row 0 is safe default "Go back", row 1 is "Open it anyway". */
    s61_assert(
        app_pages_sound_set_project_view(&state, APP_PROJECT_VIEW_MEMORY_WARN)
        == APP_SOUND_OK);
    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Low Memory") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Go back") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Open it anyway") == 0);
    s61_assert(strcmp(g_capture.slots[S_BUTTON], "BACK") == 0);
    s61_assert(!app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(state.project_view == APP_PROJECT_VIEW_MAIN);

    s61_assert(
        app_pages_sound_set_project_view(&state, APP_PROJECT_VIEW_MEMORY_WARN)
        == APP_SOUND_OK);
    s61_assert(app_pages_sound_encoder_turn(&state, 1) == APP_SOUND_OK);
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_OPEN_PROJECT);
}

// docs/controls.md, "Projects": "Look on the drives" at the end of the power-on list, and the
// dual R/L/P/C navigation of the folder it opens into.
static void test_browse_drives_navigation(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);
    app_pages_sound_open_projects(&state);

    /* MAIN, catalog of 1 ("Empty project"): "Look on the drives" is row 1. */
    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Empty project") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "Look on the drives") == 0);

    /* Push it: enters Browse locally (no RPC), requesting folder 0 (the drives). */
    uint8_t op = 0u, arg_a = 0u, arg_b = 0u;
    s61_assert(app_pages_sound_encoder_turn(&state, 1) == APP_SOUND_OK);
    s61_assert(!app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(state.project_view == APP_PROJECT_VIEW_BROWSE);
    s61_assert(state.browse_folder_number == 0u);
    s61_assert(state.browse_depth == 0u);
    s61_assert(state.browse_entry_count == 0u);

    /* A FOLDER_THERE answer for folder 0: one sub-folder, one project file. */
    char names[2][APP_SOUND_TEXT_BYTES_MAX];
    (void)snprintf(names[0], APP_SOUND_TEXT_BYTES_MAX, "Samples");
    (void)snprintf(names[1], APP_SOUND_TEXT_BYTES_MAX, "My Song");
    bool is_folder[2] = {true, false};
    uint8_t folder_numbers[2] = {7u, 0u};
    app_pages_sound_set_browse_entries(&state, names, is_folder, folder_numbers, 2u);
    s61_assert(state.browse_entry_count == 2u);

    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Drives") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "Samples") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "My Song") == 0);

    /* Descend (push on the folder row): no RPC, folder number becomes 7, entries go stale. */
    s61_assert(!app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(state.project_view == APP_PROJECT_VIEW_BROWSE);
    s61_assert(state.browse_depth == 1u);
    s61_assert(state.browse_stack[0] == 0u);
    s61_assert(state.browse_folder_number == 7u);
    s61_assert(state.browse_entry_count == 0u);

    /* A FOLDER_THERE answer for folder 7: one project file. Pick (push) resolves to
     * OPEN_PROJECT, arg_a past the real projects.lua rows (project_catalog_count + row). */
    char sub_names[1][APP_SOUND_TEXT_BYTES_MAX];
    (void)snprintf(sub_names[0], APP_SOUND_TEXT_BYTES_MAX, "Sub Song");
    bool sub_is_folder[1] = {false};
    uint8_t sub_folder_numbers[1] = {0u};
    app_pages_sound_set_browse_entries(&state, sub_names, sub_is_folder, sub_folder_numbers, 1u);
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_OPEN_PROJECT);
    s61_assert(arg_a == (uint8_t)(state.project_catalog_count + 0u));

    /* Ascend (tilt left / project_back) once returns to folder 0, again exits to MAIN. */
    s61_assert(app_pages_sound_project_back(&state));
    s61_assert(state.project_view == APP_PROJECT_VIEW_BROWSE);
    s61_assert(state.browse_depth == 0u);
    s61_assert(state.browse_folder_number == 0u);
    s61_assert(app_pages_sound_project_back(&state));
    s61_assert(state.project_view == APP_PROJECT_VIEW_MAIN);

    /* A PROJECT_LARGE answer (helper/instruments.c check_project) surfaces MEMORY_WARN,
     * remembering the OPEN_PROJECT arg_a to use if the user picks "Open it anyway". */
    app_pages_sound_open_memory_warn(&state, 9u);
    s61_assert(state.project_view == APP_PROJECT_VIEW_MEMORY_WARN);
    s61_assert(app_pages_sound_encoder_turn(&state, 1) == APP_SOUND_OK);
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_OPEN_PROJECT);
    s61_assert(arg_a == 9u);
}

static void test_settings_page_tabs_and_knobs(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);
    s61_assert(app_pages_sound_set_page(&state, APP_SOUND_PAGE_SETTINGS) == APP_SOUND_OK);

    const char *tabs[APP_SETTINGS_PAGE_COUNT] = {
        "MAIN", "OSC", "FILTER", "AMP", "LFO", "FX", "MOD"
    };
    s61_assert(
        app_pages_sound_set_settings_tabs(&state, tabs, 8u, 0u) == APP_SOUND_ERR_RANGE);
    s61_assert(
        app_pages_sound_set_settings_tabs(&state, tabs, APP_SETTINGS_PAGE_COUNT, 7u)
        == APP_SOUND_ERR_RANGE);
    s61_assert(
        app_pages_sound_set_settings_tabs(&state, tabs, APP_SETTINGS_PAGE_COUNT, 2u)
        == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_settings_page(&state, 7u) == APP_SOUND_ERR_RANGE);
    s61_assert(
        app_pages_sound_set_settings_page(&state, 6u) == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_settings_header(&state, "Plugin", "Jura", "Turn knob to adjust")
        == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_settings_knob(&state, 0u, "Cutoff", "4.2 kHz", 700u, false)
        == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_settings_knob(&state, 1u, "Reso", "30%", 300u, true)
        == APP_SOUND_OK);

    s61_assert(app_pages_sound_encoder_turn(&state, 3) == APP_SOUND_OK);
    s61_assert(state.settings.encoder_knob == 3u);

    uint8_t op = 0u, arg_a = 0u, arg_b = 0u;
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_SELECT_ITEM);
    s61_assert(arg_a == 6u);
    s61_assert(arg_b == 3u);

    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "settings") == 0);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Plugin") == 0);
    s61_assert(strcmp(g_capture.slots[S_POPUP], "Jura") == 0);
    s61_assert(strcmp(g_capture.slots[S_TAB], "6") == 0);
    s61_assert(strcmp(g_capture.slots[S_PAD], "3") == 0);
    s61_assert(strcmp(g_capture.slots[S_FOCUS], "3") == 0);
    s61_assert(strcmp(g_capture.slots[S_BUTTON + 0u], "MAIN") == 0);
    s61_assert(strcmp(g_capture.slots[S_BUTTON + 6u], "MOD") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_NAME + 0u], "Cutoff") == 0);
    s61_assert(strcmp(g_capture.slots[S_KNOB_BAR + 1u], "b300") == 0);
}

static void test_matrix_page_rows_fields_and_back(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);
    s61_assert(app_pages_sound_set_page(&state, APP_SOUND_PAGE_MATRIX) == APP_SOUND_OK);

    /* Empty matrix turn returns empty; push returns false. */
    s61_assert(app_pages_sound_encoder_turn(&state, 1) == APP_SOUND_ERR_EMPTY);
    s61_assert(
        app_pages_sound_set_matrix_row(&state, APP_MATRIX_VISIBLE_ROWS, 1u, "+50%", "LFO1", "Cut")
        == APP_SOUND_ERR_RANGE);
    s61_assert(
        app_pages_sound_set_matrix_field(&state, APP_MATRIX_FIELD_COUNT, "X", "Y")
        == APP_SOUND_ERR_RANGE);

    s61_assert(
        app_pages_sound_set_matrix_header(&state, "MOD MATRIX", "Pad A01", 0u, 8u)
        == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_matrix_row(&state, 0u, 1u, "+40%", "LFO 1", "Filter Cut")
        == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_matrix_row(&state, 1u, 2u, "-20%", "Vel", "Pitch")
        == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_matrix_field(&state, 0u, "SOURCE", "LFO 1") == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_matrix_field(&state, 5u, "POINT", "1 / 8") == APP_SOUND_OK);

    s61_assert(app_pages_sound_encoder_turn(&state, 1) == APP_SOUND_OK);
    s61_assert(state.matrix.cursor_row == 1u);

    /* Push enters fields, turn selects field 5, push emits RPC, back exits fields. */
    uint8_t op = 0u, arg_a = 0u, arg_b = 0u;
    s61_assert(!app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(state.matrix.in_fields);
    s61_assert(app_pages_sound_encoder_turn(&state, 10) == APP_SOUND_OK);
    s61_assert(state.matrix.field_index == APP_MATRIX_FIELD_COUNT - 1u);
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_SELECT_ITEM);
    s61_assert(arg_a == 1u);
    s61_assert(arg_b == 5u);

    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "matrix") == 0);
    s61_assert(strcmp(g_capture.slots[S_SHAPE], "points 0 8") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "1|+40%|LFO 1|Filter Cut") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "1") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION + 0u], "SOURCE") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION_VALUE + 0u], "LFO 1") == 0);
    s61_assert(strcmp(g_capture.slots[S_HINT], "1 / 8") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION_ROW], "5") == 0);

    s61_assert(app_pages_sound_matrix_back(&state));
    s61_assert(!state.matrix.in_fields);
    s61_assert(!app_pages_sound_matrix_back(&state));
}

static void test_matrix_page_choosing_source(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);
    s61_assert(app_pages_sound_set_page(&state, APP_SOUND_PAGE_MATRIX) == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_matrix_row(&state, 0u, 1u, "+40%", "LFO 1", "Filter Cut")
        == APP_SOUND_OK);

    /* Push on the point enters its fields; push again on field 0 asks to open its chooser. */
    uint8_t op = 0u, arg_a = 0u, arg_b = 0u;
    s61_assert(!app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_SELECT_ITEM && arg_a == 0u && arg_b == 0u);
    s61_assert(!state.matrix.choosing);

    /* The caller opens the chooser, lists sources, and marks the one already in use. */
    s61_assert(app_pages_sound_set_matrix_choosing(&state, true) == APP_SOUND_OK);
    s61_assert(state.matrix.in_fields && state.matrix.choosing);
    s61_assert(
        app_pages_sound_set_matrix_choice_row(&state, APP_MATRIX_VISIBLE_ROWS, "X")
        == APP_SOUND_ERR_RANGE);
    s61_assert(app_pages_sound_set_matrix_choice_row(&state, 0u, "LFO 1") == APP_SOUND_OK);
    s61_assert(app_pages_sound_set_matrix_choice_row(&state, 1u, "LFO 2") == APP_SOUND_OK);
    s61_assert(app_pages_sound_set_matrix_choice_row(&state, 2u, "Velocity") == APP_SOUND_OK);
    s61_assert(app_pages_sound_set_matrix_active_row(&state, 0u) == APP_SOUND_OK);
    s61_assert(
        app_pages_sound_set_matrix_active_row(&state, APP_MATRIX_VISIBLE_ROWS)
        == APP_SOUND_ERR_RANGE);

    /* Turn moves the chooser's rows, not the point's fields, while it is open. */
    s61_assert(app_pages_sound_encoder_turn(&state, 1) == APP_SOUND_OK);
    s61_assert(state.matrix.cursor_row == 1u);
    s61_assert(state.matrix.field_index == 0u);

    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_SHAPE], "choose 0 0") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "LFO 1") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "LFO 2") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_NOW], "0") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "1") == 0);

    /* Push picks the marked source and closes the chooser back into the point's fields. */
    s61_assert(app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(op == APP_SOUND_RPC_OP_SELECT_ITEM && arg_a == 1u && arg_b == 0u);
    s61_assert(!state.matrix.choosing && state.matrix.in_fields);
}

static void test_letters_page_editing_and_bounds(void)
{
    app_pages_sound_t state;
    app_pages_sound_init(&state);
    app_pages_sound_letters_open(&state, "Rename Track", "Bass");

    s61_assert(state.active_page == APP_SOUND_PAGE_LETTERS);
    s61_assert(strcmp(state.letters.text, "Bass") == 0);

    /* Right adds space, push adds 'C' (turn +2 on row 0 A-Z). */
    s61_assert(app_pages_sound_letters_space(&state));
    s61_assert(app_pages_sound_encoder_turn(&state, 2) == APP_SOUND_OK);
    uint8_t op = 0u, arg_a = 0u, arg_b = 0u;
    s61_assert(!app_pages_sound_encoder_push(&state, &op, &arg_a, &arg_b));
    s61_assert(strcmp(state.letters.text, "Bass C") == 0);

    /* Encoder turn wraps continuously across row 0 -> row 1 -> row 2 and back. */
    s61_assert(app_pages_sound_encoder_turn(&state, 24) == APP_SOUND_OK);
    s61_assert(state.letters.row_index == 1u && state.letters.col_index == 0u);
    s61_assert(app_pages_sound_encoder_turn(&state, 26) == APP_SOUND_OK);
    s61_assert(state.letters.row_index == 2u && state.letters.col_index == 0u);
    s61_assert(app_pages_sound_encoder_turn(&state, -1) == APP_SOUND_OK);
    s61_assert(state.letters.row_index == 1u && state.letters.col_index == 25u);

    /* Move to row 2 (length 23) clamps col_index from 25 -> 22 (' '). */
    s61_assert(app_pages_sound_letters_move_row(&state, 1) == APP_SOUND_OK);
    s61_assert(state.letters.row_index == 2u && state.letters.col_index == 22u);
    s61_assert(app_pages_sound_encoder_turn(&state, -13) == APP_SOUND_OK);
    s61_assert(state.letters.row_index == 2u && state.letters.col_index == 9u);
    s61_assert(app_pages_sound_letters_append_selected(&state));
    s61_assert(strcmp(state.letters.text, "Bass C9") == 0);

    /* Left deletes last char. */
    s61_assert(app_pages_sound_letters_backspace(&state));
    s61_assert(strcmp(state.letters.text, "Bass C") == 0);

    test_capture_reset(&g_capture);
    app_pages_sound_render_slots(&state, test_slot_sink, &g_capture);
    s61_assert(strcmp(g_capture.slots[S_PAGE], "letters") == 0);
    s61_assert(strcmp(g_capture.slots[S_TITLE], "Rename Track") == 0);
    s61_assert(strcmp(g_capture.slots[S_POPUP], "6 of 16 letters") == 0);
    s61_assert(strcmp(g_capture.slots[S_OPTION], "Bass C") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 0u], "ABCDEFGHIJKLMNOPQRSTUVWXYZ") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 1u], "abcdefghijklmnopqrstuvwxyz") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE + 2u], "0123456789-&+#/.,()'!? ") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_NOW], "2") == 0);
    s61_assert(strcmp(g_capture.slots[S_CHOICE_PICK], "9") == 0);
    s61_assert(strcmp(g_capture.slots[S_BUTTON + 0u], "CLEAR") == 0);
    s61_assert(strcmp(g_capture.slots[S_BUTTON + 6u], "CANCEL") == 0);
    s61_assert(strcmp(g_capture.slots[S_BUTTON + 7u], "DONE") == 0);

    /* Max length clamping at 16u (upstream lettersMost). */
    while (app_pages_sound_letters_append_selected(&state)) {
    }
    s61_assert(state.letters.text_len == 16u);
    s61_assert(!app_pages_sound_letters_space(&state));

    /* F1 CLEAR empties the text in one step; clearing an empty text does nothing. */
    s61_assert(app_pages_sound_letters_clear(&state));
    s61_assert(state.letters.text_len == 0u);
    s61_assert(strcmp(state.letters.text, "") == 0);
    s61_assert(!app_pages_sound_letters_clear(&state));
}

int main(void)
{
    test_effects_slots_and_bounds();
    test_fx_knob_turn_bypass_and_no_op();
    test_browser_list_empty_and_scrolling();
    test_sound_knobs_and_focus();
    test_projects_selector_and_encoder();
    test_projects_catalog_scrolling_stays_on_screen();
    test_project_subviews_and_back_navigation();
    test_browse_drives_navigation();
    test_settings_page_tabs_and_knobs();
    test_matrix_page_rows_fields_and_back();
    test_matrix_page_choosing_source();
    test_letters_page_editing_and_bounds();
    (void)printf("test_app_pages_sound: all tests passed\n");
    return 0;
}
