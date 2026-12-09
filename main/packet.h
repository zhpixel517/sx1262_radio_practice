#include <stdint.h>
#include <stdio.h>

// tight memory budget, don't know if this would work yet

typedef enum packet_type {
    PING,
    MESSAGE,
    COORDS,
    RAW
} packet_type;

typedef struct mesh_header_t {
    packet_type type; // 0 ping, 1 message, 2 coords
    uint16_t src; // mac address
    uint16_t relayed_by; // mac address of node that relayed this. could be null if original source
    uint8_t payload_len;
    uint8_t is_ack;
    uint16_t packet_id; // a unique identifer
    uint16_t* path; // maybe tracking the path of the packet by storing the mac addresses? .... no, takes too much space...
    uint32_t timestamp;
} mesh_header_t;

typedef struct mesh_packet_t {
    mesh_header_t header;
    mesh_packet_ping_t ping_payload; // could be nullptr if not needed
    mesh_packet_message_t message_payload; // ^^
    mesh_packet_coords_t coords_payload; // ^^
    uint8_t* payload; // ?
} mesh_packet_t;

typedef struct mesh_packet_ping_t {
    uint16_t src;
    uint8_t battery_level;
    uint8_t phone_battery_level;
} mesh_packet_ping_t;

typedef struct mesh_packet_message_t {
    uint16_t src;
    char* message;
    uint8_t* data; // leaving door open for other kinds of data to be sent...maybe pictures...
} mesh_packet_message_t;

typedef struct mesh_packet_coords_t {
    float lat;
    float lon;
    float alt; // necessary?
} mesh_packet_coords_t;
