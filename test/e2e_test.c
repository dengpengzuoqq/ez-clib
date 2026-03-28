#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "ez_test.h"
#include "server/protocol.h"
#include "server/pipeline.h"
#include "server/session.h"
#include "mq/mq.h"
#include "proto/messages.pb-c.h"

static int connect_to_server(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int send_frame(int fd, const uint8_t* data, size_t len) {
    uint8_t frame[65536];
    size_t frame_len = sizeof(frame);
    if (frame_encode(data, len, frame) != (int)(FRAME_HEADER_SIZE + len)) {
        return -1;
    }
    return write(fd, frame, frame_len);
}

static int recv_frame(int fd, uint8_t* buf, size_t buf_len, int timeout_ms) {
    fd_set readfds;
    FD_ZERO(&readfds);
    FD_SET(fd, &readfds);

    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

    int ret = select(fd + 1, &readfds, NULL, NULL, &tv);
    if (ret <= 0) return -1;

    // Read header first
    uint8_t hdr[FRAME_HEADER_SIZE];
    if (read(fd, hdr, FRAME_HEADER_SIZE) != FRAME_HEADER_SIZE) return -1;

    uint16_t magic = (hdr[0] << 8) | hdr[1];
    if (magic != FRAME_MAGIC) return -1;

    uint32_t len = (hdr[2] << 24) | (hdr[3] << 16) | (hdr[4] << 8) | hdr[5];
    if (len > buf_len) return -1;

    if (read(fd, buf, len) != (ssize_t)len) return -1;
    return len;
}

TEST(e2e, protocol_frame) {
    // Test frame encode/decode without server
    uint8_t payload[] = "Hello, MQ Server!";
    uint8_t frame[256];
    int frame_len = frame_encode(payload, sizeof(payload) - 1, frame);
    ASSERT_EQ(frame_len > 0, 1);

    uint8_t* decoded = NULL;
    uint32_t decoded_len = 0;
    uint32_t consumed = 0;
    int ret = frame_decode(frame, frame_len, &consumed, &decoded, &decoded_len);
    ASSERT_EQ(ret, 1);
    ASSERT_EQ(decoded_len, sizeof(payload) - 1);
    ASSERT_EQ(memcmp(decoded, payload, decoded_len), 0);
}

TEST(e2e, message_roundtrip) {
    // Test full message pipeline without network
    Mq__Heartbeat hb = MQ__HEARTBEAT__INIT;
    hb.timestamp = 1234567890;

    size_t body_len = mq__heartbeat__get_packed_size(&hb);
    uint8_t* body = malloc(body_len);
    mq__heartbeat__pack(&hb, body);

    // Pipeline encode
    uint8_t frame[4096];
    size_t frame_len = sizeof(frame);
    int ret = pipeline_encode(PKT_HEARTBEAT, body, body_len, frame, &frame_len);
    ASSERT_EQ(ret, 0);

    // Pipeline decode
    int pkt_type = 0;
    uint8_t decoded_body[4096];
    size_t decoded_len = sizeof(decoded_body);
    ret = pipeline_decode(frame, frame_len, &pkt_type, decoded_body, &decoded_len);
    ASSERT_EQ(ret, 0);
    ASSERT_EQ(pkt_type, PKT_HEARTBEAT);

    Mq__Heartbeat* hb2 = mq__heartbeat__unpack(NULL, decoded_len, decoded_body);
    ASSERT_EQ(hb2 != NULL, 1);
    ASSERT_EQ(hb2->timestamp, 1234567890);
    mq__heartbeat__free_unpacked(hb2, NULL);

    free(body);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(e2e, protocol_frame);
    SUITE_ADD_TEST(e2e, message_roundtrip);
    run_default_suite();
    return 0;
}
