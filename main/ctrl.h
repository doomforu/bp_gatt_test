#pragma once
#include <stdbool.h>

typedef enum {
    CTRL_EVT_PAIR_REQUEST,   // task tlacitka: dlouhy stisk
    CTRL_EVT_PAIR_TIMEOUT,   // pair_timer vyprsel
    CTRL_EVT_PAIRING_DONE,   // GAP: PARING_COMPLETE se status 0
    CTRL_EVT_ADV_UPDATE,     // GAP: sync, odpojeni, neuspesne pripojeni
} ctrl_msg_type_t;

typedef struct {
    ctrl_msg_type_t type;
    int arg;                 // rezerva (napr. conn_handle)
} ctrl_msg_t;

void ctrl_init(void);
bool ctrl_post(ctrl_msg_type_t type);