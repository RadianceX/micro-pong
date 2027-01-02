/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief The whole game from one player's point of view: menu, pairing, co-op session, match.
 *
 * Call app_tick() once per frame with the current input and a monotonic time. An app has no global
 * state, so several can run side by side (the simulated opponents are full apps too).
 */
#ifndef APP_H
#define APP_H

#include "ai.h"
#include "link.h"
#include "pong.h"

#define SLIDER_MAX       (300)    /**< Right end of the slider. */
#define APP_MAX_PEERS    (8u)     /**< Rows in the opponent list. */
#define APP_NOTICE_LEN   (32)     /**< Longest notice including the NUL. */
#define MENU_ITEMS       (2)      /**< Rows of the main menu. */
#define PEER_EXPIRE_MS   (5000u)  /**< A device not heard this long leaves the list. */
#define LOBBY_TIMEOUT_MS (5000u)  /**< Connected but silent. */
#define STALL_MS         (700u)   /**< Silence that freezes a match and shows "reconnecting". */
#define PLAY_TIMEOUT_MS  (3000u)  /**< Silence after which the link is given up and dialed again. */
#define REJOIN_MS        (10000u) /**< An interrupted match ends this long after it froze. */
#define PICK_TIMEOUT_MS  (10000u) /**< Give up connecting to a picked opponent. */
#define RESUME_HOLD_MS   (1000u)  /**< After a pause the ball waits this long. */

/**
 * @brief What the player does with the controls.
 */
typedef struct
{
    bool btn0;          /**< BTN0 is touched. */
    bool btn1;          /**< BTN1 is touched. */
    bool slider_active; /**< A finger is on the slider. */
    uint16_t slider;    /**< 0 (left end) to SLIDER_MAX (right end). */
} input_t;

/**
 * @brief The screens.
 */
typedef enum
{
    SCR_MENU,       /**< Game mode. */
    SCR_DIFFICULTY, /**< Strength of the computer player. */
    SCR_PAIRING,    /**< List of opponents. */
    SCR_CONFIRM,    /**< "Play together?" */
    SCR_GAME        /**< Match, pause menu and final score. */
} screen_t;

/**
 * @brief State of the connection to the opponent.
 */
typedef enum
{
    CONN_NONE,      /**< No session. */
    CONN_PICKING,   /**< Connecting to the opponent we picked, with retries. */
    CONN_OPEN,      /**< Packets can flow. */
    CONN_REJOINING, /**< Match link lost: the host dials, the guest is visible. */
    CONN_CLOSING    /**< Repeating the final packet before disconnecting. */
} conn_t;

/**
 * @brief One row of the opponent list.
 */
typedef struct
{
    link_peer_t info;   /**< info.rssi is the smoothed value the list is sorted by. */
    int16_t rssi_q4;    /**< Smoothed signal, 1/16 dBm. */
    uint32_t last_seen; /**< When it was last heard. */
} app_peer_t;

/**
 * @brief One player's game.
 */
typedef struct
{
    link_t link;      /**< The radio. */
    link_peer_t self; /**< How others see us. */
    uint32_t now;     /**< Time of the current tick, ms. */
    uint32_t seed;    /**< Changes with every match. */

    screen_t screen;       /**< Shown now. */
    uint32_t screen_since; /**< When it was opened. */
    uint8_t menu_sel;      /**< 0 single player, 1 co-op. */
    uint8_t difficulty;    /**< An ai_level_t: the row under the cursor, kept between matches. */
    char notice[APP_NOTICE_LEN]; /**< Message to the player, empty if none. */
    uint32_t notice_until;       /**< When it disappears. */

    /* Input edges */
    input_t prev;      /**< Input of the previous tick. */
    int8_t nav_dir;    /**< Held slider end: -1 up, 1 down, 0 none. */
    uint32_t nav_next; /**< When holding it repeats. */
    bool nav_locked;   /**< Ignore the slider until the finger is lifted. */

    /* Pairing */
    app_peer_t peers[APP_MAX_PEERS]; /**< Strongest first. */
    uint8_t peer_count;              /**< Used rows. */
    uint8_t peer_sel;                /**< Row under the cursor. */
    uint32_t next_sort;              /**< When the list is sorted again. */
    bool discovering;                /**< What the radio was told last. */

    /* Co-op session */
    conn_t conn;             /**< Connection state. */
    bool initiator;          /**< We picked them. The initiator hosts the match. */
    link_peer_t opponent;    /**< The other player. */
    answer_t my_answer;      /**< Ours to "play together?" */
    answer_t their_answer;   /**< Theirs. */
    uint8_t confirm_sel;     /**< 0 yes, 1 no. */
    uint32_t pick_deadline;  /**< When picking is given up. */
    uint32_t next_attempt;   /**< When to dial again. */
    bool attempting;         /**< The radio is dialing. */
    uint32_t last_rx;        /**< When a packet last arrived. */
    uint32_t next_tx;        /**< When the next packet is due. */
    uint16_t tx_seq;         /**< Sequence number of the last packet sent. */
    uint16_t rx_seq;         /**< And of the last one accepted. */
    bool rx_any;             /**< rx_seq is valid. */
    pkt_type_t closing_type; /**< Final packet, repeated while CONN_CLOSING. */
    uint8_t closing_sends;   /**< Repetitions left. */

    /* Match */
    bool coop;         /**< Against another player, not the computer. */
    uint8_t side;      /**< Our side in world coordinates: 0 host or single player, 1 guest. */
    pong_t pong;       /**< The match. */
    ai_t ai;           /**< The computer player. */
    uint32_t tick_acc; /**< Time not yet played, 1/3 ms. */
    /**
     * Changes of the pause since the match began: odd means paused. Both sides send theirs and the
     * higher one wins, so lost packets and simultaneous presses do no harm.
     */
    uint8_t pause_count;
    bool pause_mine;      /**< We pressed pause, not the opponent. */
    uint8_t pause_sel;    /**< 0 resume, 1 exit. */
    uint32_t pause_since; /**< When the pause began. */
    bool stalled;         /**< Nothing heard for a while: frozen until a match packet arrives. */
    uint32_t rejoin_deadline; /**< When a frozen match ends. */
    uint32_t resume_at;       /**< The ball waits until then. */
} app_t;

/**
 * @brief Start in the main menu.
 * @param a The app.
 * @param link The radio to use.
 * @param seed For the ball and the computer player.
 * @param now Current time, ms.
 */
void app_init(app_t *a, link_t link, uint32_t seed, uint32_t now);
/**
 * @brief Swap the radio. Only possible in the main menu with no session.
 * @param a The app.
 * @param link The new radio.
 * @return false if it is not possible now.
 */
bool app_set_link(app_t *a, link_t link);
/**
 * @brief Advance the game: one call per frame.
 * @param a The app.
 * @param in Buttons and slider as they are now.
 * @param now Current time, ms.
 */
void app_tick(app_t *a, const input_t *in, uint32_t now);
/**
 * @brief Whether the match is frozen because the opponent cannot be heard.
 * @param a The app.
 * @return true while frozen.
 */
bool app_reconnecting(const app_t *a);
/**
 * @brief Whether the pause menu is open.
 * @param a The app.
 * @return true while paused.
 */
bool app_paused(const app_t *a);
/**
 * @brief Slider position that steers our paddle to a place. Used by simulated players.
 * @param a The app.
 * @param x World x of the paddle centre, Q8.
 * @return Position, 0 to SLIDER_MAX.
 */
uint16_t app_slider_for(const app_t *a, int32_t x);

#endif
