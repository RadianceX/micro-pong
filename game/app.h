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

#define SLIDER_MAX       (300)
#define APP_MAX_PEERS    (8)
#define APP_NOTICE_LEN   (32)
#define MENU_ITEMS       (2)
#define PEER_EXPIRE_MS   (5000u)
#define LOBBY_TIMEOUT_MS (5000u) /**< Connected but silent. */
#define PLAY_TIMEOUT_MS  (3000u)
#define PICK_TIMEOUT_MS  (10000u) /**< Give up connecting to a picked opponent. */
#define QUIT_HOLD_MS     (600u)   /**< Both buttons held this long leave a match. */

typedef struct
{
    bool btn0;
    bool btn1;
    bool slider_active;
    uint16_t slider; /**< 0 (left end) to SLIDER_MAX (right end). */
} input_t;

typedef enum
{
    SCR_MENU,
    SCR_PAIRING,
    SCR_CONFIRM,
    SCR_GAME
} screen_t;

typedef enum
{
    CONN_NONE,
    CONN_PICKING, /**< Connecting to the opponent we picked, with retries. */
    CONN_OPEN,
    CONN_CLOSING /**< Repeating the final packet before disconnecting. */
} conn_t;

typedef struct
{
    link_peer_t info; /**< info.rssi is the smoothed value the list is sorted by. */
    int16_t rssi_q4;
    uint32_t last_seen;
} app_peer_t;

typedef struct
{
    link_t link;
    link_peer_t self;
    uint32_t now;
    uint32_t seed;

    screen_t screen;
    uint32_t screen_since;
    uint8_t menu_sel; /**< 0 single player, 1 co-op. */
    char notice[APP_NOTICE_LEN];
    uint32_t notice_until;

    /* Input edges */
    input_t prev;
    int8_t nav_dir;
    uint32_t nav_next;
    uint32_t chord_since;

    /* Pairing */
    app_peer_t peers[APP_MAX_PEERS];
    uint8_t peer_count;
    uint8_t peer_sel;
    uint32_t next_sort;
    bool discovering;

    /* Co-op session */
    conn_t conn;
    bool initiator; /**< We picked them. The initiator hosts the match. */
    link_peer_t opponent;
    uint8_t my_answer;
    uint8_t their_answer;
    uint8_t confirm_sel; /**< 0 yes, 1 no. */
    uint32_t pick_deadline;
    uint32_t next_attempt;
    bool attempting;
    uint32_t last_rx;
    uint32_t next_tx;
    uint16_t tx_seq;
    uint16_t rx_seq;
    bool rx_any;
    uint8_t closing_type;
    uint8_t closing_sends;

    /* Match */
    bool coop;
    uint8_t side; /**< Our side in world coordinates: 0 host or single player, 1 guest. */
    pong_t pong;
    ai_t ai;
    uint32_t tick_acc;
} app_t;

void app_init(app_t *a, link_t link, uint32_t seed, uint32_t now);
/** @brief Swap the radio. Only allowed in the main menu with no session. */
bool app_set_link(app_t *a, link_t link);
void app_tick(app_t *a, const input_t *in, uint32_t now);
/** @brief Slider position that sends our paddle to world x (Q8). Used by simulated players. */
uint16_t app_slider_for(const app_t *a, int32_t x);

#endif
