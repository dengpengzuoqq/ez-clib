#include "client/client.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ez_malloc.h"
#include "ez_test.h"
#include "proto/messages.pb-c.h"
#include "server/pipeline.h"
#include "server/protocol.h"

// ========== 单元测试 ==========

TEST(client, create_destroy) {
    mq_client_config_t cfg = {0};
    cfg.server_addr = "127.0.0.1";
    cfg.server_port = 9999;
    cfg.username = "admin";
    cfg.password = "pass";

    mq_client_t* cli = mq_client_create(&cfg);
    ASSERT_EQ(cli != NULL, 1);
    ASSERT_EQ(mq_client_is_connected(cli), 0);

    mq_client_destroy(cli);
}

TEST(client, config_defaults) {
    mq_client_config_t cfg = {0};
    cfg.server_addr = "127.0.0.1";
    cfg.server_port = 9999;

    mq_client_t* cli = mq_client_create(&cfg);
    ASSERT_EQ(cli != NULL, 1);

    // Should not be connected
    ASSERT_EQ(mq_client_is_connected(cli), 0);

    // Error string should be accessible
    const char* err = mq_client_get_error(cli);
    ASSERT_EQ(err != NULL, 1);

    mq_client_destroy(cli);
}

TEST(client, trade_encode) {
    // Build a TradeData -> DataMessage -> pipeline encode -> decode roundtrip
    Mq__TradeData td = MQ__TRADE_DATA__INIT;
    td.price = 123.456;
    td.volume = 1000;
    td.direction = 0;  // BUY
    td.trade_time = 1000000;

    size_t payload_len = mq__trade_data__get_packed_size(&td);
    uint8_t* payload = ez_malloc(payload_len);
    mq__trade_data__pack(&td, payload);

    // Build DataMessage
    char* syms[] = {"AAPL"};
    Mq__DataMessage dm = MQ__DATA_MESSAGE__INIT;
    dm.n_symbols = 1;
    dm.symbols = syms;
    dm.data_type = MQ__DATA_TYPE__TRADE;
    dm.payload.len = payload_len;
    dm.payload.data = payload;

    size_t body_len = mq__data_message__get_packed_size(&dm);
    uint8_t* body = ez_malloc(body_len);
    mq__data_message__pack(&dm, body);

    // Pipeline encode
    uint8_t frame[65536];
    size_t frame_len = sizeof(frame);
    int ret = pipeline_encode(PKT_DATA_WRITE, body, body_len, frame, &frame_len);
    ASSERT_EQ(ret, 0);
    ASSERT_GE(frame_len, (size_t)1);

    // Pipeline decode
    int pkt_type = -1;
    uint8_t dec_body[65536];
    size_t dec_body_len = sizeof(dec_body);
    ret = pipeline_decode(frame, frame_len, &pkt_type, dec_body, &dec_body_len);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(pkt_type, PKT_DATA_WRITE);

    // Unpack DataMessage
    Mq__DataMessage* dec_dm = mq__data_message__unpack(NULL, dec_body_len, dec_body);
    ASSERT_EQ(dec_dm != NULL, 1);
    ASSERT_EQ(dec_dm->data_type, MQ__DATA_TYPE__TRADE);
    ASSERT_EQ((int)dec_dm->n_symbols, 1);
    ASSERT_EQ(strcmp(dec_dm->symbols[0], "AAPL"), 0);

    // Unpack TradeData from payload
    Mq__TradeData* dec_td = mq__trade_data__unpack(NULL, dec_dm->payload.len, dec_dm->payload.data);
    ASSERT_EQ(dec_td != NULL, 1);
    ASSERT_EQ(dec_td->price, td.price);
    ASSERT_EQ(dec_td->volume, td.volume);
    ASSERT_EQ(dec_td->direction, td.direction);
    ASSERT_EQ(dec_td->trade_time, td.trade_time);

    mq__trade_data__free_unpacked(dec_td, NULL);
    mq__data_message__free_unpacked(dec_dm, NULL);
    ez_free(body);
    ez_free(payload);
}

