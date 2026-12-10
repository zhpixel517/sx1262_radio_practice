#pragma once
#include <stdint.h>
#include <stdio.h>
#include "driver/spi_common.h"
#include "driver/spi_master.h"
#include "esp_err.h"
#include "hal/gpio_types.h"
#include "hal/spi_types.h"

#define PIN_RESET 42
#define PIN_BUSY 40

// sx1262 commands
#define NO_OP 0x00
#define GET_STATUS 0xC0
#define GET_DEVICE_ERRORS 0x17
#define CLEAR_DEVICE_ERRORS 0x07
#define SET_DIO3_AS_TCXO_CTRL 0x97
#define CALIBRATE 0x89
#define READ_REGISTER 0x1D
#define WRITE_REGISTER 0x0D
#define SET_STANDBY 0x80
#define SET_PACKET_TYPE 0x8A
#define SET_RF_FREQUENCY 0x86
#define CALIBRATE_IMAGE 0x98
#define SET_PA_CONFIG 0x95
#define SET_TX_PARAMS 0x8E
#define SET_MODULATION_PARAMS 0x8B
#define SET_PACKET_PARAMS 0x8C
#define SET_DIO2_AS_RF_SWITCH_CTRL 0x9D
#define WRITE_BUFFER 0x0E
#define SET_BUFFER_BASE_ADDRESS 0x8F
#define SET_DIO_IRQ_PARAMS 0x08
#define GET_IRQ_STATUS 0x12
#define CLEAR_IRQ_STATUS 0x02
#define SET_TX 0x83
#define SET_RX 0x82
#define GET_RX_BUFFER_STATUS 0x13
#define READ_BUFFER 0x1E
#define GET_PACKET_STATUS 0x14
#define GET_RSSI_INST 0x15

// IRQ Status Bits
#define IRQ_TX_DONE (1 << 0)
#define IRQ_RX_DONE (1 << 1)
#define IRQ_PREAMBLE_DETECTED (1 << 2)
#define IRQ_SYNC_WORD_VALID (1 << 3)
#define IRQ_HEADER_VALID (1 << 4)
#define IRQ_HEADER_ERR (1 << 5)
#define IRQ_CRC_ERR (1 << 6)
#define IRQ_CAD_DONE (1 << 7)
#define IRQ_CAD_DETECTED (1 << 8)
#define IRQ_TIMEOUT (1 << 9)

// all 10 irq register positions set to 1
#define IRQ_ALL 0x03FF 

#define TCXO_TIMETOUT_US 5000

esp_err_t radio_wait_ready(int32_t timeout);

esp_err_t send_command(spi_device_handle_t device_handle,
                       const char *command_name,
                       const uint8_t *tx,
                       size_t tx_len,
                       uint8_t *rx,
                       int32_t timeout);

// sx1262 driver commands

void sx1262_cmd_get_status(spi_device_handle_t radio);

void sx1262_cmd_get_device_errors(spi_device_handle_t radio);

void sx1262_cmd_clear_device_errors(spi_device_handle_t radio);

void sx1262_cmd_set_dio3_as_tcxo_ctrl(spi_device_handle_t radio, uint8_t tcxo_voltage);

void sx1262_cmd_calibrate(spi_device_handle_t radio);

esp_err_t sx1262_cmd_read_register(spi_device_handle_t radio, uint16_t register_addr,  uint8_t *rx, size_t rx_len);

esp_err_t sx1262_cmd_write_register(spi_device_handle_t radio, uint16_t register_addr, const uint8_t *data, size_t tx_len);

esp_err_t sx1262_cmd_set_standby(spi_device_handle_t radio, uint8_t standby_config);

void sx1262_cmd_set_packet_type(spi_device_handle_t radio, uint8_t type);

void sx1262_cmd_set_rf_frequency(spi_device_handle_t radio, uint64_t frequency_mhz);

void sx1262_cmd_calibrate_image(spi_device_handle_t radio);

void sx1262_cmd_pa_config(spi_device_handle_t radio, uint8_t pa_duty_cycle, uint8_t hp_max);

void sx1262_cmd_set_tx_params(spi_device_handle_t radio, int8_t power, uint8_t ramp_time);

void sx1262_cmd_set_modulation_params(spi_device_handle_t radio, uint8_t spread_factor, uint8_t bandwidth, uint8_t coding_rate, uint8_t low_data_rate_optimize_enabled);

void sx1262_cmd_set_packet_params(spi_device_handle_t radio, uint16_t preamble_length, uint8_t header_type, uint8_t payload_length, uint8_t crc_type, uint8_t invert_iq);

void sx1262_cmd_set_dio2_as_rf_switch_ctrl(spi_device_handle_t radio);

esp_err_t sx1262_cmd_write_buffer(spi_device_handle_t radio, uint8_t start_offset, uint8_t* data, size_t length);
esp_err_t sx1262_cmd_set_buffer_base_address(spi_device_handle_t radio, uint8_t tx_base_address, uint8_t rx_base_address);
esp_err_t sx1262_cmd_set_dio_irq_params(spi_device_handle_t radio, uint16_t irq_mask, uint16_t dio1_mask, uint16_t dio2_mask, uint16_t dio3_mask);
esp_err_t sx1262_cmd_set_tx(spi_device_handle_t radio, uint32_t timeout_ms);
esp_err_t sx1262_cmd_get_irq_status(spi_device_handle_t radio, uint16_t* irq_status_out);
esp_err_t sx1262_cmd_clear_irq_status(spi_device_handle_t radio, uint16_t clear_irq_param);

esp_err_t sx1262_cmd_set_rx(spi_device_handle_t radio, uint32_t timeout_ms);
esp_err_t sx1262_cmd_get_rx_buffer_status(spi_device_handle_t radio, uint8_t *rx);
esp_err_t sx1262_cmd_read_buffer(spi_device_handle_t radio, uint8_t start_offset, uint8_t *data, size_t rx_len);
esp_err_t sx1262_cmd_get_packet_status(spi_device_handle_t radio, uint8_t* rx);
esp_err_t sx1262_cmd_get_rssi_inst(spi_device_handle_t radio, int8_t* rssi_inst);

double estimate_airtime_ms(uint8_t sf, uint8_t bw, uint8_t crc_activated, uint8_t explicit_header, uint8_t n_symbols);

// TODO: need helpful comments on each
struct sx1262_config_t {
    uint32_t frequency; // still haven't decided on hz or mhz here. 
    int8_t tx_power_dbm;

    uint8_t tcxo_voltage;
    uint8_t standby_config;
    uint64_t frequency_mhz;

    uint8_t pa_duty_cycle;
    uint8_t hp_max;

    // SetTxParams
    int8_t power;
    uint8_t ramp_time;

    // Modulation params
    uint8_t spread_factor; 
    uint8_t bandwidth; 
    uint8_t coding_rate;
    uint8_t low_data_rate_optimize_enabled;
};

// esp_err_t sx1262_init(sx1262_config_t config);