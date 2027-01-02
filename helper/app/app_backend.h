#ifndef S61_APP_BACKEND_H
#define S61_APP_BACKEND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/app_pages_sound.h"

enum {
    APP_BACKEND_CMD_BIAS = 64,
    APP_BACKEND_ARG_MIN = -32,
    APP_BACKEND_ARG_MAX = 63,
    APP_BACKEND_EFFECTS_SLOT_MAX = 3u,
    APP_BACKEND_INSTRUMENT_KIND_MAX = 3u,
    APP_BACKEND_CMD_BYTES_MAX = 3u,
    APP_BACKEND_DRAIN_BUDGET_MAX = 64u,
    APP_BACKEND_PENDING_MAX = 64u,
    APP_BACKEND_PROJECTS_MAX = 64u,
    APP_BACKEND_PROJECTS_FILE_BYTES_MAX = 32768u
};

typedef struct {
    void (*send_effects_cmd)(void *ctx, const uint8_t *bytes, uint16_t len);
    int (*poll_answer)(void *ctx);
    void (*log_event)(void *ctx, const char *msg);
} app_backend_ops_t;

typedef struct {
    const app_backend_ops_t *ops;
    void *ops_ctx;
    bool projects_requested;
    bool projects_ready;
    bool active_list_open;
    /* "Look on the drives" (docs/controls.md, "Projects"): helper/instruments.c's 'S'/'s'
     * answers, drained the same way as projects_ready above. folder_ready/folder_failed answer
     * 'S' (tell_folder); project_large answers 's' (check_project, FOLDER_THERE there too means
     * ready, so it also sets folder_ready). */
    bool folder_ready;
    bool folder_failed;
    bool project_large;
    int last_answer;
    uint32_t answers_drained_count;
    uint32_t commands_sent_count;
    uint32_t commands_dropped_count;
    uint32_t pending_commands_count;
} app_backend_t;

void app_backend_init(app_backend_t *be, const app_backend_ops_t *ops, void *ctx);
void app_backend_reset_projects_session(app_backend_t *be);
bool app_backend_request_projects(app_backend_t *be);
bool app_backend_request_effects_slot(app_backend_t *be, uint8_t slot_index);
bool app_backend_request_instruments(app_backend_t *be, uint8_t kind);
bool app_backend_request_folder(app_backend_t *be, uint8_t number);
bool app_backend_nav(app_backend_t *be, uint8_t cmd_char, int8_t delta);
uint32_t app_backend_drain_answers(app_backend_t *be, uint32_t budget_max);
uint8_t app_backend_parse_projects_lua(
    const uint8_t *bytes,
    size_t bytes_len,
    char names_out[][APP_SOUND_TEXT_BYTES_MAX],
    uint8_t names_cap);
uint8_t app_backend_load_projects_file(
    const char *path,
    char names_out[][APP_SOUND_TEXT_BYTES_MAX],
    uint8_t names_cap);
uint8_t app_backend_parse_folder_lua(
    const uint8_t *bytes,
    size_t bytes_len,
    char names_out[][APP_SOUND_TEXT_BYTES_MAX],
    bool is_folder_out[],
    uint8_t folder_number_out[],
    uint8_t entries_cap);
uint8_t app_backend_load_folder_file(
    const char *path,
    char names_out[][APP_SOUND_TEXT_BYTES_MAX],
    bool is_folder_out[],
    uint8_t folder_number_out[],
    uint8_t entries_cap);

#endif /* S61_APP_BACKEND_H */
