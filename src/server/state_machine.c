#include "server/state_machine.h"

const char* sm_state_name(session_state_t state) {
    switch (state) {
        case STATE_INIT: return "INIT";
        case STATE_AUTH: return "AUTH";
        case STATE_SUBSCRIBED: return "SUBSCRIBED";
        case STATE_CONSUMING: return "CONSUMING";
        case STATE_PRODUCER_AUTH: return "PRODUCER_AUTH";
        case STATE_PRODUCING: return "PRODUCING";
        case STATE_CLOSED: return "CLOSED";
        default: return "UNKNOWN";
    }
}

session_state_t sm_transition(session_state_t current, state_event_t event) {
    switch (current) {
        case STATE_INIT:
            if (event == EVT_AUTH_SUCCESS) return STATE_AUTH;
            if (event == EVT_AUTH_FAIL) return STATE_CLOSED;
            break;
        case STATE_AUTH:
            if (event == EVT_SUBSCRIBE) return STATE_SUBSCRIBED;
            if (event == EVT_DISCONNECT) return STATE_CLOSED;
            break;
        case STATE_SUBSCRIBED:
            if (event == EVT_SUBSCRIBE) return STATE_SUBSCRIBED;
            if (event == EVT_UNSUBSCRIBE_ALL) return STATE_AUTH;
            if (event == EVT_DISCONNECT) return STATE_CLOSED;
            break;
        case STATE_CONSUMING:
            if (event == EVT_DISCONNECT) return STATE_CLOSED;
            break;
        case STATE_PRODUCER_AUTH:
            if (event == EVT_AUTH_SUCCESS) return STATE_PRODUCING;
            break;
        case STATE_PRODUCING:
            if (event == EVT_DISCONNECT) return STATE_CLOSED;
            break;
        case STATE_CLOSED:
            break;
    }
    return current; // no transition
}
