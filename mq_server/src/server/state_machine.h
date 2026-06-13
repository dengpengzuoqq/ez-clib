#ifndef MQ_STATE_MACHINE_H
#define MQ_STATE_MACHINE_H

typedef enum {
    STATE_INIT = 0,
    STATE_AUTH,
    STATE_SUBSCRIBED,
    STATE_CONSUMING,
    STATE_PRODUCER_AUTH,
    STATE_PRODUCING,
    STATE_CLOSED,
} session_state_t;

typedef enum {
    EVT_CONNECT,
    EVT_AUTH_SUCCESS,
    EVT_AUTH_FAIL,
    EVT_SUBSCRIBE,
    EVT_UNSUBSCRIBE_ALL,
    EVT_DISCONNECT,
} state_event_t;

// 状态转换函数，返回新状态
session_state_t sm_transition(session_state_t current, state_event_t event);

// 获取状态名称
const char* sm_state_name(session_state_t state);

#endif // MQ_STATE_MACHINE_H