TEST(client, order_encode) {
    Mq__OrderData od = MQ__ORDER_DATA__INIT;
    od.price = 99.99;
    od.volume = 500;
    od.order_type = 0;  // LIMIT
    od.direction = 1;   // ASK
    od.order_time = 2000000;
    od.is_cancel = 1;

    size_t payload_len = mq__order_data__get_packed_size(&od);
    uint8_t* payload = ez_malloc(payload_len);
    mq__order_data__pack(&od, payload);

    char* syms[] = {"GOOG", "MSFT"};
    Mq__DataMessage dm = MQ__DATA_MESSAGE__INIT;
    dm.n_symbols = 2;
    dm.symbols = syms;
    dm.data_type = MQ__DATA_TYPE__ORDER;
    dm.payload.len = payload_len;
    dm.payload.data = payload;

    size_t body_len = mq__data_message__get_packed_size(&dm);
    uint8_t* body = ez_malloc(body_len);
    mq__data_message__pack(&dm, body);

    uint8_t frame[65536];
    size_t frame_len = sizeof(frame);
    int ret = pipeline_encode(PKT_DATA_WRITE, body, body_len, frame, &frame_len);
    ASSERT_EQ(ret, 0);

    int pkt_type = -1;
    uint8_t dec_body[65536];
    size_t dec_body_len = sizeof(dec_body);
    ret = pipeline_decode(frame, frame_len, &pkt_type, dec_body, &dec_body_len);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(pkt_type, PKT_DATA_WRITE);

    Mq__DataMessage* dec_dm = mq__data_message__unpack(NULL, dec_body_len, dec_body);
    ASSERT_EQ(dec_dm != NULL, 1);
    ASSERT_EQ(dec_dm->data_type, MQ__DATA_TYPE__ORDER);
    ASSERT_EQ((int)dec_dm->n_symbols, 2);
    ASSERT_EQ(strcmp(dec_dm->symbols[0], "GOOG"), 0);
    ASSERT_EQ(strcmp(dec_dm->symbols[1], "MSFT"), 0);

    Mq__OrderData* dec_od = mq__order_data__unpack(NULL, dec_dm->payload.len, dec_dm->payload.data);
    ASSERT_EQ(dec_od != NULL, 1);
    ASSERT_EQ(dec_od->price, od.price);
    ASSERT_EQ(dec_od->volume, od.volume);
    ASSERT_EQ(dec_od->order_type, od.order_type);
    ASSERT_EQ(dec_od->direction, od.direction);
    ASSERT_EQ(dec_od->order_time, od.order_time);
    ASSERT_EQ((int)dec_od->is_cancel, 1);

    mq__order_data__free_unpacked(dec_od, NULL);
    mq__data_message__free_unpacked(dec_dm, NULL);
    ez_free(body);
    ez_free(payload);
}

TEST(client, disconnected_reject) {
    mq_client_config_t cfg = {0};
    cfg.server_addr = "127.0.0.1";
    cfg.server_port = 9999;

    mq_client_t* cli = mq_client_create(&cfg);
    ASSERT_EQ(cli != NULL, 1);

    // Publish should fail or go to offline buffer when not connected
    const char* syms[] = {"AAPL"};
    int ret = mq_client_publish_trade(cli, syms, 1, 100.0, 500, 0, 1000000);
    // When disconnected, state != PRODUCING, so data goes to offline buffer
    ASSERT_EQ(ret, 0);  // offline buffer accepts the data

    mq_client_destroy(cli);
}

// ========== main ==========

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();

    SUITE_ADD_TEST(client, create_destroy);
    SUITE_ADD_TEST(client, config_defaults);
    SUITE_ADD_TEST(client, trade_encode);
    SUITE_ADD_TEST(client, order_encode);
    SUITE_ADD_TEST(client, disconnected_reject);

    run_default_suite();
    return 0;
}
