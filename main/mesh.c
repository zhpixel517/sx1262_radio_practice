#include <stdint.h>
#include <stdio.h>

#include "ringbuf.h"
#include "packet.h"

uint16_t own_mac;

// list of mac address of other nodes in this group
uint16_t* group_mac_addresses;

mesh_packet_t* seen_packet_list; // <-- should be the ringbuf

void relay() {}

void send_message() {}

void send_ping() {}

void send_coords() {}